#pragma once

#include <IOKit/IOLib.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODMACommand.h>
#include <IOKit/IOMapper.h>
#include <IOKit/IOTypes.h>

#ifndef ATH10K_PAYLOAD_CACHE
#define ATH10K_PAYLOAD_CACHE 1
#endif

// Host-side DMA helper. The important distinction is between CPU physical
// memory and the device-visible 32-bit DMA address. IODMACommand may satisfy
// the 32-bit constraint through a mapper or through internal buffering. The
// caller therefore must explicitly synchronize CPU writes before device DMA
// and device writes before CPU reads.
class Ath10kDMABuffer
{
public:
    enum class Role { Ring, Payload };
    struct AllocationEvidence {
        const char *detail = "not-attempted";
        UInt64 physicalMask = 0, physical = 0, address = 0;
        UInt64 segmentLength = 0, requestedBytes = 0, endOffset = 0;
        UInt32 segmentCount = 0;
        IOReturn result = kIOReturnNotReady;
    };

    bool allocate(UInt64 size, UInt64 alignment, IOMapper *mapper = nullptr, Role role = Role::Ring)
    {
        release();
        _allocationAttempts = 0;
        _lastAttempt = AllocationEvidence{};
        _lastFailure = AllocationEvidence{};
        _firstAllocationFailure = "none";
        _lastAllocationFailure = "invalid-size-or-alignment";
        if (!size || size > 0xffffffffULL || !alignment || alignment > 0xffffffffULL ||
            (alignment & (alignment - 1)) != 0)
            return false;

        // Without a device mapper, an unrestricted physical allocation can
        // require per-page bounce buffers. A CE ring still needs ONE complete
        // DMA segment. Prefer the 32-bit physical mask on that path; preserve
        // unrestricted backing for device-bound IOMMUs. Retry the other backing
        // policy once, retaining the same mapper and all DMA span checks.
        for (UInt32 attempt = 0; attempt != 2; ++attempt) {
            const bool low32 = mapper ? attempt != 0 : attempt == 0;
            const UInt64 mask = (low32 ? 0xffffffffULL : 0xffffffffffffffffULL) & ~(alignment - 1ULL);
            ++_allocationAttempts;
            if (allocateAttempt(size, alignment, mapper, role, mask)) return true;
            if (attempt == 0) _firstAllocationFailure = _lastAllocationFailure;
        }
        return false;
    }

    bool syncForDevice()
    {
        if (!_command || !_commandHasDescriptor)
            return false;
        const IOReturn ret = _command->synchronize(kIODirectionOut);
        _lastSyncOut = ret;
        if (ret == kIOReturnSuccess)
            ++_syncOutCount;
        return ret == kIOReturnSuccess;
    }

    bool syncFromDevice()
    {
        if (!_command || !_commandHasDescriptor)
            return false;
        const IOReturn ret = _command->synchronize(kIODirectionIn);
        _lastSyncIn = ret;
        if (ret == kIOReturnSuccess)
            ++_syncInCount;
        return ret == kIOReturnSuccess;
    }

    void release()
    {
        if (_command) {
            if (_commandHasDescriptor)
                _command->clearMemoryDescriptor();
            _command->release();
        }
        _command = nullptr;
        _commandHasDescriptor = false;

        if (_descriptor) {
            if (_prepared)
                _descriptor->complete();
            _descriptor->release();
        }
        _descriptor = nullptr;
        _prepared = false;

        _virtual = nullptr;
        _physical = 0;
        _dmaAddress = 0;
        _segmentLength = 0;
        _length = 0;
        _alignment = 0;
        _explicitMapper = false;
        _cached = false;
        _syncOutCount = 0;
        _syncInCount = 0;
        _lastSyncOut = kIOReturnNotReady;
        _lastSyncIn = kIOReturnNotReady;
    }

    bool allocated() const
    {
        return _descriptor != nullptr && _command != nullptr && _virtual != nullptr;
    }

    void *virtualAddress() const { return _virtual; }
    IOPhysicalAddress physicalAddress() const { return _physical; }
    UInt64 dmaAddress() const { return _dmaAddress; }
    UInt64 segmentLength() const { return _segmentLength; }
    UInt64 length() const { return _length; }
    UInt64 alignment() const { return _alignment; }
    bool usesExplicitMapper() const { return _explicitMapper; }
    bool usesCache() const { return _cached; }
    const char *mapperModeName() const { return _explicitMapper ? "device-bound" : "default/null"; }
    UInt32 syncOutCount() const { return _syncOutCount; }
    UInt32 syncInCount() const { return _syncInCount; }
    IOReturn lastSyncOut() const { return _lastSyncOut; }
    IOReturn lastSyncIn() const { return _lastSyncIn; }
    const char *lastAllocationFailure() const { return _lastAllocationFailure; }
    const char *firstAllocationFailure() const { return _firstAllocationFailure; }
    const AllocationEvidence &allocationFailureEvidence() const { return _lastFailure; }
    UInt32 allocationAttempts() const { return _allocationAttempts; }
    UInt64 allocationPhysicalMask() const { return _lastAttempt.physicalMask; }

private:
    bool allocationFailed(const char *stage, const char *detail)
    {
        _lastAllocationFailure = stage;
        _lastAttempt.detail = detail;
        _lastFailure = _lastAttempt;
        release();
        return false;
    }

