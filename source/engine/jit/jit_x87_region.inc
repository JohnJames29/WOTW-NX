// Included inside BlockEmit, after jit_x87_inline.inc.
//
// v0.90 x87 REGIONS (masked fast memory only).
//
// The v0.81 island design commits once per island and every island ends at its
// single terminal store, so a typical float routine (fld/fmul/.../fstp, with
// integer moves interleaved) paid the full entry proof, shadow publication and
// tag rotation at every store and at every integer instruction. A region keeps
// the x87 stack in d0..d7 across ALL of that:
//
//   * Logical slot k (ST(i) relative to the region's entry TOP) lives in dk,
//     exactly as in an island, so entry proofs and bridges are shared.
//   * Stores commit in guest program order, immediately, with the same
//     rounding, PE and (where observable) C1 computation as the island path.
//   * Helper-free integer instructions execute inside the region. w6 (status)
//     is spilled to fpu.sw around them; d0..d23 are never touched by them.
//   * An ENTRY refusal executes a cold copy of the original per-op path
//     (helper batches), so it costs what v0.81 cost and stays in the block.
//   * A refusal at op j (an operand/result class check, a store into the
//     translated-code range) first materializes the exact x87 state as of op j
//     (shadow values, head/TOP, tags, status), executes op j through the
//     original helper, and leaves the block at op j+1.
//   * An integer store that needs the SMC slow path materializes first,
//     completes through JitStoreSlow, and leaves the block at the next op.
//
// Deliberate semantic narrowing, documented in docs/V090_JIT.md: masked
// sticky exception flags DE (denormal operand), UE and OE on stores are not
// raised by the inline path. Every numeric result and every stored bit is
// identical; C0..C3, C1, PE, IE (NaN/Inf inputs refuse) and TOP stay exact.
struct X87RegionPlan {
    uint32_t n=0,x87=0,ints=0,normal=0,empty=0;
    bool c1[kMaxBlockOps+1]{};
};
struct X87Snap { uint32_t written=0,tags=0,active=0,head=0; };
X87Snap regionSnaps[512];
uint32_t nRegionSnaps=0;
int regionCtx=-1;            // >=0 while emitting a region's integer op: tails need it
bool regionNoCall=false;     // a helper call inside a region's hot path is a bug
bool regionFailed=false;
bool regionsUsed=false;
bool regionsOn=false;
const bool* deadArr=nullptr;

bool RegionIntSafe(const JitOp& o) const {
    if(o.flags&(HF_OP16|HF_SEGFS))return false;
    switch(o.form){
    case F_NOP:case F_MOV_R_RM32:case F_MOV_RM32_R:case F_MOV_R_IMM32:case F_MOV_RM32_IMM:
    case F_ALU_R_RM32:case F_ALU_RM32_R:case F_ALU_RM32_IMM:case F_ALU_EAX_IMM:
    case F_TEST_RM32_R:case F_TEST_RM32_IMM:case F_LEA:case F_INC_R:case F_DEC_R:
    case F_MOVZX8:case F_MOVZX16:case F_MOVSX8:case F_MOVSX16:
    case F_MOV_R8_RM8:case F_MOV_RM8_R8:case F_MOV_R8_IMM:case F_MOV_RM8_IMM:
    case F_TEST_RM8_R:case F_TEST_RM8_IMM:case F_TEST8_AL_IMM:
    case F_ALU8_R_RM8:case F_ALU8_RM8_R:case F_ALU8_RM8_IMM:case F_ALU8_AL_IMM:
    case F_PUSH_R:case F_POP_R:case F_PUSH_IMM:
        return true;
    case F_IMUL_R_RM_IMM:case F_IMUL_R_RM:case F_CDQ:
        return g_r10Optimize;
    default:return false;
    }
}

