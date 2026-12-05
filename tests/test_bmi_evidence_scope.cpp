#define ATH10K_OTP_FLOW_TEST
#include "test_board_flow.cpp"
#include "bmi_transport_methods.inc"
#include "bmi_identity_method.inc"

// Exercise the actual transport across identity -> firmware readback. The
// initial query deliberately leaves the retained evidence flag true, matching
// the report. Diagnostics must not become a per-command DMA operation.
class BMISequence : public Ath10kPCIDevice {
public:
    unsigned diagnosticDMAs=0, memoryReplies=0;
    bool suppressReply=false, failDiagnostic=false;
    explicit BMISequence(bool qca9377=true) {
        _deviceId=qca9377?Ath10k::kQCA9377Device:Ath10k::kQCA6174Device;
        _selectedHw=Ath10k::findCandidate(_deviceId,qca9377?1:10);
        _regs.allowRX=true; _regs.romSnapshot=true;
        _ceDstRings[1].size=4096;
        exchange=[this](const void *p,UInt32 n,void *out,UInt32 &bytes) {
            return bmiTransportExchange(p,n,out,bytes);
        };
        diagReadHook=[this](UInt32 address,void *out,UInt32 bytes) {
            ++diagnosticDMAs;
            if(failDiagnostic){_ceDiagTransferUncertain=true;return false;}
            memset(out,0,bytes);
            if(bytes==8){
                assert(address>=0x0044ee48 && address<0x0044ef48);
                const UInt32 pointer=0xa114f000;
                memcpy(out,&pointer,sizeof(pointer));
            }else{assert(bytes==12 && address==0x0044f000);}
            return true;
        };
        _regs.consume=[this]() {
            assert(_regs.rxPosts==_regs.posts); // RX is posted before TX.
            auto *tx=static_cast<Ath10k::CEDescriptor32 *>(_ceSrcRings[0].virtualAddress());
            const auto &descriptor=tx[_regs.read];
            auto *request=static_cast<const UInt32 *>(_bmiRequestBuffer.virtualAddress());
            auto *rx=static_cast<Ath10k::CEDescriptor32 *>(_ceDstRings[1].virtualAddress());
            const UInt32 slot=(_regs.rxWritten+511u)&511u;
            assert(rx[slot].nbytes==0 && rx[slot].address==_bmiResponseBuffer.dmaAddress());
            if(suppressReply)return;
            UInt32 length=0;
            if(request[0]==8){
                assert(descriptor.nbytes==4);
                Ath10k::BMIGetTargetInfoResponse info{12,_deviceId==Ath10k::kQCA9377Device?0x05020001u:0x05030000u,8};
                memcpy(_bmiResponseBuffer.virtualAddress(),&info,sizeof(info));length=sizeof(info);
            }else{
                assert(request[0]==2 && descriptor.nbytes==12 && request[2]==256);
                length=256;memset(_bmiResponseBuffer.virtualAddress(),0x5a,length);++memoryReplies;
            }
            rx[slot].nbytes=static_cast<UInt16>(length);
            _regs.rxRead=_regs.rxWritten;
        };
    }
    bool readMemory() {
        Ath10k::BMIReadMemoryRequest request{2,0xa0400,256};
        UInt8 response[256]{};UInt32 length=sizeof(response);
        if(!bmiTransportExchange(&request,sizeof(request),response,length))return false;
        assert(length==sizeof(response));
        for(auto byte:response)assert(byte==0x5a);
        return true;
    }
    bool queryAgain() {
        UInt32 command=8,length=12;Ath10k::BMIGetTargetInfoResponse info{};
        return bmiTransportExchange(&command,sizeof(command),&info,length);
    }
};

int main() {
    for(bool qca9377:{true,false}) {
        BMISequence d(qca9377);
        assert(d.runBMIGetTargetInfoTest() && d._bmiGetTargetInfoSucceeded);
        assert(d._bmiEvidenceCondition && d._bmiEvidenceCaptured[0]);
        const unsigned expected=qca9377?4:0;
        assert(d.diagnosticDMAs==expected);
        UInt32 retained[2][2][18];memcpy(retained,d._bmiEvidenceCE,sizeof(retained));
        // Same number of normal BMI reads as the QCA9377 field snapshot.
        for(unsigned i=0;i<2899;++i) {
            assert(d.readMemory());
            assert(d.diagnosticDMAs==expected);
        }
        assert(d.memoryReplies==2899 && d.queryAgain());
        assert(d.diagnosticDMAs==expected && !d._bmiTransferUncertain);
        assert(memcmp(retained,d._bmiEvidenceCE,sizeof(retained))==0);
        // A later READ_MEMORY timeout must not run the identity ROM probe.
        d.suppressReply=true;
        assert(!d.readMemory() && d._bmiTimedOut && d._bmiTransferUncertain);
        assert(d.diagnosticDMAs==expected && !d._bmiEvidenceCaptured[1]);
        assert(memcmp(retained,d._bmiEvidenceCE,sizeof(retained))==0);
        const auto posts=d._regs.posts;
        assert(!d.readMemory() && d._regs.posts==posts); // No uncertain-DMA retry.
    }
    {BMISequence d;d.failDiagnostic=true;
        assert(!d.runBMIGetTargetInfoTest() && d.diagnosticDMAs==1);
        assert(d._ceDiagTransferUncertain && !d._regs.posts && !d._regs.rxPosts);}
    puts("BMI evidence scope passed: actual identity/transport, retained flag, 2899 readback replies per chip, post-download query, timeout, no DMA retry and diagnostic-failure stop.");
}
