#include "mock_dma_iokit.hpp"
static void reset(){
    assert(!IOBufferMemoryDescriptor::live && !IODMACommand::last);
    fault=None;failLow=false;splitHigh=false;masks.clear();requests.clear();maxRequest=~0ULL;nextDMA=0x200000;failAfterLive=-1;
}
int main(){
    for(auto role:{Ath10kDMABuffer::Role::Ring,Ath10kDMABuffer::Role::Payload}){
        reset();Ath10kDMABuffer b;assert(b.allocate(65536,128,nullptr,role));
        assert(masks.size()==1 && masks[0]==0xffffff80ULL);
        assert(b.allocationAttempts()==1 && b.physicalAddress()<0xffffffffULL);
        const bool cached=role==Ath10kDMABuffer::Role::Payload && ATH10K_PAYLOAD_CACHE;
        assert(b.usesCache()==cached && !b.usesExplicitMapper());
        assert((IOBufferMemoryDescriptor::options&(kIOMapInhibitCache|kIOMapCopybackCache))==(cached?kIOMapCopybackCache:kIOMapInhibitCache));
        auto *p=static_cast<UInt8 *>(b.virtualAddress());assert(p[0]==0 && IODMACommand::last->device[0]==0);
        p[5]=3;assert(b.syncForDevice() && IODMACommand::last->device[5]==3);
        IODMACommand::last->device[5]=9;assert(p[5]==3);assert(b.syncFromDevice() && p[5]==9);
        b.release();
    }
    reset();IOMapper mapper;
    Ath10kDMABuffer mapped;assert(mapped.allocate(65536,128,&mapper));
    assert(masks[0]>0xffffffffULL && mapped.physicalAddress()>0xffffffffULL && mapped.usesExplicitMapper());
    mapped.release();
    // A legal physical allocation can become 4 KiB bounce segments. The real
    // allocator rejects the partial mapping, then obtains a full low32 segment.
    reset();splitHigh=true;
    assert(mapped.allocate(65536,128,&mapper));
    assert(masks.size()==2 && masks[0]>0xffffffffULL && masks[1]<=0xffffffffULL);
    assert(mapped.allocationAttempts()==2 && mapped.segmentLength()==65536);
    assert(!strcmp(mapped.allocationFailureEvidence().detail,"dma-segment-too-short"));
    assert(mapped.allocationFailureEvidence().segmentLength==4096);
    assert(mapped.allocationFailureEvidence().endOffset==4096);
    mapped.release();
    // Low-memory pressure retains the validated default/null mapped fallback.
    reset();failLow=true;
    assert(mapped.allocate(65536,128));assert(masks.size()==2 && masks[1]>0xffffffffULL);
    assert(!strcmp(mapped.firstAllocationFailure(),"contiguous-physical-allocation"));
    mapped.release();
    reset();failLow=true;splitHigh=true;
    assert(!mapped.allocate(65536,128));assert(mapped.allocationAttempts()==2);
    assert(!strcmp(mapped.lastAllocationFailure(),"invalid-32bit-dma-segment"));
    assert(!strcmp(mapped.allocationFailureEvidence().detail,"dma-segment-too-short"));
    assert(mapped.allocationFailureEvidence().requestedBytes==65536 && !mapped.allocated());
    for(auto f:{Allocate,Prepare,Command,SetDescriptor,Generate,Count,Zero,High,Cross,Short,Unaligned,Incomplete,NullCPU,Sync}){
        reset();fault=f;Ath10kDMABuffer bad;
        assert(!bad.allocate(65536,128));assert(bad.allocationAttempts()==2 && !bad.allocated());
        assert(!IOBufferMemoryDescriptor::live && !IODMACommand::last);
        if(f==Cross)assert(!strcmp(bad.allocationFailureEvidence().detail,"dma-span-crosses-32bit"));
        if(f==High)assert(!strcmp(bad.allocationFailureEvidence().detail,"dma-address-above-32bit"));
        if(f==Incomplete)assert(!strcmp(bad.allocationFailureEvidence().detail,"dma-mapping-incomplete"));
        bad.release();assert(bad.allocationFailureEvidence().requestedBytes==65536);
    }
    reset();Ath10kDMABuffer invalid;
    assert(!invalid.allocate(0,128) && !invalid.allocate(100,3));
    assert(!invalid.allocate(0x100000000ULL,128) && !invalid.allocate(128,0x100000000ULL));
    assert(masks.empty());
    std::puts("DMA production helper passed: low32/default and high-physical/IOMMU paths, split bounce segments, bounded fallback, span/offset guards, cache/sync and 14 failure cleanups.");
}
