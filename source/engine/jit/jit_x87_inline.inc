// Included inside BlockEmit. Direct IEEE-double arithmetic for verified x87
// islands on normal cached values, with at most one terminal store.
// Every proof precedes the single commit. A failed proof reaches the original
// X87RunN with untouched guest registers, FPU and RAM. d0..d7 and d16..d23 are
// caller-volatile; d8..d15 are never changed. No helper runs during arithmetic.
struct InlineX87Plan {
    uint32_t count=0,normal=0,empty=0,valuesWritten=0,tagsWritten=0,active=0,head=0;
    bool c1[64]{};
};
// Integer sources convert exactly to binary64 before the same proven arithmetic
// cores. These are local emitter hints; the original opcode/descriptor remains
// authoritative for fallback, including unusual control words and exceptions.
uint8_t InlineX87Kind(const JitOp& o) const {
    // Normal/zero operands share FCOMPP's compare and double-pop semantics.
    // Unordered NaN cases fail the same guards and keep the original helper.
    if(o.b==0xDA && o.rm==0xE9 && (o.flags&HF_ISREG))return 29;
    if(!(o.flags&HF_ISREG)) {
        const unsigned kind=(o.rm>>3)&7;
        if(o.b==0xDB && kind==0)return 56; // FILD signed m32
        if(o.b==0xDF && kind==0)return 57; // FILD signed m16
        if(o.b==0xDA)return 60+kind;        // FI arithmetic/compare signed m32
        if(o.b==0xDE)return 68+kind;        // FI arithmetic/compare signed m16
        if(o.b==0xDF && kind==5)return 76;  // v0.90 regions: FILD m64
        if(o.b==0xDF && kind==7)return 77;  // v0.90 regions: FISTP m64
    }else if(o.b==0xDD && (o.rm&0xF8)==0xC0)return 78; // v0.90 regions: FFREE st(i)
    return X87PreparedKind(o.b,o.rm);
}
bool inlinePrevious=false;
uint32_t inlinePreviousActive=0,inlinePreviousHead=0,inlinePreviousEmpty=0;
bool InlineX87BridgeEligible(const InlineX87Plan& plan) const {
    if(!inlinePrevious)return false;
    const uint32_t known=((inlinePreviousActive>>inlinePreviousHead)|(inlinePreviousActive<<(8-inlinePreviousHead)))&255;
    return !plan.normal || (plan.normal&known);
}
void InlineX87Remember(const InlineX87Plan& plan){
    inlinePrevious=true;inlinePreviousActive=plan.active;inlinePreviousHead=plan.head;
    inlinePreviousEmpty=plan.tagsWritten&~plan.active;
}
InlineX87Plan MakeInlineX87Plan(uint32_t first) const {
    InlineX87Plan plan;
#if defined(TJ_SWITCH_TRANSLATED)
    if(!g_r10Optimize || !g_fastMemOn || !GuestHostBase() || GuestSize()<8)return plan;
    int state[8]{};int head=0;bool ax=false;
    auto read=[&](int slot){if(state[slot]==3)return false;if(!state[slot]){plan.normal|=1u<<slot;state[slot]=1;}return true;};
    auto write=[&](int slot){state[slot]=1;plan.valuesWritten|=1u<<slot;plan.tagsWritten|=1u<<slot;};
    auto pop=[&](){state[head]=3;plan.tagsWritten|=1u<<head;head=(head+1)&7;};
    for(uint32_t j=first;j<nOps && ops[j].form==F_X87;++j){
        const auto& o=ops[j];const uint8_t k=InlineX87Kind(o);
        const int other=(head+(o.rm&7))&7,kind=(o.rm>>3)&7;
        if(ax && !(o.flags&HF_ISREG) && (o.base==EAX || o.idx==EAX))break;
        if(k==1 || k==18 || k==51 || k==52 || k==5 || k==56 || k==57){
            if(k==5 && !read(other))return InlineX87Plan{};
            const int next=(head-1)&7;if(state[next]==1)return InlineX87Plan{};
            if(!state[next])plan.empty|=1u<<next;
            head=next;write(head);
        }else if(k==6){if(!read(head) || !read(other))return InlineX87Plan{};write(head);write(other);}
        else if(k==9 || k==34){if(!read(head))return InlineX87Plan{};write(other);if(k==9)pop();}
        else if(k==10){ax=true;}
        else if(k==49 || k==50 || k==53 || k==54 || k==55){if(!read(head))return InlineX87Plan{};if(k!=53)write(head);}
        else if(k==2 || k==14 || k==19 || k==20){if(!read(head))return InlineX87Plan{};if(k==2 || k==20)pop();}
        else {
            const bool mem=k==3 || k==4 || (k>=11 && k<=13) || (k>=15 && k<=17) || (k>=21 && k<=28) || (k>=60 && k<=75);
            const bool reg=(k>=35 && k<=48) || k==7 || k==8 || (k>=29 && k<=33);
            if(!mem && !reg)break;
            const int src=k==29?(head+1)&7:other;
            if(!read(head) || (reg&&!read(src)))return InlineX87Plan{};
            if(k==29){pop();pop();}
            else if(kind==2 || kind==3){if(kind==3)pop();}
            else {write(mem || o.b==0xD8?head:other);if(reg && o.b==0xDE)pop();}
        }
        plan.count=j-first+1;
        // One terminal store keeps failure transactional, including overlapping
        // source/destination buffers. The next island observes the committed store.
        if(k==2 || k==14 || k==19 || k==20){
            if(j+1<nOps && ops[j+1].form==F_X87 && ops[j+1].b==0xDF && ops[j+1].rm==0xE0)++plan.count;
            break;
        }
    }
    plan.head=head;
    for(unsigned i=0;i<8;++i)if(state[i]==1)plan.active|=1u<<i;
    // Even an isolated operation can avoid a complete helper/ABI round trip.
    // Keep the identical transactional proof and fallback for short runs.
    if(!plan.count)return InlineX87Plan{};
    bool needed=true;
    for(uint32_t j=plan.count;j-->0;){
        const auto& o=ops[first+j];const uint8_t k=InlineX87Kind(o);
        if(k==10)needed=true;
        else {plan.c1[j]=needed;needed=false;}
    }
#endif
    return plan;
}
uint32_t InlineX87Count(uint32_t first) const {return MakeInlineX87Plan(first).count;}