// Simulates the logical stack exactly like MakeInlineX87Plan, but continues
// across stores and helper-free integer ops. A conflicting/unsupported op ends
// the region before it; the region always ends with an x87 op.
X87RegionPlan MakeX87RegionPlan(uint32_t first) const {
    X87RegionPlan plan;
#if defined(TJ_SWITCH_TRANSLATED)
    if(!regionsOn || !g_r10Optimize || !g_fastMemOn || !g_maskedMem || !GuestHostBase() || GuestSize()<8)return plan;
    int state[8]{};int head=0;uint32_t normal=0,empty=0;
    uint32_t last=~0u,x87=0,ints=0,intsAtLast=0;
    for(uint32_t j=first;j<nOps;++j){
        const auto& o=ops[j];
        if(o.form!=F_X87){if(!RegionIntSafe(o))break;++ints;continue;}
        const uint8_t k=InlineX87Kind(o);
        int st[8];for(int s=0;s<8;++s)st[s]=state[s];
        int h=head;uint32_t nm=normal,em=empty;bool ok=true;
        auto read=[&](int slot){if(st[slot]==3)return false;if(!st[slot]){nm|=1u<<slot;st[slot]=1;}return true;};
        auto pop=[&](){st[h]=3;h=(h+1)&7;};
        const int other=(h+(o.rm&7))&7,kind=(o.rm>>3)&7;
        if(k==1 || k==18 || k==51 || k==52 || k==5 || k==56 || k==57 || k==76){
            if(k==5 && !read(other))ok=false;
            const int next=(h-1)&7;
            if(ok && st[next]==1)ok=false;
            if(ok){if(!st[next])em|=1u<<next;h=next;st[h]=1;}
        }else if(k==78){st[other]=3;}
        else if(k==77){ok=read(h);if(ok)pop();}
        else if(k==6){ok=read(h)&&read(other);}
        else if(k==9 || k==34){ok=read(h);if(ok){st[other]=1;if(k==9)pop();}}
        else if(k==10){}
        else if(k==49 || k==50 || k==53 || k==54 || k==55){ok=read(h);}
        else if(k==2 || k==14 || k==19 || k==20){ok=read(h);if(ok && (k==2 || k==20))pop();}
        else{
            const bool mem=k==3 || k==4 || (k>=11 && k<=13) || (k>=15 && k<=17) || (k>=21 && k<=28) || (k>=60 && k<=75);
            const bool reg=(k>=35 && k<=48) || k==7 || k==8 || (k>=29 && k<=33);
            if(!mem && !reg)ok=false;
            else{
                const int src=k==29?(h+1)&7:other;
                if(!read(h) || (reg && !read(src)))ok=false;
                else if(k==29){pop();pop();}
                else if(kind==2 || kind==3){if(kind==3)pop();}
                else{st[mem || o.b==0xD8?h:other]=1;if(reg && o.b==0xDE)pop();}
            }
        }
        if(!ok)break;
        for(int s=0;s<8;++s)state[s]=st[s];
        head=h;normal=nm;empty=em;last=j;++x87;intsAtLast=ints;
    }
    if(last==~0u)return plan;
    plan.n=last-first+1;plan.x87=x87;plan.ints=intsAtLast;plan.normal=normal;plan.empty=empty;
    bool needed=true;
    for(uint32_t j=plan.n;j-->0;){
        const auto& o=ops[first+j];
        if(o.form!=F_X87)continue;
        if(InlineX87Kind(o)==10)needed=true;
        else{plan.c1[j]=needed;needed=false;}
    }
#endif
    return plan;
}

struct RegionTrack { int state[8]; int head; uint32_t written,tags; };
uint32_t RegionSnapshot(const RegionTrack& t){
    if(nRegionSnaps>=512){A.Fail(Asm::BAD_TAILS);return 0;}
    X87Snap s;
    for(unsigned i=0;i<8;++i)if(t.state[i]==1)s.active|=1u<<i;
    s.written=t.written&s.active;s.tags=t.tags;s.head=(uint32_t)t.head&7;
    regionSnaps[nRegionSnaps]=s;
    return nRegionSnaps++;
}

