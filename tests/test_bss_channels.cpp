#include <cassert>
#include <cstdio>
#include <vector>
#include <utility>
#include <cstring>
#include "Ath10kBSS.hpp"

static std::vector<UInt8> beacon(UInt8 channel,bool ds,bool ht,UInt8 id=1,bool sameName=true){
    std::vector<UInt8> f(36);f[0]=0x80;f[16]=2;f[21]=id;f[32]=100;f[34]=1;
    f.insert(f.end(),{0,4,'T','e','s',UInt8(sameName?'t':'X')});
    if(ds)f.insert(f.end(),{3,1,channel});
    if(ht){f.insert(f.end(),{61,22,channel});f.insert(f.end(),21,0);}
    return f;
}
static void record(Ath10k::WMIBSSCache &cache,const std::vector<UInt8> &f,UInt32 channel){
    Ath10k::recordWMIBSS(cache,f.data(),static_cast<UInt32>(f.size()),channel,42,0);
}
int main(){
    // The old parser rejects every DS-present 5 GHz beacon at f[p] > 14.
    // These tests intentionally exercise both DS-only and DS+HT variants.
    for(const auto &entry:Ath10k::kWMIScanPlan){
        const UInt8 channel=static_cast<UInt8>(entry.channel);
        for(unsigned variant=0;variant<3;++variant){
            auto frame=beacon(channel,variant!=0,variant!=1);
            Ath10k::WMIBSSCache cache;record(cache,frame,channel);
            if(cache.count!=1){std::fprintf(stderr,"rejected channel=%u ds=%u ht=%u reason=%s\n",channel,variant!=0,variant!=1,Ath10k::bssRejectName(cache.lastReject));return 1;}
            assert(cache.accepted==1 && !cache.malformed);
            assert(cache.entries[0].rxChannel==channel && cache.entries[0].advertisedChannel==channel);
        }
    }
    // Same and different SSIDs, both arrival orders, preserve both BSSIDs.
    for(bool sameName:{false,true})for(bool fiveFirst:{false,true}){
        Ath10k::WMIBSSCache cache;auto a=beacon(1,true,true,1),b=beacon(36,true,true,2,sameName);
        if(fiveFirst){record(cache,b,36);record(cache,a,1);}else {record(cache,a,1);record(cache,b,36);}
        assert(cache.count==2 && cache.entries[0].bssid[5]!=cache.entries[1].bssid[5]);
        assert(cache.entries[0].rxChannel!=cache.entries[1].rxChannel);
        assert((std::memcmp(cache.entries[0].ssid,cache.entries[1].ssid,4)==0)==sameName);
    }
    // Adjacent-channel reception remains valid within each band.
    for(auto channels:{std::pair<UInt8,UInt8>{1,2},{36,40}}){
        Ath10k::WMIBSSCache cache;record(cache,beacon(channels.first,true,true),channels.second);
        assert(cache.count==1 && cache.entries[0].advertisedChannel==channels.first && cache.entries[0].rxChannel==channels.second);
    }
    for(UInt8 invalid:{UInt8(0),UInt8(14),UInt8(15),UInt8(35),UInt8(37),UInt8(169),UInt8(255)}){
        Ath10k::WMIBSSCache cache;record(cache,beacon(invalid,true,false),36);
        assert(!cache.count && cache.rejects[Ath10k::BSSDS]==1);
    }
    for(auto channels:{std::pair<UInt8,UInt8>{1,36},{36,1}}){
        Ath10k::WMIBSSCache cache;record(cache,beacon(channels.first,true,false),channels.second);
        assert(!cache.count && cache.rejects[Ath10k::BSSDS]==1);
    }
    for(unsigned mode=0;mode<5;++mode){
        auto frame=beacon(36,true,true);
        if(mode==0)frame.insert(frame.end(),{3,1,36}); // duplicate DS
        if(mode==1)frame[43]=0; // malformed DS length, not an out-of-bounds read
        if(mode==2)frame[43]=255; // truncated element
        if(mode==3)frame[47]=40; // conflicting HT primary (after DS)
        if(mode==4)frame.resize(43); // truncated DS header
        Ath10k::WMIBSSCache cache;record(cache,frame,36);
        assert(!cache.count && cache.malformed==1);
    }
#ifndef ATH10K_LEGACY_BSS_REPRO
    // Rejection context survives later successful frames (unlike lastChannel).
    Ath10k::WMIBSSCache diagnostics;
    record(diagnostics,beacon(0,true,false),36);
    assert(diagnostics.receivedByBand[1]==1 && diagnostics.rejectedByBand[1]==1);
    assert(diagnostics.dsRejectChannel==36 && diagnostics.dsRejectLength==1 && !diagnostics.dsRejectValue);
    assert(!std::strcmp(diagnostics.dsRejectReason,"channel-unsupported"));
    record(diagnostics,beacon(1,true,true,2),1);
    assert(diagnostics.lastChannel==1 && diagnostics.lastRejectChannel==36 && diagnostics.dsRejectChannel==36);
    assert(diagnostics.acceptedByBand[0]==1 && !diagnostics.acceptedByBand[1]);
    record(diagnostics,beacon(36,true,true,3),36);
    assert(diagnostics.receivedByBand[1]==2 && diagnostics.acceptedByBand[1]==1);
    auto zeroLength=beacon(36,true,false);zeroLength[43]=0;
    record(diagnostics,zeroLength,36);
    assert(diagnostics.dsRejectLength==0 && diagnostics.dsRejectValue==0xffffffffu);
    assert(!std::strcmp(diagnostics.dsRejectReason,"length"));
#endif
    std::puts("BSS channels passed: 38 channels, DS-only/HT-only/DS+HT, same/different SSIDs in both orders, adjacent reception and malformed/cross-band guards.");
}