    bool allocateAttempt(UInt64 size, UInt64 alignment, IOMapper *mapper, Role role, UInt64 mask)
    {
        _lastAttempt = AllocationEvidence{};
        _lastAttempt.requestedBytes = size;
        _lastAttempt.physicalMask = mask;
        _descriptor = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
            kernel_task, kIOMemoryPhysicallyContiguous | kIODirectionInOut |
                (role == Role::Payload && ATH10K_PAYLOAD_CACHE ? kIOMapCopybackCache : kIOMapInhibitCache),
            size, mask);
        if (!_descriptor) return allocationFailed("contiguous-physical-allocation", "descriptor-allocation");
        _lastAttempt.result = _descriptor->prepare();
        if (_lastAttempt.result != kIOReturnSuccess)
            return allocationFailed("memory-descriptor-prepare", "descriptor-prepare");
        _prepared = true;
        _lastAttempt.physical = _descriptor->getPhysicalAddress();
        _command = IODMACommand::withSpecification(kIODMACommandOutputHost64, 32, 0,
            IODMACommand::kMapped, 0, static_cast<UInt32>(alignment), mapper, nullptr);
        if (!_command) {
            _lastAttempt.result = kIOReturnNotReady;
            return allocationFailed("dma-command-create", "command-create");
        }
        _lastAttempt.result = _command->setMemoryDescriptor(_descriptor);
        if (_lastAttempt.result != kIOReturnSuccess)
            return allocationFailed("dma-command-set-descriptor", "command-set-descriptor");
        _commandHasDescriptor = true;
        IODMACommand::Segment64 segment{};
        UInt64 offset = 0;
        UInt32 count = 1;
        _lastAttempt.result = _command->gen64IOVMSegments(&offset, &segment, &count);
        _lastAttempt.address = segment.fIOVMAddr;
        _lastAttempt.segmentLength = segment.fLength;
        _lastAttempt.endOffset = offset;
        _lastAttempt.segmentCount = count;
        if (_lastAttempt.result != kIOReturnSuccess || count != 1)
            return allocationFailed("dma-command-generate-segment", "segment-generation-or-count");
        _virtual = _descriptor->getBytesNoCopy();
        _physical = _lastAttempt.physical;
        _dmaAddress = segment.fIOVMAddr;
        _segmentLength = segment.fLength;
        _length = size;
        _alignment = alignment;
        _explicitMapper = mapper != nullptr;
        _cached = role == Role::Payload && ATH10K_PAYLOAD_CACHE;
        const char *detail = nullptr;
        if (!_virtual) detail = "cpu-buffer-null";
        else if (!_dmaAddress) detail = "dma-address-zero";
        else if (_dmaAddress > 0xffffffffULL) detail = "dma-address-above-32bit";
        else if (size - 1 > 0xffffffffULL - _dmaAddress) detail = "dma-span-crosses-32bit";
        else if (_segmentLength < size) detail = "dma-segment-too-short";
        else if ((_dmaAddress & (alignment - 1ULL)) != 0) detail = "dma-address-unaligned";
        else if (offset != size) detail = "dma-mapping-incomplete";
        if (detail) return allocationFailed("invalid-32bit-dma-segment", detail);
        // Retain explicit synchronization: the unrestricted fallback can still
        // use a mapped/bounce buffer. Never program CPU physical addresses or
        // accept/truncate an invalid device-visible mapping.
        bzero(_virtual, static_cast<size_t>(_length));
        OSSynchronizeIO();
        if (!syncForDevice()) {
            _lastAttempt.result = _lastSyncOut;
            return allocationFailed("dma-initial-sync", "initial-sync");
        }
        _lastAttempt.detail = "none";
        _lastAllocationFailure = "none";
        return true;
    }

    IOBufferMemoryDescriptor *_descriptor = nullptr;
    IODMACommand *_command = nullptr;
    bool _prepared = false;
    bool _commandHasDescriptor = false;

    void *_virtual = nullptr;
    IOPhysicalAddress _physical = 0;
    UInt64 _dmaAddress = 0;
    UInt64 _segmentLength = 0;
    UInt64 _length = 0;
    UInt64 _alignment = 0;
    bool _explicitMapper = false;
    bool _cached = false;
    UInt32 _syncOutCount = 0;
    UInt32 _syncInCount = 0;
    IOReturn _lastSyncOut = kIOReturnNotReady;
    IOReturn _lastSyncIn = kIOReturnNotReady;
    const char *_lastAllocationFailure = "not-attempted";
    const char *_firstAllocationFailure = "none";
    UInt32 _allocationAttempts = 0;
    AllocationEvidence _lastAttempt{}, _lastFailure{};
};