// Publish the region state captured in `snap`. Uses w2..w6, w15, x16, x17 only;
// never w9..w11 (store-tail operands) or guest registers. entryEmpty is the
// set of logical slots proven empty at region entry.
void RegionPublish(const X87Snap& s,uint32_t entryEmpty,bool statusInReg){
    constexpr uint32_t off=offsetof(CpuState,fpu);
    if(!statusInReg)A.Put(LDRH(6,X_CPU,off+4));
    if(s.head){A.Put(UBFX(4,6,11,3));A.Put(ADDi(4,4,s.head));A.Put(BFI(6,4,11,3));}
    auto* shadow=X87FastJitShadow();
    A.LdLitX(X_P0,(uint64_t)(uintptr_t)shadow);
    A.Put(LDRw(2,X_P0,offsetof(X87JitShadow,head)));
    if(s.written)A.Put(MOVZ(4,1)); // dValid=1, rawValid=0
    for(unsigned slot=0;slot<8;++slot)if(s.written&(1u<<slot)){
        A.Put(ADDi(W_F1,2,slot));A.Put(UBFX(W_F1,W_F1,0,3));A.Put(LSLi(W_F1,W_F1,5));
        A.Put(ADDXr(X_P1,X_P0,W_F1));A.Put(STRd(slot,X_P1,offsetof(X87JitShadow::Ent,d)));
        A.Put(STRH(4,X_P1,offsetof(X87JitShadow::Ent,dValid)));
    }
    if(s.head){A.Put(ADDi(2,2,s.head));A.Put(UBFX(2,2,0,3));A.Put(STRw(2,X_P0,offsetof(X87JitShadow,head)));}
    const uint32_t changedTags=s.tags&~(entryEmpty&~s.active);
    if(s.head || changedTags)A.Put(UBFX(3,6,11,3));
    if(s.head)A.Put(STRw(3,X_P0,offsetof(X87JitShadow,top)));
    if(changedTags){
        A.AddImm32(3,3,-(int32_t)s.head,4);A.Put(UBFX(3,3,0,3));A.Put(LSLi(3,3,1));
        A.Put(LDRH(5,X_CPU,off+8));A.Put(ORR(5,5,5,16));A.Put(RORVw(5,5,3));
        uint32_t clear=0,emptyBits=0;
        for(unsigned slot=0;slot<8;++slot)if(changedTags&(1u<<slot)){
            clear|=3u<<(slot*2);if(!(s.active&(1u<<slot)))emptyBits|=3u<<(slot*2);
        }
        A.MovImm32(4,(~clear)&65535);A.Put(AND(5,5,4));
        if(emptyBits){A.MovImm32(4,emptyBits);A.Put(ORR(5,5,4));}
        for(unsigned slot=0;slot<8;++slot)if((changedTags&s.active)&(1u<<slot)){
            A.Put(FCMPzd(slot));A.Put(CSET(4,C_EQ));A.Put(ORR(5,5,4,slot*2));
        }
        A.Put(ORR(5,5,5,16));A.Put(SUB(3,WZR,3));A.Put(RORVw(5,5,3));A.Put(STRH(5,X_CPU,off+8));
    }
    A.Put(STRH(6,X_CPU,off+4));
    const uint32_t emptyNow=s.tags&~s.active;
    const uint32_t logicalEmpty=((emptyNow>>s.head)|(emptyNow<<(8-s.head)))&255;
    A.Put(MOVZ(29,1u|(logicalEmpty<<8)));
}

