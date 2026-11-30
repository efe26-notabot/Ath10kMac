#include <cassert>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
using UInt32=uint32_t;
using UInt64=uint64_t;
using IOPhysicalAddress=uint64_t;
struct IOMapper{};
static void IOLog(const char *, ...){}
namespace Ath10k {
constexpr UInt32 kCECount=8, kCEDescriptorSize=8, kCEDescriptorRingAlign=8;
struct CEHostConfig {UInt32 srcEntries,srcSizeMax,dstEntries;bool disableInterrupt,poll;const char *role;};
constexpr CEHostConfig kCEHostConfig[kCECount]={
    {16,256,0,false,false,"control"},{0,2048,512,false,false,"HTT"},
    {0,2048,128,false,false,"WMI RX"},{32,2048,0,false,false,"WMI TX"},
    {8192,256,0,true,false,"HTT TX"},{0,0,0,false,false,"unused"},
    {0,0,0,false,false,"target autonomous"},{2,2048,2,false,true,"diagnostic"}
};
}
enum class Ath10kCERingDirection : uint8_t { Source=0, Destination=1 };
struct MockCERing {
    static UInt32 maxCE4Entries;
    UInt32 id=0, size=0;
    bool allocate(UInt32 ce,Ath10kCERingDirection direction,UInt32 entries,IOMapper *){
        release();
        if(ce==4 && direction==Ath10kCERingDirection::Source && entries>maxCE4Entries)return false;
        id=ce;size=entries;return true;
    }
    void release(){id=0;size=0;}
    bool allocated() const{return size!=0;}
    UInt32 entries() const{return size;}
    UInt64 bytes() const{return size*Ath10k::kCEDescriptorSize;}
    const char *lastAllocationFailure() const{return "contiguous-physical-allocation";}
    IOPhysicalAddress physicalAddress() const {return 0x100000+id*0x1000;}
    UInt32 dmaAddress32() const{return static_cast<UInt32>(physicalAddress());}
};
UInt32 MockCERing::maxCE4Entries=8192;
class Ath10kPCIDevice {
public:
    MockCERing _ceSrcRings[Ath10k::kCECount];
    MockCERing _ceDstRings[Ath10k::kCECount];
    IOMapper *_dmaMapper=nullptr;
    bool _dmaMapperReady=true,_ceRingAllocationAttempted=false,_ceRingAllocationSucceeded=false;
    bool _dmaMapperUsedByRings=false,_ce4RingFallbackUsed=false;
    UInt32 _ceRingAllocatedCount=0,_ceRingSyncOutCount=0,_ceRingSyncOutFailureCount=0;
    UInt32 _ce4RingEntries=0,_ce4RingRetryCount=0;
    UInt64 _ceRingAllocatedBytes=0;
    const char *_ce4RingLastAllocationFailure="not-attempted";
    const char *_ce4RingFirstAllocationFailure="none";
#include "ce4_effective_config.inc"
    bool allocateCERings();
    void releaseCERings();
};
#include "ce4_ring_methods.inc"
static void check(UInt32 maxEntries, bool shouldSucceed, UInt32 selected, UInt32 retries){
    MockCERing::maxCE4Entries=maxEntries;
    Ath10kPCIDevice d;
    assert(d.allocateCERings()==shouldSucceed);
    assert(d._ce4RingRetryCount==retries);
    if(shouldSucceed){
        assert(d._ceRingAllocatedCount==7);
        assert(d._ce4RingEntries==selected);
        assert(d._ceSrcRings[4].entries()==selected);
        assert(d.ceHostConfig(4).srcEntries==selected);
        assert(d.ceHostConfig(3).srcEntries==32);
        assert(d._ce4RingFallbackUsed==(selected!=8192));
        assert((d._ce4RingFirstAllocationFailure[0]=='n')==(selected==8192));
        assert(d._ceRingAllocatedBytes==5504+selected*8+32);
        assert(d._ce4RingLastAllocationFailure[0]=='n'); // none
        for(UInt32 i=0;i<selected;++i){
            UInt32 next=(i+1)&(selected-1);
            assert(next<d._ceSrcRings[4].entries());
            if(i==selected-1)assert(next==0);
        }
    }else{
        assert(d._ce4RingEntries==0);
        assert(!d._ceSrcRings[4].allocated());
        assert(d.ceHostConfig(4).srcEntries==8192);
        for(UInt32 i=0;i<Ath10k::kCECount;++i)
            assert(!d._ceSrcRings[i].allocated()&&!d._ceDstRings[i].allocated());
    }
}
int main(){
    check(8192,true,8192,0);
    check(4096,true,4096,1);
    check(2048,true,2048,2);
    check(1024,true,1024,3);
    check(512,false,0,3);
    std::puts("CE4 production allocator/effective-config regression passed (default, 3 fallbacks, clean failure).");
}
