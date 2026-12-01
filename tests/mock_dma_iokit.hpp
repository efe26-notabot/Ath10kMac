#pragma once
#include <cassert>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <vector>
#include "Ath10kHTC.hpp"
#ifndef ATH10K_PAYLOAD_CACHE
#define ATH10K_PAYLOAD_CACHE 1
#endif
using IOPhysicalAddress=UInt64;using IOReturn=int;
constexpr int kernel_task=0,kIOReturnSuccess=0,kIOReturnNotReady=1;
constexpr UInt32 kIOMemoryPhysicallyContiguous=1,kIODirectionInOut=2,kIOMapInhibitCache=4,kIOMapCopybackCache=8;
constexpr UInt32 kIODirectionOut=16,kIODirectionIn=32,kIODMACommandOutputHost64=1;
static void OSSynchronizeIO(){}
struct IOMapper {};
enum Fault { None, Allocate, Prepare, Command, SetDescriptor, Generate, Count,
    Zero, High, Cross, Short, Unaligned, Incomplete, NullCPU, Sync };
static Fault fault=None;
static bool failLow=false,splitHigh=false;
static std::vector<UInt64> masks;
static UInt64 maxRequest=0xffffffffffffffffULL,nextDMA=0x200000;
static int failAfterLive=-1;
static std::vector<UInt64> requests;
struct IOBufferMemoryDescriptor {
    inline static UInt32 options=0;inline static int live=0;
    std::vector<UInt8> data;bool prepared=false;UInt64 mask,dma;
    IOBufferMemoryDescriptor(UInt64 bytes,UInt64 m):data(bytes,0xa5),mask(m),dma(nextDMA){++live;nextDMA+=((bytes+4095)&~4095ULL)+4096;}
    static IOBufferMemoryDescriptor *inTaskWithPhysicalMask(int,UInt32 opts,UInt64 bytes,UInt64 mask){
        masks.push_back(mask);requests.push_back(bytes);options=opts;
        if(fault==Allocate || bytes>maxRequest || (failAfterLive>=0 && live>=failAfterLive) || (failLow && mask<=0xffffffffULL))return nullptr;
        return new IOBufferMemoryDescriptor(bytes,mask);
    }
    int prepare(){if(fault==Prepare)return 2;prepared=true;return 0;}
    void complete(){assert(prepared);prepared=false;}
    void release(){assert(!prepared);--live;delete this;}
    void *getBytesNoCopy(){return fault==NullCPU?nullptr:data.data();}
    UInt64 getPhysicalAddress(){return mask<=0xffffffffULL?dma:0x100000000ULL+dma;}
};
struct IODMACommand {
    enum {kMapped=1};struct Segment64 {UInt64 fIOVMAddr,fLength;};
    inline static IODMACommand *last=nullptr;
    IOBufferMemoryDescriptor *descriptor=nullptr;std::vector<UInt8> device;
    static IODMACommand *withSpecification(UInt32,UInt32 bits,UInt32,UInt32 mode,UInt32,UInt32,IOMapper *,void *){
        assert(bits==32 && mode==kMapped);
        if(fault==Command)return nullptr;
        last=new IODMACommand;return last;
    }
    int setMemoryDescriptor(IOBufferMemoryDescriptor *d){
        assert(d->prepared);if(fault==SetDescriptor)return 2;
        descriptor=d;device=d->data;return 0;
    }
    int gen64IOVMSegments(UInt64 *offset,Segment64 *s,UInt32 *n){
        assert(*n==1);
        if(fault==Generate)return 2;
        *s={descriptor->dma,descriptor->data.size()};*offset=s->fLength;
        if(fault==Count)*n=0;
        if(fault==Zero)s->fIOVMAddr=0;
        if(fault==High)s->fIOVMAddr=0x100000000ULL;
        if(fault==Cross)s->fIOVMAddr=0xffffff80ULL;
        if(fault==Short || (splitHigh && descriptor->mask>0xffffffffULL && descriptor->data.size()>4096))s->fLength=*offset=4096;
        if(fault==Unaligned)++s->fIOVMAddr;
        if(fault==Incomplete)*offset=4096;
        return 0;
    }
    int synchronize(UInt32 direction){
        if(fault==Sync)return 2;
        if(direction==kIODirectionOut)device=descriptor->data;
        else {assert(direction==kIODirectionIn);descriptor->data=device;}
        return 0;
    }
    void clearMemoryDescriptor(){descriptor=nullptr;}
    void release(){assert(!descriptor);delete this;last=nullptr;}
};
#include "dma_methods.inc"