// FP load/store with a 32-bit zero-extended register offset (canonical guest
// address in w16 added to the masked window base x18).
static uint32_t FpLdStReg(bool wide,bool load,uint32_t t,uint32_t n,uint32_t m){
    return LdStReg(wide?3:2,load?1:0,t,n,m,2,false)|(1u<<26);
}
// Fetch `size` bytes for operand o into s16/d16 (fp) or W_MEM (integer; 2 =
// signed halfword). A refused constant address branches to fail.
void RegionFetch(const JitOp& o,uint32_t size,bool fp,uint32_t fail){
    auto put=[&](uint32_t host,uint32_t offset){
        if(fp)A.Put(size==8?LDRd(16,host,offset):LDRs(16,host,offset));
        else A.Put(size==2?LDRSHw(W_MEM,host,offset):LDRw(W_MEM,host,offset));
    };
    uint32_t host=0,offset=0;
    if(InlineX87LoadOffset(o,size,host,offset)){put(host,offset);return;}
    for(unsigned slot=0;slot<2;++slot){
        const auto& range=inlineX87ReadRanges[slot];
        if(!range.live || !InlineX87SameReadBase(o,range.base))continue;
        const uint32_t delta=(uint32_t)((int64_t)o.disp-range.min);
        if(size<=range.span && delta<=range.span-size){A.Put(ADDXi(X_P1,slot?3:1,delta));put(X_P1,0);return;}
    }
    const uint32_t ea=EmitEA(o);
    if(constantEA){
        const uint32_t va=GuestCanonicalAddress(constantVA),off=va-GuestBase();
        if(off>GuestSize()-size){A.Br(fail);return;}
        A.LdLitX(X_P1,(uint64_t)(uintptr_t)GuestHostBase()+off);put(X_P1,0);return;
    }
    A.Put(ANDmask28(X_P0,ea));
    if(fp)A.Put(FpLdStReg(size==8,true,16,X_MEM,X_P0));
    else A.Put(size==2?LdStReg(1,3,W_MEM,X_MEM,X_P0,2,false):LdStReg(2,1,W_MEM,X_MEM,X_P0,2,false));
}
// Float/double operand into d`fp`. NaN/Inf refuse (IE and NaN payload/sign
// rules stay with the exact unit). Denormal inputs are exact in binary64.
// w7 holds 0x01000000 for the single-precision class test (set per sub-run).
void RegionLoad(const JitOp& o,uint32_t fp,bool wide,uint32_t fail,int forwarded){
    if(forwarded>=0)A.Put(FMOVsw(16,GReg((uint32_t)forwarded)));
    else RegionFetch(o,wide?8:4,true,fail);
    if(wide){
        A.Put(FMOVxd(X_P0,16));A.Put(Bitfield(2,true,W_F0,X_P0,52,62));
        A.Put(CMPi(W_F0,2047));A.Bc(C_EQ,fail);
        A.Put(FMOVd(fp,16));
    }else{
        A.Put(FMOVws(W_MEM,16));
        A.Put(AddSubReg(false,true,false,WZR,7,W_MEM,0,1)); // cmn w7, w10, lsl #1
        A.Bc(C_CS,fail);
        A.Put(FCVTds(fp,16));
    }
}
void RegionIntegerLoad(const JitOp& o,uint32_t fp,uint32_t size,uint32_t fail){
    RegionFetch(o,size,false,fail);
    A.Put(0x1E620000u|(W_MEM<<5)|fp); // SCVTF Dd,Wn (exact)
}
// Address part of a region store; every refusal precedes any state change.
// 0: unconditionally refused (emit nothing more), 1: host [x18 + w16 uxtw],
// 2: host [x17] (constant address).
int RegionStoreAddr(const JitOp& o,uint32_t size,uint32_t fail){
    const uint32_t ea=EmitEA(o);
    if(constantEA){
        const uint32_t va=GuestCanonicalAddress(constantVA),off=va-GuestBase();
        if(off>GuestSize()-size){A.Br(fail);return 0;}
        if(!(va+size<=g_codeLo || va>=g_codeHi)){
            const uint32_t firstLine=va>>kGuardShift,lastLine=(va+size-1u)>>kGuardShift;
            if(lastLine>=kGuardPages){A.Br(fail);return 0;}
            A.LdLitX(X_P0,(uint64_t)(uintptr_t)(g_jitGuard+firstLine));A.Put(LDRB(W_F0,X_P0,0));
            if(lastLine!=firstLine){A.Put(LDRB(W_F1,X_P0,lastLine-firstLine));A.Put(ORR(W_F0,W_F0,W_F1));}
            A.Cbnz(W_F0,fail);
        }
        A.LdLitX(X_P1,(uint64_t)(uintptr_t)GuestHostBase()+off);
        return 2;
    }
    A.Put(ANDmask28(X_P0,ea));
    A.Put(SUBi(W_F0,X_P0,g_storeChkLo>>12,true));A.Put(CMPi(W_F0,(g_codeHi-g_storeChkLo)>>12,true));
    A.Bc(C_CC,fail);
    return 1;
}
// FILD m64: binary64 holds it exactly only within +-2^53; larger values refuse
// (the fast unit's own limit is the inclusive 2^53).
void RegionInt64Load(const JitOp& o,uint32_t fp,uint32_t fail){
    RegionFetch(o,8,true,fail);
    A.Put(FMOVxd(X_P0,16));
    A.Put(Bitfield(0,true,X_P1,X_P0,53,63));                 // asr x17, x16, #53
    A.Put(ADDXi(X_P1,X_P1,1));
    A.Put(AddSubImm(true,true,true,XZR,X_P1,1));            // cmp x17, #1
    A.Bc(C_HI,fail);
    A.Put(0x9E620000u|(X_P0<<5)|fp);                        // scvtf dN, x16 (exact)
}
// FISTP m64 under RC=nearest (the region environment): FCVTNS is IEEE
// round-to-nearest-even, exactly nearbyint(). |x| >= 2^62 refuses (indefinite and
// near-limit cases stay with the exact unit). PE / C1 as the fast unit.
void RegionStoreInt64(const JitOp& o,uint32_t head,bool c1,uint32_t fail){
    A.Put(FABSd(17,head));A.LdLitX(X_P0,0x43D0000000000000ull);A.Put(FMOVdx(18,X_P0));
    A.Put(FCMPd(17,18));A.Bc(C_GE,fail);
    const int where=RegionStoreAddr(o,8,fail);
    if(!where)return;
    A.Put(0x9E600000u|(head<<5)|W_MEM);                      // fcvtns x10, dHead
    if(c1){
        A.Put(0x9E620000u|(W_MEM<<5)|17);                    // scvtf d17, x10 (exact)
        A.Put(FCMPd(17,head));A.Put(CSET(4,C_NE));
        A.Put(FABSd(18,17));A.Put(FABSd(19,head));A.Put(FCMPd(18,19));A.Put(CSET(5,C_GT));
        A.Put(AND(5,5,4));InlineX87Clear(0x200);A.Put(ORR(6,6,4,5));A.Put(ORR(6,6,5,9));
    }else{
        const uint32_t skip=A.NewLabel();A.Tb(6,5,skip,true);
        A.Put(0x9E620000u|(W_MEM<<5)|17);
        A.Put(FCMPd(17,head));A.Put(CSET(4,C_NE));A.Put(ORR(6,6,4,5));
        A.Bind(skip);
    }
    A.Put(where==1?LdStReg(3,0,W_MEM,X_MEM,X_P0,2,false):STRx(W_MEM,X_P1,0));
}
// FST/FSTP m32/m64 from logical slot `head`. Address refusals precede every
// state change; the conversion itself cannot refuse (see header).
void RegionStore(const JitOp& o,uint32_t head,bool wide,bool c1,uint32_t fail){
    const uint32_t size=wide?8:4;
    const int where=RegionStoreAddr(o,size,fail);
    if(!where)return;
    const bool regOff=where==1;
    if(!wide){
        A.Put(FCVTsd(16,head));
        if(c1){
            A.Put(FCVTds(17,16));A.Put(FCMPd(17,head));A.Put(CSET(4,C_NE));
            A.Put(FABSd(18,17));A.Put(FABSd(19,head));A.Put(FCMPd(18,19));A.Put(CSET(5,C_GT));
            A.Put(AND(5,5,4));InlineX87Clear(0x200);A.Put(ORR(6,6,4,5));A.Put(ORR(6,6,5,9));
        }else{
            const uint32_t skip=A.NewLabel();A.Tb(6,5,skip,true);
            A.Put(FCVTds(17,16));A.Put(FCMPd(17,head));A.Put(CSET(4,C_NE));A.Put(ORR(6,6,4,5));
            A.Bind(skip);
        }
        A.Put(regOff?FpLdStReg(false,false,16,X_MEM,X_P0):STRs(16,X_P1,0));
    }else{
        if(c1)InlineX87Clear(0x200);
        A.Put(regOff?FpLdStReg(true,false,head,X_MEM,X_P0):STRd(head,X_P1,0));
    }
}

