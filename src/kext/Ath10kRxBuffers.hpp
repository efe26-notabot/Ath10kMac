#pragma once
#include "Ath10kRxSetup.hpp"

namespace Ath10k {
// RX_RING_CFG carries an address per payload buffer; payloads need not be
// adjacent. Keep each mapping independent from its first post, as in Linux
// ath10k's htt_rx ring fill, instead of requiring a contiguous ~2 MiB pool.
// The caller serializes this with RX and retains mappings until DMA is stopped.
template<class Buffer, class Mapper>
const char *prepareHTTRxBuffers(RxSetupState &s, Buffer &index, Buffer &ring,
                              Buffer (&buffers)[kHTTRxPosted], Mapper *mapper)
{
    if(s.ringOwned || s.submitted || s.completed)return "htt-rx-allocation-owned";
    auto &a=s.allocation;a=RxAllocationState{};
    auto allocate=[&](Buffer &buffer,UInt64 bytes,UInt64 alignment,
                      const char *component,UInt32 id,typename Buffer::Role role)->bool {
        a.component=component;a.requestedBytes=bytes;
        if(buffer.allocate(bytes,alignment,mapper,role))return true;
        const auto &e=buffer.allocationFailureEvidence();
        a.status="allocation-failed";a.bufferId=id;
        a.failure=buffer.lastAllocationFailure();a.detail=e.detail;
        a.backingAttempts=buffer.allocationAttempts();
        a.physicalMask=e.physicalMask;a.physical=e.physical;a.address=e.address;
        a.segmentLength=e.segmentLength;a.endOffset=e.endOffset;a.segmentCount=e.segmentCount;
        a.ioReturn=static_cast<UInt32>(e.result);
        return false;
    };
    auto check=[&](Buffer &buffer,const char *component,UInt32 id)->bool {
        if(dmaSpan32(buffer.dmaAddress(),buffer.length()) && buffer.virtualAddress())return true;
        a.status="address-failed";a.component=component;a.bufferId=id;
        a.failure="invalid-32bit-dma-span";a.detail="invalid-32bit-dma-span";
        a.address=buffer.dmaAddress();a.requestedBytes=buffer.length();return false;
    };
    auto sync=[&](Buffer &buffer,const char *component,UInt32 id)->bool {
        if(buffer.syncForDevice())return true;
        a.status="sync-failed";a.component=component;a.bufferId=id;
        a.failure="dma-sync-out";a.detail="dma-sync-out";
        a.ioReturn=static_cast<UInt32>(buffer.lastSyncOut());
        a.address=buffer.dmaAddress();a.requestedBytes=buffer.length();return false;
    };
    if(!allocate(index,8,8,"index",0xffffffffu,Buffer::Role::Ring))return "htt-rx-index-allocation";
    if(!check(index,"index",0xffffffffu))return "htt-rx-index-address";
    if(!allocate(ring,kHTTRingEntries*4,8,"ring",0xffffffffu,Buffer::Role::Ring))return "htt-rx-ring-allocation";
    if(!check(ring,"ring",0xffffffffu))return "htt-rx-ring-address";
    auto *addresses=static_cast<UInt8 *>(ring.virtualAddress());
    bzero(addresses,static_cast<size_t>(ring.length()));
    for(UInt32 i=0;i<kHTTRxPosted;++i){
        auto &buffer=buffers[i];
        if(!allocate(buffer,kHTTRxBufferBytes,128,"payload",i,Buffer::Role::Payload))return "htt-rx-buffer-allocation";
        ++a.allocatedBuffers;
        if(!check(buffer,"payload",i))return "htt-rx-buffer-address";
        bzero(buffer.virtualAddress(),kHTTRxBufferBytes);
        if(!sync(buffer,"payload",i))return "htt-rx-buffer-sync";
        s.bufferIds[i]=static_cast<UInt16>(i);
        s.addresses[i]=static_cast<UInt32>(buffer.dmaAddress());
        htcWriteLE32(addresses+4*i,s.addresses[i]);
    }
    if(!sync(ring,"ring",0xffffffffu))return "htt-rx-ring-sync";
    // Publish the producer only after every payload and address is visible.
    OSSynchronizeIO();
    htcWriteLE32(static_cast<UInt8 *>(index.virtualAddress()),kHTTRxPosted);
    if(!sync(index,"index",0xffffffffu))return "htt-rx-index-sync";
    a.status="ready";a.component="none";a.detail="none";
    return nullptr;
}
}
