#include <memory>
#include "mock_dma_iokit.hpp"
#include "Ath10kRxBuffers.hpp"

struct RxBuffers {
    Ath10k::RxSetupState state;
    Ath10kDMABuffer index,ring,buffers[Ath10k::kHTTRxPosted];
    ~RxBuffers(){index.release();ring.release();for(auto &buffer:buffers)buffer.release();}
    const char *prepare(IOMapper *mapper=nullptr){
        return Ath10k::prepareHTTRxBuffers(state,index,ring,buffers,mapper);
    }
};
static void reset(){
    assert(!IOBufferMemoryDescriptor::live && !IODMACommand::last);
    fault=None;failLow=false;splitHigh=false;failAfterLive=-1;
    masks.clear();requests.clear();maxRequest=~0ULL;nextDMA=0x200000;
}
int main(){
    for(bool mapped:{false,true}){
        reset();maxRequest=8192;
        // Reproduce fragmentation: the old initial contiguous payload cannot
        // be allocated, while all small mappings and the address ring fit.
        Ath10kDMABuffer oldPool;
        assert(!oldPool.allocate(UInt64(Ath10k::kHTTRxPosted)*Ath10k::kHTTRxBufferBytes,128,nullptr,Ath10kDMABuffer::Role::Payload));
        assert(!strcmp(oldPool.lastAllocationFailure(),"contiguous-physical-allocation"));
        requests.clear();masks.clear();
        auto rx=std::make_unique<RxBuffers>();IOMapper mapper;
        splitHigh=mapped;
        assert(!rx->prepare(mapped?&mapper:nullptr));
        assert(!strcmp(rx->state.allocation.status,"ready") && rx->state.allocation.allocatedBuffers==1023);
        assert(!rx->state.ringOwned && !rx->state.submitted);
        const auto *ring=static_cast<const UInt8 *>(rx->ring.virtualAddress());
        for(UInt32 i=0;i<2048;++i){
            const UInt32 address=Ath10k::wmiReadLE32(ring+4*i);
            if(i<1023){
                assert(address==rx->buffers[i].dmaAddress() && address==rx->state.addresses[i]);
                assert(rx->state.bufferIds[i]==i && address%128==0);
                if(i)assert(address!=rx->state.addresses[i-1]+2048); // deliberately noncontiguous
                assert(rx->buffers[i].usesCache()==bool(ATH10K_PAYLOAD_CACHE));
                assert(rx->buffers[i].syncOutCount()>=2);
            }else assert(!address);
        }
        assert(Ath10k::wmiReadLE32(static_cast<const UInt8 *>(rx->index.virtualAddress()))==1023);
        for(auto bytes:requests)assert(bytes<=8192);
        // No allocate/clear/write is permitted after the ring was handed off,
        // including an uncertain RX_RING_CFG doorbell.
        rx->state.ringOwned=true;const auto calls=requests.size();
        assert(!strcmp(rx->prepare(),"htt-rx-allocation-owned") && calls==requests.size());
        assert(rx->state.allocation.allocatedBuffers==1023);
        rx.reset();assert(!IOBufferMemoryDescriptor::live);
    }
    // Early and partial failure must identify index, ring, or exact payload,
    // keep ownership unsubmitted, and permit complete cleanup by the caller.
    for(int live:{0,1,2,39,1024}){
        reset();failAfterLive=live;auto rx=std::make_unique<RxBuffers>();
        const char *error=rx->prepare();assert(error);
        auto &a=rx->state.allocation;
        assert(!rx->state.ringOwned && !rx->state.submitted);
        assert(!strcmp(a.status,"allocation-failed") && a.backingAttempts==2);
        assert(!strcmp(a.failure,"contiguous-physical-allocation") && !strcmp(a.detail,"descriptor-allocation"));
        if(live<2){
            assert(!strcmp(a.component,live==0?"index":"ring"));
            assert(!strcmp(error,live==0?"htt-rx-index-allocation":"htt-rx-ring-allocation"));
            assert(!a.allocatedBuffers && a.bufferId==0xffffffffu);
        }else {
            assert(!strcmp(error,"htt-rx-buffer-allocation") && !strcmp(a.component,"payload"));
            assert(a.allocatedBuffers==UInt32(live-2) && a.bufferId==UInt32(live-2) && a.requestedBytes==2048);
        }
        rx.reset();assert(!IOBufferMemoryDescriptor::live);
    }
    // The real DMA helper still rejects malformed device-visible mappings.
    for(auto f:{High,Cross,Short,Incomplete,NullCPU,Sync}){
        reset();fault=f;auto rx=std::make_unique<RxBuffers>();
        assert(rx->prepare() && !strcmp(rx->state.allocation.component,f==Cross?"ring":"index"));
        assert(!rx->state.allocation.allocatedBuffers && !rx->state.ringOwned);
        rx.reset();assert(!IOBufferMemoryDescriptor::live);
    }
    reset();
    std::puts("HTT RX allocation passed: real DMA helper, fragmented-memory model, 1023 independent cached/uncached mappings, mapper fallback, ownership guard and precise partial-failure cleanup.");
}