// Choose read ranges for the x87 sub-run [j, first+n) (stops at an integer op
// or right after FNSTSW AX, which can change an EA base) and set w7.
uint32_t RegionSubRun(uint32_t j,uint32_t end){
    uint32_t m=0;
    while(j+m<end && ops[j+m].form==F_X87){
        const bool ax=InlineX87Kind(ops[j+m])==10;++m;
        if(ax)break;
    }
    const bool fwd=InlineX87ForwardedStore(j)>=0;
    InlineX87ChooseReadRange(j,m,fwd);
    InlineX87ProveReadRange(0);
    bool single=false;
    for(uint32_t q=0;q<m;++q){
        const auto& o=ops[j+q];const uint8_t k=InlineX87Kind(o);
        if(!(o.flags&HF_ISREG) && (k==1 || ((k==3 || k==4 || (k>=11 && k<=13) || (k>=15 && k<=17)) && o.b==0xD8)))single=true;
    }
    if(single)A.Put(MOVZ(7,0x100,1));
    return j+m;
}

// v0.90 cross-block residency. After a region's final publication the stack is
// renormalized so d_i holds ST(i) for every active slot, and x29 bits 16..23
// record those slots ("resident": value in d_i, coherent with the published
// shadow entry and its valid/zero tag). Every helper call, dispatcher entry and
// x87 island/batch path rewrites x29 without these bits, and no other emitted
// code touches d0..d7, so a later region (any block) whose inputs are resident
// and whose pushed slots are known empty skips its whole entry proof.
void X87Rotate(uint32_t pending,uint32_t head){
    // Parallel move: d_i <- d_{(head+i)&7} for every i in pending.
    while(pending){
        bool progress=false;
        for(unsigned slot=0;slot<8;++slot)if(pending&(1u<<slot)){
            const unsigned source=(head+slot)&7;
            bool needed=false;
            for(unsigned other=0;other<8;++other)
                if(other!=slot && (pending&(1u<<other)) && ((head+other)&7)==slot)needed=true;
            if(source==slot || !needed){
                if(source!=slot)A.Put(FMOVd(slot,source));
                pending&=~(1u<<slot);progress=true;
            }
        }
        if(progress)continue;
        unsigned first=0;while(!(pending&(1u<<first)))++first;
        A.Put(FMOVd(16,first));unsigned slot=first;
        for(;;){
            const unsigned source=(head+slot)&7;
            A.Put(FMOVd(slot,source==first?16:source));pending&=~(1u<<slot);
            if(source==first)break;
            slot=source;
        }
    }
}