// Required initial registers must be coherently cached normal doubles. This
// guard avoids a representation conversion helper and handles arbitrary TOP/head.
// Unknown values, raw ext80 state and exceptional tags select the existing path.
void InlineX87Inputs(const InlineX87Plan& plan,uint32_t slow,bool bridge=false){
    constexpr uint32_t off=offsetof(CpuState,fpu);
    // A live bridge proves the preceding committed shadow and FP registers
    // survived with no intervening helper. Reuse its known-empty tags; unknown
    // tags and every cold-entry check keep their original runtime proof.
    uint32_t empty=plan.empty;
    uint32_t normal=plan.normal, reused=0;
    if(bridge){
        const uint32_t known=((inlinePreviousEmpty>>inlinePreviousHead)|(inlinePreviousEmpty<<(8-inlinePreviousHead)))&255;
        empty&=~known;
        const uint32_t values=((inlinePreviousActive>>inlinePreviousHead)|(inlinePreviousActive<<(8-inlinePreviousHead)))&255;
        reused=normal&values;normal&=~values;
    }
    // Context validity remains bit0. A committed predecessor also publishes
    // only its proven-empty logical tag slots in bits8..15. No native value
    // layout is carried: for a singleton push with no incoming value reads,
    // that one fact can skip the physical tag rotation/check below. Unknown
    // slots and all owner/context/head checks retain the original path.
    uint32_t emptyProved=~0u;
    // A later no-input island already has the same-block bridge. Its cold
    // input path is reached only with x29==0 and cannot consume a tag fact.
    if(!bridge && !inlinePrevious && !normal && empty && !(empty&(empty-1))){
        emptyProved=A.NewLabel();
        unsigned slot=0;while(!(empty&(1u<<slot)))++slot;
        A.Tb(29,8+slot,emptyProved,true);
    }
    if(!bridge || empty || normal){
        A.Put(LDRH(0,X_CPU,off+8));A.Put(ORR(0,0,0,16));
        A.Put(UBFX(W_F1,6,11,3));A.Put(LSLi(W_F1,W_F1,1));A.Put(RORVw(0,0,W_F1));
    }
    for(unsigned slot=0;slot<8;++slot)if(empty&(1u<<slot)){
        A.Put(UBFX(W_F0,0,slot*2,2));A.Put(CMPi(W_F0,3));A.Bc(C_NE,slow);
    }
    if(emptyProved!=~0u)A.Bind(emptyProved);
    auto* shadow=X87FastJitShadow();
    if(bridge){
        A.LdLitX(X_P0,(uint64_t)(uintptr_t)shadow);
        A.Put(LDRw(2,X_P0,offsetof(X87JitShadow,head)));
        // Resolve this parallel register permutation once at compile time.
        // Identity copies disappear; acyclic copies use one move. Cycles use
        // one caller-volatile scratch register to retain the original value.
        uint32_t pending=reused;
        while(pending){
            bool progress=false;
            for(unsigned slot=0;slot<8;++slot)if(pending&(1u<<slot)){
                const unsigned source=(inlinePreviousHead+slot)&7;
                bool needed=false;
                for(unsigned other=0;other<8;++other)
                    if(other!=slot && (pending&(1u<<other)) && ((inlinePreviousHead+other)&7)==slot)needed=true;
                if(source==slot || !needed){
                    if(source!=slot)A.Put(FMOVd(slot,source));
                    pending&=~(1u<<slot);progress=true;
                }
            }
            if(progress)continue;
            unsigned first=0;while(!(pending&(1u<<first)))++first;
            A.Put(FMOVd(16,first));unsigned slot=first;
            for(;;){
                const unsigned source=(inlinePreviousHead+slot)&7;
                A.Put(FMOVd(slot,source==first?16:source));pending&=~(1u<<slot);
                if(source==first)break;
                slot=source;
            }
        }
        // Known inputs were permuted before loading unknown destinations, so
        // loading a new slot cannot destroy a still-needed native source.
        if(!normal)return;
    }
    A.LdLitX(X_P0,(uint64_t)(uintptr_t)shadow);
    // x29 carries context validity and conservative empty-tag facts across
    // native blocks, never a known d-register layout. A live value proves the
    // unchanged owner/environment since the last helper. Except for the one
    // proven-empty push case above, requested tags are checked; cached values
    // and their classes retain every check below. Dispatcher entry and EVERY
    // helper clear the complete x29 and retain all original cold-entry checks.
    const uint32_t knownContext=A.NewLabel();A.Cbnz(29,knownContext);
    A.Put(LDRB(W_F0,X_P0,offsetof(X87JitShadow,live)));A.Cbz(W_F0,slow);
    A.Put(LDRx(X_P1,X_P0,offsetof(X87JitShadow,owner)));A.Put(ADDXi(4,X_CPU,off));
    A.Put(AddSubReg(true,true,true,XZR,X_P1,4));A.Bc(C_NE,slow);
    A.Put(LDRw(W_F0,X_P0,offsetof(X87JitShadow,top)));A.Put(UBFX(W_F1,6,11,3));
    A.Put(CMPr(W_F0,W_F1));A.Bc(C_NE,slow);
    A.Bind(knownContext);
    // No helper can run before commit; w2 keeps the initial shadow head live.
    A.Put(LDRw(2,X_P0,offsetof(X87JitShadow,head)));
    for(unsigned slot=0;slot<8;++slot)if(normal&(1u<<slot)){
        A.Put(UBFX(5,0,slot*2,2));A.Put(CMPi(5,2));A.Bc(C_CS,slow);
        A.Put(ADDi(W_F1,2,slot));A.Put(UBFX(W_F1,W_F1,0,3));A.Put(LSLi(W_F1,W_F1,5));
        A.LdLitX(X_P0,(uint64_t)(uintptr_t)shadow);A.Put(ADDXr(X_P0,X_P0,W_F1));
        static_assert(sizeof(X87JitShadow::Ent)==32,"JIT shadow entry stride");
        A.Put(LDRB(W_F0,X_P0,offsetof(X87JitShadow::Ent,dValid)));A.Cbz(W_F0,slow);
        A.Put(LDRd(slot,X_P0,offsetof(X87JitShadow::Ent,d)));
        A.Put(FCMPzd(slot));A.Put(CSET(4,C_EQ));A.Put(CMPr(4,5));A.Bc(C_NE,slow);
    }
}
// Within one transactional island, guest integer registers and guest RAM
// cannot change before the single terminal store. Two or more reads with the
// same address expression can therefore prove one small canonical interval and
// retain its host start in x1. Every value/class/result proof still executes;
// any interval refusal takes the untouched original batch and its fault order.
struct InlineX87ReadRange {
    bool live=false;
    JitOp base{};
    int32_t min=0;
    uint32_t span=0;
} inlineX87ReadRanges[2];
uint32_t InlineX87ReadSize(const JitOp& o) const {
    if(o.flags&HF_ISREG)return 0;
    const uint8_t k=InlineX87Kind(o);
    if(k==76)return 8;
    if(k==1 || k==18 || k==56 || k==57 || k==3 || k==4 ||
       (k>=11 && k<=13) || (k>=15 && k<=17) ||
       (k>=21 && k<=28) || (k>=60 && k<=75))
        return k==18 || o.b==0xDC?8:k==57 || k>=68?2:4;
    return 0;
}
bool InlineX87SameReadBase(const JitOp& a,const JitOp& b) const {
    return a.base==b.base && a.idx==b.idx && a.scale==b.scale &&
        !((a.flags^b.flags)&HF_SEGFS);
}
void InlineX87ChooseReadRange(uint32_t first,uint32_t n,bool firstForwarded=false) {
    for(auto& range:inlineX87ReadRanges)range.live=false;
    for(unsigned slot=0;slot<2;++slot){
    auto& range=inlineX87ReadRanges[slot];uint32_t best=1;
    for(uint32_t i=firstForwarded?1:0;i<n;++i){
        const auto& a=ops[first+i];
        if(!InlineX87ReadSize(a) || (a.base<0 && a.idx<0 && !(a.flags&HF_SEGFS)))continue;
        if(slot && InlineX87SameReadBase(a,inlineX87ReadRanges[0].base))continue;
        int64_t low=a.disp,high=low+InlineX87ReadSize(a);uint32_t count=0;
        for(uint32_t j=firstForwarded?1:0;j<n;++j){
            const auto& b=ops[first+j];const uint32_t size=InlineX87ReadSize(b);
            if(!size || !InlineX87SameReadBase(a,b))continue;
            if(b.disp<low)low=b.disp;
            const int64_t end=(int64_t)b.disp+size;if(end>high)high=end;
            ++count;
        }
        if(count>best && high-low<=4096 && high-low<=GuestSize()){
            best=count;range.live=true;range.base=a;
            range.min=(int32_t)low;range.span=(uint32_t)(high-low);
        }
    }
    if(!range.live)break;
    }
}
void InlineX87ProveReadRange(uint32_t slow){
    // x1 and x3 are private integer temporaries until the terminal store and
    // publication respectively. Neither numeric stencils nor EmitEA clobber
    // x3. No helper runs between these proofs and the final read; refusal
    // executes the original batch with untouched guest/FPU/RAM state.
    for(unsigned slot=0;slot<2;++slot){
    const auto& range=inlineX87ReadRanges[slot];if(!range.live)break;
    JitOp start=range.base;start.disp=range.min;
    const uint32_t ea=EmitEA(start);
    if(g_maskedMem){
        const uint32_t host=slot?3:1;
        A.Put(ANDmask28(X_P0,ea));A.Put(ADDXr(host,X_MEM,X_P0));
        continue;
    }
    A.AddImm32(X_P0,ea,-(int32_t)GuestBase(),X_P1);
    A.MovImm32(X_P1,GuestSize()-range.span);
    A.Put(CMPr(X_P0,X_P1));A.Bc(C_HI,slow);
    const uint32_t host=slot?3:1;
    A.Put(FMOVxd(host,8));A.Put(ADDXr(host,host,ea));
    }
}
// Resolve an access without invoking a helper. Unsupported aliases and invalid
// intervals simply select the original execution path, before any side effect.
void InlineX87Address(const JitOp& o,uint32_t size,uint32_t slow,bool store){
    if(!store)for(unsigned slot=0;slot<2;++slot){
        const auto& range=inlineX87ReadRanges[slot];
        if(!range.live || !InlineX87SameReadBase(o,range.base))continue;
        const uint32_t delta=(uint32_t)((int64_t)o.disp-range.min);
        if(size<=range.span && delta<=range.span-size){A.Put(ADDXi(X_P1,slot?3:1,delta));return;}
    }
    uint32_t ea=EmitEA(o);
    if(constantEA){
        const uint32_t va=GuestCanonicalAddress(constantVA),off=va-GuestBase();
        if(off>GuestSize()-size){A.Br(slow);return;}
        A.MovImm32(W_EA,va);ea=W_EA;
        A.LdLitX(X_P1,(uint64_t)(uintptr_t)GuestHostBase()+off);
    }else if(g_maskedMem){
        A.Put(MOV(W_EA,ea));ea=W_EA;
        A.Put(ANDmask28(X_P0,ea));A.Put(ADDXr(X_P1,X_MEM,X_P0));
        if(store){
            // Out-of-code-range destinations need no SMC proof; in-range ones take
            // the original, untouched batch path (rare: D3D/DSOUND section globals).
            A.Put(MOVX(1,X_P1));
            A.Put(SUBi(W_F0,X_P0,g_storeChkLo>>12,true));A.Put(CMPi(W_F0,(g_codeHi-g_storeChkLo)>>12,true));
            A.Bc(C_CC,slow);
        }
        return;
    }else{
        A.Put(MOV(W_EA,ea));ea=W_EA;
        A.AddImm32(X_P0,ea,-(int32_t)GuestBase(),X_P1);
        A.MovImm32(X_P1,GuestSize()-size);A.Put(CMPr(X_P0,X_P1));A.Bc(C_HI,slow);
        A.Put(FMOVxd(X_P1,8));A.Put(ADDXr(X_P1,X_P1,ea));
    }
    if(store){
        // Keep the host pointer while checking both watched-line endpoints.
        // x1 is private scratch throughout this transactional island. Preserve
        // the terminal destination there until every numeric guard has passed.
        A.Put(MOVX(1,X_P1));EnsureGuard();
        A.Put(LSRi(W_F0,ea,kGuardShift));A.Put(LDRBreg(W_F0,X_GUARD,W_F0));
        A.Put(ADDi(W_F1,ea,size-1));A.Put(LSRi(W_F1,W_F1,kGuardShift));
        A.Put(LDRBreg(W_F1,X_GUARD,W_F1));A.Put(ORR(W_F0,W_F0,W_F1));A.Cbnz(W_F0,slow);
    }
}
// A proved range already provides the full host base. Fold a representable
// byte displacement into the load itself; unaligned deltas retain the original
// ADD+load path. This changes neither proof scope nor guest access ordering.
bool InlineX87LoadOffset(const JitOp& o,uint32_t size,uint32_t& host,uint32_t& offset)const{
    for(unsigned slot=0;slot<2;++slot){
        const auto& range=inlineX87ReadRanges[slot];
        if(!range.live || !InlineX87SameReadBase(o,range.base))continue;
        const uint32_t delta=(uint32_t)((int64_t)o.disp-range.min);
        if(size<=range.span && delta<=range.span-size && !(delta&(size-1)) && delta/size<=4095){
            host=slot?3:1;offset=delta;return true;
        }
    }
    return false;
}
// Immediately preceding MOV32 has already completed its original store and
// fault/SMC checks. No intervening guest instruction can change RAM, its address
// or the pinned source GPR. Forward only this exact adjacent store, never a
// retained memory value or a speculative read across another guest operation.
int InlineX87ForwardedStore(uint32_t first)const{
    if(!first)return -1;
    const auto& load=ops[first];const auto& store=ops[first-1];
    if(InlineX87Kind(load)!=1 || (load.flags&HF_ISREG) || store.form!=F_MOV_RM32_R ||
       (store.flags&(HF_ISREG|HF_OP16|HF_BYTE)) || ((load.flags^store.flags)&HF_SEGFS) ||
       load.base!=store.base || load.idx!=store.idx || load.scale!=store.scale || load.disp!=store.disp)return -1;
    return store.a;
}
void InlineX87Load(const JitOp& o,uint32_t fp,bool wide,uint32_t slow,int forwarded=-1){
    if(forwarded>=0)A.Put(FMOVsw(fp,GReg((uint32_t)forwarded)));
    else{
        uint32_t host=X_P1,offset=0;
        if(!InlineX87LoadOffset(o,wide?8:4,host,offset))InlineX87Address(o,wide?8:4,slow,false);
        A.Put(wide?LDRd(fp,host,offset):LDRs(fp,host,offset));
    }
    if(wide){
        A.Put(FMOVxd(X_P0,fp));A.Put(Bitfield(2,true,W_F0,X_P0,52,62));
        A.Put(CMPi(W_F0,2047));A.Bc(C_EQ,slow);
        const uint32_t normal=A.NewLabel();A.Cbnz(W_F0,normal);
        A.Put(AddSubReg(false,false,true,X_P0,XZR,X_P0,0,1));A.Cbnz(X_P0,slow,true);A.Bind(normal);
    }else{
        A.Put(FMOVws(W_MEM,fp));A.Put(UBFX(W_F0,W_MEM,23,8));
        A.Put(CMPi(W_F0,255));A.Bc(C_EQ,slow);
        const uint32_t normal=A.NewLabel();A.Cbnz(W_F0,normal);
        A.Put(LSLi(W_F0,W_MEM,1));A.Cbnz(W_F0,slow);A.Bind(normal);
        A.Put(FCVTds(fp,fp));
    }
}
void InlineX87IntegerLoad(const JitOp& o,uint32_t fp,uint32_t size,uint32_t slow){
    uint32_t host=X_P1,offset=0;
    if(!InlineX87LoadOffset(o,size,host,offset))InlineX87Address(o,size,slow,false);
    A.Put(size==2?LDRSHw(W_MEM,host,offset):LDRw(W_MEM,host,offset));
    A.Put(0x1E620000u|(W_MEM<<5)|fp); // SCVTF Dd,Wn; all signed 32-bit ints exact.
}
void InlineX87Clear(uint32_t mask){
    if(mask==0x200){A.Put(BFI(6,WZR,9,1));return;}
    A.MovImm32(8,~mask);A.Put(AND(6,6,8));
}
void InlineX87Compare(uint32_t a,uint32_t b){
    A.Put(FCMPd(a,b));A.Put(CSET(4,C_MI));A.Put(CSET(5,C_EQ));
    InlineX87Clear(0x4700);A.Put(ORR(6,6,4,8));A.Put(ORR(6,6,5,14));
}
void InlineX87Normal(uint32_t result,uint32_t slow){
    A.Put(FMOVxd(X_P0,result));A.Put(Bitfield(2,true,W_F0,X_P0,52,62));
    A.Put(CMPi(W_F0,2046));A.Bc(C_CS,slow);
    const uint32_t normal=A.NewLabel();A.Cbnz(W_F0,normal);
    A.Put(AddSubReg(false,false,true,X_P0,XZR,X_P0,0,1));A.Cbnz(X_P0,slow,true);A.Bind(normal);
}
void InlineX87Residual(uint32_t error,uint32_t result,bool c1,bool division=false,uint32_t divisor=0){
    A.Put(FCMPzd(error));A.Put(CSET(4,C_NE));
    if(c1){
        A.Put(FMOVxd(X_P0,error));A.Put(FMOVxd(X_P1,result));A.Put(LogicReg(2,false,true,X_P0,X_P0,X_P1));
        if(division){A.Put(FMOVxd(X_P1,divisor));A.Put(LogicReg(2,false,true,X_P0,X_P0,X_P1));}
        A.Put(Bitfield(2,true,5,X_P0,63,63));
        if(division){A.Put(MOVZ(8,1));A.Put(EOR(5,5,8));}
        A.Put(AND(5,5,4));InlineX87Clear(0x200);A.Put(ORR(6,6,5,9));
    }
    A.Put(ORR(6,6,4,5));
}
void InlineX87Math(int kind,uint32_t a,uint32_t b,uint32_t dst,uint32_t slow,bool c1,bool binary32Product=false,bool boundedResult=false,bool exactResult=false){
    // Two finite binary32 values have at most 48 product-significand bits and
    // a product exponent comfortably inside binary64's normal range. Under
    // this island's proven 0x027f environment multiplication is exact: no PE,
    // range failure or residual calculation. All operand/tag/address guards
    // still execute. Facts apply only to values established in THIS island.
    if(kind==1 && (binary32Product || exactResult)){
        A.Put(FMULd(dst,a,b));if(c1)InlineX87Clear(0x200);return;
    }
    // Known dyadic operands retain their proven grid after binary64 rounding.
    // A result bounded by2^m on a2^q grid with m-q<=53 is exactly representable,
    // including the inclusive power-of-two endpoint. Its existing normal-range
    // proof still applies; no dynamic guard, residual or new fallback is needed.
    if(exactResult && (kind==0 || kind==4 || kind==5)){
        A.Put(kind==0?FADDd(dst,a,b):kind==4?FSUBd(dst,a,b):FSUBd(dst,b,a));
        if(c1)InlineX87Clear(0x200);return;
    }
    // Copies make operand/destination overlap explicit. C1 is computed where
    // observed by FNSTSW or at commit; overwritten intermediate C1 is dead.
    // PE is sticky. Once it is already set, residual calculations cannot change
    // any observable guest state and are skipped. All numerical/fallback gates
    // remain, including the range gates used by the original arithmetic cores.
    const uint32_t flagsDone=A.NewLabel();
    // Keep the unchanged source registers live until the final destination
    // move. The arithmetic result and residuals occupy d18..d22, so ordinary
    // add/multiply/divide need no operand copies. Subtraction uses only d17
    // for the negated input; reverse operations permute register numbers here.
    uint32_t left=a,right=b;
    if(kind==4){A.Put(FNEGd(17,b));right=17;}
    if(kind==5){A.Put(FNEGd(17,a));left=b;right=17;}
    if(kind==7){left=b;right=a;}
    if(kind==0 || kind==4 || kind==5){
        A.Put(FADDd(18,left,right));if(!boundedResult)InlineX87Normal(18,slow);
        if(!c1)A.Tb(6,5,flagsDone,true);
        A.Put(FSUBd(19,18,left));A.Put(FSUBd(20,18,19));
        A.Put(FSUBd(20,left,20));A.Put(FSUBd(21,right,19));A.Put(FADDd(22,20,21));
        InlineX87Residual(22,18,c1);
    }else if(kind==1){
        A.Put(FMULd(18,left,right));
        if(!boundedResult){
            const uint32_t zero=A.NewLabel();A.Put(FCMPzd(left));A.Bc(C_EQ,zero);A.Put(FCMPzd(right));A.Bc(C_EQ,zero);
            A.Put(FMOVxd(X_P0,18));A.Put(Bitfield(2,true,W_F0,X_P0,52,62));
            A.Put(CMPi(W_F0,60));A.Bc(C_CC,slow);A.Put(CMPi(W_F0,2046));A.Bc(C_CS,slow);A.Bind(zero);
        }
        if(!c1)A.Tb(6,5,flagsDone,true);
        A.Put(FNEGd(19,18));A.Put(FMADDd(22,left,right,19));InlineX87Residual(22,18,c1);
    }else{
        A.Put(FCMPzd(right));A.Bc(C_EQ,slow);
        const uint32_t zero=A.NewLabel();A.Put(FCMPzd(left));A.Bc(C_EQ,zero);
        A.Put(FMOVxd(X_P0,left));A.Put(Bitfield(2,true,W_F0,X_P0,52,62));A.Put(CMPi(W_F0,63));A.Bc(C_CC,slow);
        A.Bind(zero);A.Put(FDIVd(18,left,right));
        const uint32_t accept=A.NewLabel();A.Put(FCMPzd(left));A.Bc(C_EQ,accept);
        A.Put(FMOVxd(X_P0,18));A.Put(Bitfield(2,true,W_F0,X_P0,52,62));
        A.Put(CMPi(W_F0,60));A.Bc(C_CC,slow);A.Put(CMPi(W_F0,2046));A.Bc(C_CS,slow);A.Bind(accept);
        if(!c1)A.Tb(6,5,flagsDone,true);
        A.Put(FNEGd(19,left));A.Put(FMADDd(22,18,right,19));InlineX87Residual(22,18,c1,true,right);
    }
    A.Bind(flagsDone);A.Put(FMOVd(dst,18));
}
void InlineX87Publish(const InlineX87Plan& plan,uint32_t n){
    constexpr uint32_t off=offsetof(CpuState,fpu);
    auto* shadow=X87FastJitShadow();
    A.LdLitX(X_P0,(uint64_t)(uintptr_t)shadow);
    A.Put(MOVZ(4,1)); // dValid=1, rawValid=0 in adjacent byte fields.
    static_assert(offsetof(X87JitShadow::Ent,rawValid)==offsetof(X87JitShadow::Ent,dValid)+1,"cache flag pair");
    for(unsigned slot=0;slot<8;++slot)if(plan.valuesWritten&(1u<<slot)){
        A.Put(ADDi(W_F1,2,slot));A.Put(UBFX(W_F1,W_F1,0,3));A.Put(LSLi(W_F1,W_F1,5));
        A.Put(ADDXr(X_P1,X_P0,W_F1));A.Put(STRd(slot,X_P1,offsetof(X87JitShadow::Ent,d)));
        A.Put(STRH(4,X_P1,offsetof(X87JitShadow::Ent,dValid)));
    }
    if(plan.head){A.Put(ADDi(2,2,plan.head));A.Put(UBFX(2,2,0,3));A.Put(STRw(2,X_P0,offsetof(X87JitShadow,head)));}
    // A slot proved empty at entry and empty again at exit already has its
    // final physical tag. This is the common FLD/math/FSTP island: retain the
    // stale value bytes as usual, but no tag rotation/write is needed for it.
    const uint32_t changedTags=plan.tagsWritten&~(plan.empty&~plan.active);
    if(plan.head || changedTags)A.Put(UBFX(3,6,11,3));
    if(plan.head)A.Put(STRw(3,X_P0,offsetof(X87JitShadow,top)));
    if(changedTags){
        // Rotate the physical tag word into initial logical order, modify only
        // written tags, then rotate it back. Unobserved/stale slots stay intact.
        A.AddImm32(3,3,-(int32_t)plan.head,4);A.Put(UBFX(3,3,0,3));A.Put(LSLi(3,3,1));
        A.Put(LDRH(5,X_CPU,off+8));A.Put(ORR(5,5,5,16));A.Put(RORVw(5,5,3));
        uint32_t clear=0,empty=0;
        for(unsigned slot=0;slot<8;++slot)if(changedTags&(1u<<slot)){
            clear|=3u<<(slot*2);if(!(plan.active&(1u<<slot)))empty|=3u<<(slot*2);
        }
        A.MovImm32(4,(~clear)&65535);A.Put(AND(5,5,4));
        if(empty){A.MovImm32(4,empty);A.Put(ORR(5,5,4));}
        for(unsigned slot=0;slot<8;++slot)if((changedTags&plan.active)&(1u<<slot)){
            A.Put(FCMPzd(slot));A.Put(CSET(4,C_EQ));A.Put(ORR(5,5,4,slot*2));
        }
        A.Put(ORR(5,5,5,16));A.Put(SUB(3,WZR,3));A.Put(RORVw(5,5,3));A.Put(STRH(5,X_CPU,off+8));
    }
    A.Put(STRH(6,X_CPU,off+4));
    // Rotate these compile-time facts from the island's initial logical
    // slots into its committed logical stack. The payload fits one MOVZ,
    // replacing the original context-only MOVZ with no extra publication op.
    // Helpers/dispatcher clear the complete x29, including this tag proof.
    const uint32_t empty=plan.tagsWritten&~plan.active;
    const uint32_t logicalEmpty=((empty>>plan.head)|(empty<<(8-plan.head)))&255;
    A.Put(MOVZ(29,1u|(logicalEmpty<<8)));
    if(tj::timing::mathCounters){
    A.LdLitX(X_P0,(uint64_t)(uintptr_t)&g_inlineX87Calls);A.Put(LDRx(X_P1,X_P0,0));A.Put(ADDXi(X_P1,X_P1,1));A.Put(STRx(X_P1,X_P0,0));
    }
    if(tj::timing::mathCounters){
    A.LdLitX(X_P0,(uint64_t)(uintptr_t)&g_inlineX87Insns);A.Put(LDRx(X_P1,X_P0,0));A.Put(ADDXi(X_P1,X_P1,n));A.Put(STRx(X_P1,X_P0,0));
    }
}
bool EmitInlineX87(uint32_t first,uint32_t n){
    Cat category(*this,EC_X87);
    const auto plan=MakeInlineX87Plan(first);
    if(plan.count!=n)return false;
    const int forwarded=InlineX87ForwardedStore(first);
    InlineX87ChooseReadRange(first,n,forwarded>=0);
    constexpr uint32_t off=offsetof(CpuState,fpu);
    if(n==1 && ops[first].b==0xDF && ops[first].rm==0xE0){
        // FNSTSW AX is a no-wait status read. With the existing fast unit and
        // normalized game CW, its complete guest effect is this 16-bit merge;
        // no stack value, tag, or floating-point register is consumed. The
        // original helper retains disabled-fast/nondefault-environment cases.
        const uint32_t slowStatus=A.NewLabel(),doneStatus=A.NewLabel();
        A.LdLitX(X_P0,(uint64_t)(uintptr_t)X87InlineGate());A.Put(LDRw(W_F0,X_P0,0));A.Cbz(W_F0,slowStatus);
        A.Put(LDRH(W_F0,X_CPU,off));A.Put(CMPi(W_F0,0x027F));A.Bc(C_NE,slowStatus);
        A.Put(LDRH(W_MEM,X_CPU,off+4));A.Put(BFI(GReg(EAX),W_MEM,0,16));
        if(tj::timing::mathCounters){
            A.LdLitX(X_P0,(uint64_t)(uintptr_t)&g_inlineX87Calls);A.Put(LDRx(X_P1,X_P0,0));A.Put(ADDXi(X_P1,X_P1,1));A.Put(STRx(X_P1,X_P0,0));
            A.LdLitX(X_P0,(uint64_t)(uintptr_t)&g_inlineX87Insns);A.Put(LDRx(X_P1,X_P0,0));A.Put(ADDXi(X_P1,X_P1,1));A.Put(STRx(X_P1,X_P0,0));
        }
        // Keep the uncommon original helper batch outside the hot body.
        AddTail(TK_X87_BATCH,false,slowStatus,doneStatus,first,1,0,0);
        A.Bind(doneStatus);guardLive=false;
        return !A.bad;
    }
    const uint32_t slow=A.NewLabel(),done=A.NewLabel();
    const uint32_t ready=A.NewLabel();
    if(InlineX87BridgeEligible(plan)){
        const uint32_t cold=A.NewLabel();A.Cbz(29,cold);
        A.Put(LDRH(6,X_CPU,off+4));InlineX87Inputs(plan,slow,true);
        if(tj::timing::mathCounters){
        A.LdLitX(X_P0,(uint64_t)(uintptr_t)&g_inlineX87Bridges);A.Put(LDRx(X_P1,X_P0,0));A.Put(ADDXi(X_P1,X_P1,1));A.Put(STRx(X_P1,X_P0,0));
        }
        A.Br(ready);A.Bind(cold);
    }
    const uint32_t liveEnvironment=A.NewLabel();A.Cbnz(29,liveEnvironment);
    A.LdLitX(X_P0,(uint64_t)(uintptr_t)X87InlineGate());A.Put(LDRw(W_F0,X_P0,0));A.Cbz(W_F0,slow);
    A.LdLitX(X_P0,(uint64_t)(uintptr_t)GuestMemoryFaultFlag());A.Put(LDRB(W_F0,X_P0,0));A.Cbnz(W_F0,slow);
    A.Put(LDRH(W_F0,X_CPU,off));A.Put(CMPi(W_F0,0x027F));A.Bc(C_NE,slow);
    A.Bind(liveEnvironment);
    A.Put(LDRH(6,X_CPU,off+4));InlineX87Inputs(plan,slow);
    A.Bind(ready);InlineX87ProveReadRange(slow);
    bool readsAx=false;for(uint32_t j=0;j<n;++j)if(InlineX87Kind(ops[first+j])==10)readsAx=true;
    if(readsAx)A.Put(MOV(7,GReg(EAX)));
    int head=0;uint32_t dirty=0,storeSize=0;bool ax=false;
    bool binary32[8]{}; // Unknown incoming shadow/native values are never assumed.
    // Compiler-only facts: finite v is an integer multiple of 2^quantum and
    // |v| <= 2^magnitude. Both grids and the inclusive power-of-two bound are
    // preserved by rounding to binary64. Inputs still pass the original class
    // gates. Unknown incoming/m64 values never acquire facts by assumption.
    struct Bound{bool known=false;int quantum=0,magnitude=0;} bounds[8];
    auto pop=[&](){binary32[head]=false;bounds[head]={};head=(head+1)&7;};
    for(uint32_t j=0;j<n;++j){
        const auto& o=ops[first+j];const uint8_t k=InlineX87Kind(o);
        const uint32_t other=(head+(o.rm&7))&7;const int kind=(o.rm>>3)&7;
        if(k==1 || k==18 || k==51 || k==52 || k==5 || k==56 || k==57){
            const uint32_t next=(head-1)&7;
            if(k==1 || k==18)InlineX87Load(o,next,k==18,slow,j==0?forwarded:-1);
            else if(k==56 || k==57)InlineX87IntegerLoad(o,next,k==56?4:2,slow);
            else if(k==5)A.Put(FMOVd(next,other));
            else{A.LdLitX(X_P0,k==51?0x3FF0000000000000ull:0);A.Put(FMOVdx(next,X_P0));}
            binary32[next]=k==1 || k==51 || k==52 || k==57 || (k==5 && binary32[other]);
            bounds[next]=k==1?Bound{true,-149,128}:k==51 || k==52?Bound{true,0,0}:
                k==57?Bound{true,0,15}:k==56?Bound{true,0,31}:k==5?bounds[other]:Bound{};
            if(plan.c1[j])InlineX87Clear(0x200);
            head=next;dirty|=1u<<head;continue;
        }
        if(k==6){
            A.Put(FMOVd(16,head));A.Put(FMOVd(head,other));A.Put(FMOVd(other,16));
            const bool was=binary32[head];binary32[head]=binary32[other];binary32[other]=was;
            const Bound previous=bounds[head];bounds[head]=bounds[other];bounds[other]=previous;
            if(plan.c1[j])InlineX87Clear(0x200);
            dirty|=(1u<<head)|(1u<<other);continue;
        }
        if(k==9 || k==34){
            A.Put(FMOVd(other,head));dirty|=1u<<other;if(plan.c1[j])InlineX87Clear(0x200);
            binary32[other]=binary32[head];
            bounds[other]=bounds[head];
            if(k==9)pop();
            continue;
        }
        if(k==10){
            A.Put(MOV(5,6));A.Put(UBFX(4,6,11,3));A.Put(ADDi(4,4,head));A.Put(BFI(5,4,11,3));
            A.Put(BFI(7,5,0,16));ax=true;continue;
        }
        if(k==49 || k==50){
            A.Put(k==49?FNEGd(head,head):FABSd(head,head));dirty|=1u<<head;
            if(plan.c1[j])InlineX87Clear(0x200);
            continue;
        }
        if(k==53){A.Put(FMOVdx(17,XZR));InlineX87Compare(head,17);continue;}
        if(k==54 || k==55){
            A.Put(FMOVd(16,head));
            const uint32_t flagsDone=A.NewLabel();
            if(k==54){
                A.Put(FCMPzd(16));A.Bc(C_MI,slow);const uint32_t zero=A.NewLabel();A.Bc(C_EQ,zero);
                A.Put(FMOVxd(X_P0,16));A.Put(Bitfield(2,true,W_F0,X_P0,52,62));A.Put(CMPi(W_F0,123));A.Bc(C_CC,slow);A.Bind(zero);
                A.Put(FSQRTd(18,16));
                if(!plan.c1[j])A.Tb(6,5,flagsDone,true);
                A.Put(FNEGd(19,16));A.Put(FMADDd(22,18,18,19));A.Put(FCMPzd(22));A.Put(CSET(4,C_NE));
                if(plan.c1[j])A.Put(CSET(5,C_GT));
            }else{
                A.Put(FRINTNd(18,16));
                if(!plan.c1[j])A.Tb(6,5,flagsDone,true);
                A.Put(FCMPd(18,16));A.Put(CSET(4,C_NE));
                if(plan.c1[j]){A.Put(FABSd(19,18));A.Put(FABSd(20,16));A.Put(FCMPd(19,20));A.Put(CSET(5,C_GT));}
            }
            if(plan.c1[j]){A.Put(AND(5,5,4));InlineX87Clear(0x200);A.Put(ORR(6,6,5,9));}
            A.Put(ORR(6,6,4,5));A.Bind(flagsDone);
            A.Put(FMOVd(head,18));binary32[head]=false;bounds[head]={};dirty|=1u<<head;continue;
        }
        if(k==2 || k==14 || k==19 || k==20){
            storeSize=(k==2 || k==14)?4:8;InlineX87Address(o,storeSize,slow,true);
            if(storeSize==4){
                A.Put(FCVTsd(16,head));A.Put(FMOVws(W_MEM,16));A.Put(UBFX(W_F0,W_MEM,23,8));
                A.Put(CMPi(W_F0,255));A.Bc(C_EQ,slow);
                const uint32_t normal=A.NewLabel();A.Cbnz(W_F0,normal);
                A.Put(LSLi(W_F0,W_MEM,1));A.Cbnz(W_F0,slow);
                A.Put(FCMPzd(head));A.Bc(C_NE,slow);A.Bind(normal);
                A.Put(MOV(0,W_MEM));A.Put(FCVTds(17,16));
                A.Put(FCMPd(17,head));A.Put(CSET(4,C_NE));A.Put(FABSd(18,17));A.Put(FABSd(19,head));
                A.Put(FCMPd(18,19));A.Put(CSET(5,C_GT));A.Put(AND(5,5,4));
                InlineX87Clear(0x200);A.Put(ORR(6,6,4,5));A.Put(ORR(6,6,5,9));
            }else{A.Put(FMOVxd(0,head));InlineX87Clear(0x200);}
            if(k==2 || k==20)pop();
            continue;
        }
        const bool mem=k==3 || k==4 || (k>=11 && k<=13) || (k>=15 && k<=17) || (k>=21 && k<=28) || (k>=60 && k<=75);
        uint32_t src=other;
        if(mem){
            if(k>=60 && k<=75)InlineX87IntegerLoad(o,23,k>=68?2:4,slow);
            else InlineX87Load(o,23,o.b==0xDC,slow);
            src=23;
        }
        if(k==29)src=(head+1)&7;
        if(k==29 || (o.b==0xD8 && (kind==2 || kind==3)) || (mem&&(kind==2 || kind==3))){
            InlineX87Compare(head,src);if(kind==3 || k==29)pop();if(k==29)pop();continue;
        }
        const uint32_t dst=mem || o.b==0xD8?head:other;
        const bool right32=mem?(k>=68 || (!(k>=60) && o.b!=0xDC)):binary32[src];
        const Bound right=mem?(k>=68?Bound{true,0,15}:k>=60?Bound{true,0,31}:
            o.b!=0xDC?Bound{true,-149,128}:Bound{}):bounds[src];
        Bound result;
        // Repeated squaring can double proof exponents through a full island.
        // Compute in64 bits and forget facts that no longer fit the descriptor;
        // signed overflow must never turn an unknown-wide result into a proof.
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
        // These limits imply the SAME dynamic result guard would pass. Retain
        // every residual/PE/C1 calculation, store rounding and exceptional path.
        const bool bounded=result.known && result.magnitude<=1022 && result.quantum>=(kind==1?-963:-1022);
        const bool exact=bounded && (int64_t)result.magnitude-result.quantum<=53;
        InlineX87Math(kind,head,src,dst,slow,plan.c1[j],binary32[head]&&right32,bounded,exact);
        bounds[dst]=result;
        // DE register arithmetic pops; DE memory FI arithmetic does not.
        // MakeInlineX87Plan already makes that distinction. Preserve it here
        // even when eight mistaken pops would otherwise hide the head error.
        binary32[dst]=false;dirty|=1u<<dst;if(!mem && o.b==0xDE)pop();
    }
    if(dirty!=plan.valuesWritten || (uint32_t)head!=plan.head)return false;
    if(head){A.Put(UBFX(4,6,11,3));A.Put(ADDi(4,4,head));A.Put(BFI(6,4,11,3));}
    // x0 (terminal value), x1 (terminal pointer), w2 (initial shadow head)
    // and w7 (possible AX result) are untouched by publication. Keeping these
    // call-free temporaries in registers removes the per-island stack frame.
    InlineX87Publish(plan,n);
    if(ax)A.Put(MOV(GReg(EAX),7));
    if(storeSize)A.Put(storeSize==4?STRw(0,1,0):STRx(0,1,0));
    // All numeric/address proofs still precede commit. Refusal branches to
    // the same original batch, emitted after the complete hot block; success
    // now falls through without branching over its cold preparation code.
    AddTail(TK_X87_BATCH,false,slow,done,first,n,0,0);
    A.Bind(done);guardLive=false;InlineX87Remember(plan);
    return !A.bad;
}
