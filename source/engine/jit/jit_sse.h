#pragma once
#include "engine/engine.h"
#include "engine/jit/jit_arm64.h"
#include <cstddef>
namespace tj::engine::jit {
// v24..v26 are caller-volatile and are outside the direct-x87 register set
// (d0..d7/d16..d23). No host call, integer flags, or FP environment change.
inline uint32_t SseLdrQ(unsigned q,unsigned x){return 0x3DC00000u|(x<<5)|q;}
inline uint32_t SseStrQ(unsigned q,unsigned x){return 0x3D800000u|(x<<5)|q;}
// The guest XMM file begins at byte 148, rather than a 16-byte boundary.
// LDUR/STUR Q provide a signed byte offset for the first seven registers and
// avoid constructing a second address for each load/store. XMM7 uses ADD+LDR.
inline void SseLoadCpu(a64::Asm& a,unsigned q,unsigned cpu,unsigned reg){
    const unsigned offset=offsetof(CpuState,xmm)+reg*16;
    if(offset<=255)a.Put(0x3CC00000u|(offset<<12)|(cpu<<5)|q);
    else{a.Put(a64::ADDXi(16,cpu,offset));a.Put(SseLdrQ(q,16));}
}
inline void SseStoreCpu(a64::Asm& a,unsigned q,unsigned cpu,unsigned reg){
    const unsigned offset=offsetof(CpuState,xmm)+reg*16;
    if(offset<=255)a.Put(0x3C800000u|(offset<<12)|(cpu<<5)|q);
    else{a.Put(a64::ADDXi(16,cpu,offset));a.Put(SseStrQ(q,16));}
}
inline uint32_t SseIns(unsigned d,unsigned lane,unsigned s,unsigned source){
    return 0x6E000400u|((4u|(lane<<3))<<16)|(source<<13)|(s<<5)|d;
}
struct PackedSseRegisterOp { uint8_t opcode,modrm,imm; };
inline uint32_t SseMoveQ(unsigned d,unsigned s){return 0x4EA01C00u|(s<<16)|(s<<5)|d;}
// Register-only runs have no guest memory access, helper, exception exit or
// observation boundary. Keep their XMM values in v24..v30, then publish every
// changed register once. v31 is the shuffle temporary; x87's v0..v23 are intact.
// Refuse before emitting anything if the run needs all eight guest XMM slots.
inline bool EmitPackedSseRegisterRun(a64::Asm& a,const PackedSseRegisterOp* ops,unsigned n,unsigned cpu){
    if(n<2||n>64)return false;
    unsigned used=0,input=0,dirty=0;
    for(unsigned i=0;i<n;++i){
        const auto o=ops[i];
        if((o.modrm>>6)!=3 || (o.opcode!=0x28&&o.opcode!=0x29&&o.opcode!=0x58&&o.opcode!=0x59&&o.opcode!=0xc6))return false;
        unsigned d=(o.modrm>>3)&7,s=o.modrm&7;
        if(o.opcode==0x29){const unsigned t=d;d=s;s=t;}
        if((o.opcode==0x28||o.opcode==0x29)&&d==s)continue;
        const unsigned reads=(1u<<s)|((o.opcode==0x28||o.opcode==0x29)?0:(1u<<d));
        input|=reads&~dirty;dirty|=1u<<d;used|=reads|(1u<<d);
    }
    if(__builtin_popcount(used)>7)return false;
    unsigned host[8]{},next=24;
    for(unsigned r=0;r<8;++r)if(used&(1u<<r)){
        host[r]=next++;if(input&(1u<<r))SseLoadCpu(a,host[r],cpu,r);
    }
    for(unsigned i=0;i<n;++i){
        const auto o=ops[i];unsigned d=(o.modrm>>3)&7,s=o.modrm&7;
        if(o.opcode==0x29){const unsigned t=d;d=s;s=t;}
        if(o.opcode==0x28||o.opcode==0x29){if(d!=s)a.Put(SseMoveQ(host[d],host[s]));}
        else if(o.opcode==0xc6){
            a.Put(SseIns(31,0,host[d],o.imm&3));a.Put(SseIns(31,1,host[d],(o.imm>>2)&3));
            a.Put(SseIns(31,2,host[s],(o.imm>>4)&3));a.Put(SseIns(31,3,host[s],(o.imm>>6)&3));
            a.Put(SseMoveQ(host[d],31));
        }else a.Put((o.opcode==0x58?0x4E20D400u:0x6E20DC00u)|(host[s]<<16)|(host[d]<<5)|host[d]);
    }
    for(unsigned r=0;r<8;++r)if(dirty&(1u<<r))SseStoreCpu(a,host[r],cpu,r);
    return true;
}
struct PackedSseMemory {
    uint32_t guestBase=0,guestSize=0,guardShift=12;
    uint64_t hostBase=0,guardBase=0;
};
// A slow branch occurs before any destination is changed. The existing
// SseExec tail retains misalignment, alias, fault and watched-store semantics.
inline bool EmitPackedSse(a64::Asm& a,uint8_t opcode,uint8_t modrm,uint8_t imm,
                          unsigned cpu,unsigned ea,const PackedSseMemory& memory,unsigned slow){
    using namespace a64;
    if(opcode!=0x28&&opcode!=0x29&&opcode!=0x58&&opcode!=0x59&&opcode!=0xC6)return false;
    const unsigned reg=(modrm>>3)&7,rm=modrm&7;
    const bool mem=(modrm>>6)!=3;
    if(mem){
        if(!memory.hostBase||memory.guestSize<16)return false;
        a.Put(MOVZ(16,15));a.Put(AND(16,ea,16));a.Cbnz(16,slow);
        a.AddImm32(16,ea,-(int32_t)memory.guestBase,17);
        a.MovImm32(17,memory.guestSize-16);a.Put(CMPr(16,17));a.Bc(C_HI,slow);
        if(opcode==0x29){
            a.LdLitX(17,memory.guardBase);a.Put(LSRi(16,ea,memory.guardShift));
            a.Put(LDRBreg(16,17,16));a.Cbnz(16,slow);
            // Sixteen-byte alignment ensures this access fits a guard line.
        }
        a.LdLitX(17,memory.hostBase-memory.guestBase);a.Put(ADDXr(17,17,ea));
    }
    if(opcode==0x28){
        if(!mem && reg==rm)return true;
        if(mem)a.Put(SseLdrQ(25,17));else SseLoadCpu(a,25,cpu,rm);
        SseStoreCpu(a,25,cpu,reg);
    }else if(opcode==0x29){
        if(!mem && reg==rm)return true;
        SseLoadCpu(a,25,cpu,reg);
        if(mem)a.Put(SseStrQ(25,17));else SseStoreCpu(a,25,cpu,rm);
    }else{
        SseLoadCpu(a,24,cpu,reg);
        const unsigned source=(!mem&&reg==rm)?24:25;
        if(source!=24){if(mem)a.Put(SseLdrQ(25,17));else SseLoadCpu(a,25,cpu,rm);}
        if(opcode==0xC6){
            a.Put(SseIns(26,0,24,imm&3));a.Put(SseIns(26,1,24,(imm>>2)&3));
            a.Put(SseIns(26,2,source,(imm>>4)&3));a.Put(SseIns(26,3,source,(imm>>6)&3));
            SseStoreCpu(a,26,cpu,reg);
        }else{
            a.Put((opcode==0x58?0x4E20D400u:0x6E20DC00u)|(source<<16)|(24<<5)|24);
            SseStoreCpu(a,24,cpu,reg);
        }
    }
    return true;
}
}