bool EmitX87Region(uint32_t first,const X87RegionPlan& rp){
    Cat category(*this,EC_X87);
    constexpr uint32_t off=offsetof(CpuState,fpu);
    const uint32_t n=rp.n,end=first+n;
    regionsUsed=true;regionEntryEmpty=rp.empty;
    Bill();cat=EC_X87IN;
    const uint32_t altEntry=A.NewLabel(),done=A.NewLabel(),ready=A.NewLabel();
    InlineX87Plan entry;entry.normal=rp.normal;entry.empty=rp.empty;entry.count=1;
    if(InlineX87BridgeEligible(entry)){
        const uint32_t cold=A.NewLabel();A.Cbz(29,cold);
        A.Put(LDRH(6,X_CPU,off+4));InlineX87Inputs(entry,altEntry,true);
        A.Br(ready);A.Bind(cold);
    }else if(g_x87Resident){
        const uint32_t slowIn=A.NewLabel();
        A.MovImm32(W_F0,1u|(rp.empty<<8)|(rp.normal<<16));
        A.Put(LogicReg(3,true,false,WZR,W_F0,29));      // bics wzr, w13, w29
        A.Bc(C_NE,slowIn);
        A.Put(LDRH(6,X_CPU,off+4));A.Br(ready);
        A.Bind(slowIn);
    }
    const uint32_t liveEnvironment=A.NewLabel();A.Cbnz(29,liveEnvironment);
    A.LdLitX(X_P0,(uint64_t)(uintptr_t)X87InlineGate());A.Put(LDRw(W_F0,X_P0,0));A.Cbz(W_F0,altEntry);
    A.LdLitX(X_P0,(uint64_t)(uintptr_t)GuestMemoryFaultFlag());A.Put(LDRB(W_F0,X_P0,0));A.Cbnz(W_F0,altEntry);
    A.Put(LDRH(W_F0,X_CPU,off));A.Put(CMPi(W_F0,0x027F));A.Bc(C_NE,altEntry);
    A.Bind(liveEnvironment);
    A.Put(LDRH(6,X_CPU,off+4));InlineX87Inputs(entry,altEntry);
    A.Bind(ready);
    Bill();cat=EC_X87;

    RegionTrack t{};
    for(unsigned s=0;s<8;++s)if(rp.normal&(1u<<s))t.state[s]=1;
    bool binary32[8]{};
    struct Bound{bool known=false;int quantum=0,magnitude=0;} bounds[8];
    auto pop=[&](){t.state[t.head]=3;t.tags|=1u<<t.head;binary32[t.head]=false;bounds[t.head]={};t.head=(t.head+1)&7;};
    auto wrote=[&](int slot){t.state[slot]=1;t.written|=1u<<slot;t.tags|=1u<<slot;};
    bool statusInReg=true;
    uint32_t subEnd=first;
    for(uint32_t j=first;j<end;++j){
        const auto& o=ops[j];
        if(o.form!=F_X87){
            Bill();curOp=(uint8_t)j;
            if(statusInReg){A.Put(STRH(6,X_CPU,off+4));statusInReg=false;}
            regionCtx=(int)RegionSnapshot(t);
            regionNoCall=true;
            const uint32_t tailsBefore=nTail;
            uint32_t m=0;
            if(o.form==F_POP_R)m=EmitCheckedPopRun(j);
            else if(o.form==F_MOV_R_RM32)m=EmitCheckedLoadRun(j);
            if(m && j+m>end){A.Fail(Asm::BAD_TAILS);regionFailed=true;}
            if(!m){
                if(!EmitOp(j,deadArr?deadArr[j]:false)){regionNoCall=false;regionCtx=-1;return false;}
                m=1;
            }
            for(uint32_t q=tailsBefore;q<nTail;++q)
                if(tail[q].kind!=TK_STORE && tail[q].kind!=TK_MSTORE && tail[q].kind!=TK_LOAD){A.Fail(Asm::BAD_TAILS);regionFailed=true;}
            regionNoCall=false;regionCtx=-1;
            j+=m-1;continue;
        }
        if(!statusInReg){A.Put(LDRH(6,X_CPU,off+4));statusInReg=true;}
        Bill();curOp=(uint8_t)j;                        // per-op attribution (harness profiles)
        if(j>=subEnd)subEnd=RegionSubRun(j,end);
        const uint8_t k=InlineX87Kind(o);
        const uint32_t head=(uint32_t)t.head;
        const uint32_t other=(head+(o.rm&7))&7;const int kind=(o.rm>>3)&7;
        const bool c1=rp.c1[j-first];
        const uint32_t fail=A.NewLabel();
        const uint32_t snap=RegionSnapshot(t);
        bool usedFail=false;
        const uint32_t words=A.n;
        if(k==1 || k==18 || k==51 || k==52 || k==5 || k==56 || k==57 || k==76){
            const uint32_t next=(head-1)&7;
            if(k==1 || k==18)RegionLoad(o,next,k==18,fail,InlineX87ForwardedStore(j));
            else if(k==56 || k==57)RegionIntegerLoad(o,next,k==56?4:2,fail);
            else if(k==76)RegionInt64Load(o,next,fail);
            else if(k==5)A.Put(FMOVd(next,other));
            else if(k==52)A.Put(FMOVdx(next,XZR));
            else{A.LdLitX(X_P0,0x3FF0000000000000ull);A.Put(FMOVdx(next,X_P0));}
            binary32[next]=k==1 || k==51 || k==52 || k==57 || (k==5 && binary32[other]);
            bounds[next]=k==1?Bound{true,-149,128}:k==51 || k==52?Bound{true,0,0}:
                k==57?Bound{true,0,15}:k==56?Bound{true,0,31}:k==76?Bound{true,0,53}:k==5?bounds[other]:Bound{};
            if(c1)InlineX87Clear(0x200);
            t.head=(int)next;wrote((int)next);
        }else if(k==78){                                   // FFREE: tag only, clears C1
            t.state[other]=3;t.tags|=1u<<other;binary32[other]=false;bounds[other]={};
            if(c1)InlineX87Clear(0x200);
        }else if(k==77){                                   // FISTP m64
            RegionStoreInt64(o,head,c1,fail);
            pop();
        }else if(k==6){
            A.Put(FMOVd(16,head));A.Put(FMOVd(head,other));A.Put(FMOVd(other,16));
            const bool was=binary32[head];binary32[head]=binary32[other];binary32[other]=was;
            const Bound previous=bounds[head];bounds[head]=bounds[other];bounds[other]=previous;
            if(c1)InlineX87Clear(0x200);
            wrote((int)head);wrote((int)other);
        }else if(k==9 || k==34){
            A.Put(FMOVd(other,head));if(c1)InlineX87Clear(0x200);
            binary32[other]=binary32[head];bounds[other]=bounds[head];
            wrote((int)other);
            if(k==9)pop();
        }else if(k==10){
            A.Put(MOV(5,6));A.Put(UBFX(4,6,11,3));A.Put(ADDi(4,4,head));A.Put(BFI(5,4,11,3));
            A.Put(BFI(GReg(EAX),5,0,16));
        }else if(k==49 || k==50){
            A.Put(k==49?FNEGd(head,head):FABSd(head,head));
            if(c1)InlineX87Clear(0x200);
            wrote((int)head);
        }else if(k==53){
            A.Put(FMOVdx(17,XZR));InlineX87Compare(head,17);
        }else if(k==54 || k==55){
            A.Put(FMOVd(16,head));
            const uint32_t flagsDone=A.NewLabel();
            if(k==54){
                A.Put(FCMPzd(16));A.Bc(C_MI,fail);const uint32_t zero=A.NewLabel();A.Bc(C_EQ,zero);
                A.Put(FMOVxd(X_P0,16));A.Put(Bitfield(2,true,W_F0,X_P0,52,62));A.Put(CMPi(W_F0,123));A.Bc(C_CC,fail);A.Bind(zero);
                A.Put(FSQRTd(18,16));
                if(!c1)A.Tb(6,5,flagsDone,true);
                A.Put(FNEGd(19,16));A.Put(FMADDd(22,18,18,19));A.Put(FCMPzd(22));A.Put(CSET(4,C_NE));
                if(c1)A.Put(CSET(5,C_GT));
            }else{
                A.Put(FRINTNd(18,16));
                if(!c1)A.Tb(6,5,flagsDone,true);
                A.Put(FCMPd(18,16));A.Put(CSET(4,C_NE));
                if(c1){A.Put(FABSd(19,18));A.Put(FABSd(20,16));A.Put(FCMPd(19,20));A.Put(CSET(5,C_GT));}
            }
            if(c1){A.Put(AND(5,5,4));InlineX87Clear(0x200);A.Put(ORR(6,6,5,9));}
            A.Put(ORR(6,6,4,5));A.Bind(flagsDone);
            A.Put(FMOVd(head,18));binary32[head]=false;bounds[head]={};wrote((int)head);
        }else if(k==2 || k==14 || k==19 || k==20){
            RegionStore(o,head,k==19 || k==20,c1,fail);
            if(k==2 || k==20)pop();
        }else{
            const bool mem=k==3 || k==4 || (k>=11 && k<=13) || (k>=15 && k<=17) || (k>=21 && k<=28) || (k>=60 && k<=75);
            uint32_t src=other;
            if(mem){
                if(k>=60 && k<=75)RegionIntegerLoad(o,23,k>=68?2:4,fail);
                else RegionLoad(o,23,o.b==0xDC,fail,-1);
                src=23;
            }
            if(k==29)src=(head+1)&7;
            if(k==29 || (o.b==0xD8 && (kind==2 || kind==3)) || (mem && (kind==2 || kind==3))){
                InlineX87Compare(head,src);
                if(kind==3 || k==29)pop();
                if(k==29)pop();
            }else{
                const uint32_t dst=mem || o.b==0xD8?head:other;
                const bool right32=mem?(k>=68 || (!(k>=60) && o.b!=0xDC)):binary32[src];
                const Bound right=mem?(k>=68?Bound{true,0,15}:k>=60?Bound{true,0,31}:
                    o.b!=0xDC?Bound{true,-149,128}:Bound{}):bounds[src];
                Bound result;
                auto boundedFact=[&](int64_t quantum,int64_t magnitude){
                    if(quantum>=-0x80000000ll && quantum<=0x7fffffffll &&
                       magnitude>=-0x80000000ll && magnitude<=0x7fffffffll)
                        result={true,(int)quantum,(int)magnitude};
                };
                if(bounds[head].known && right.known){
                    if(kind==0 || kind==4 || kind==5)boundedFact(
                        bounds[head].quantum<right.quantum?bounds[head].quantum:right.quantum,
                        (int64_t)(bounds[head].magnitude>right.magnitude?bounds[head].magnitude:right.magnitude)+1);
                    else if(kind==1)boundedFact((int64_t)bounds[head].quantum+right.quantum,
                                               (int64_t)bounds[head].magnitude+right.magnitude);
                }
                const bool bounded=result.known && result.magnitude<=1022 && result.quantum>=(kind==1?-963:-1022);
                const bool exact=bounded && (int64_t)result.magnitude-result.quantum<=53;
                InlineX87Math(kind,head,src,dst,fail,c1,binary32[head]&&right32,bounded,exact);
                bounds[dst]=result;binary32[dst]=false;
                wrote((int)dst);
                if(!mem && o.b==0xDE)pop();
            }
        }
        // Did the op reference its refusal label? Branch fixups record it.
        for(uint32_t f=0;f<A.nFix;++f)if(A.fix[f].lbl==fail && A.fix[f].at>=words){usedFail=true;break;}
        if(usedFail)AddRegionTail(TK_REGION_EXIT,fail,0,j,snap,rp.empty);
    }
    InlineX87Plan fin;
    {
        Bill();cat=EC_X87OUT;
        const X87Snap s=regionSnaps[RegionSnapshot(t)];
        RegionPublish(s,rp.empty,true);
        const uint32_t h=s.head;
        auto rot=[&](uint32_t m){return ((m>>h)|(m<<(8-h)))&255u;};
        uint32_t resident=s.active;
        if(g_x87Resident){
            resident=rot(s.active);
            if(h)X87Rotate(resident,h);
            if(resident)A.Put(MOVK(29,resident,1));
        }
        Bill();cat=EC_X87;
        if(g_x87Resident){fin.active=resident;fin.head=0;fin.tagsWritten=rot(t.tags);fin.valuesWritten=rot(s.written);}
        else{fin.active=s.active;fin.head=s.head;fin.tagsWritten=t.tags;fin.valuesWritten=s.written;}
        fin.empty=rp.empty;fin.normal=rp.normal;fin.count=n;
    }
    AddRegionTail(TK_REGION_ALT,altEntry,done,first,n,0);
    A.Bind(done);guardLive=false;
    InlineX87Remember(fin);
    ++g_regionCompiled;g_regionOps+=n;g_regionX87+=rp.x87;
    return !A.bad;
}
