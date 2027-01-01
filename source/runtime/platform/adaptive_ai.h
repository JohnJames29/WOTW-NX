#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace tj::platform {
// Visible, completed world observations only. This interface intentionally has
// no input packet, queued attack, hidden RNG, speed modifier or future state.
struct FighterObservation {
    float x=0,y=0,z=0,radius=0;uint8_t team=0,action=0;
    bool active=false,cpu=false,attacking=false,guarding=false,armed=false;
    bool dodging=false,airborne=false,clearLocalSpace=true;
    uint8_t attackClass=0,humanSlot=255;float health=100;
    float animationClock=0,rage=0;
    uint8_t comboWindowA=4,comboWindowB=6,characterClass=0;
    bool raging=false,taunting=false,inhibited=false;
    // Original object-contact candidates, not invented destructibility flags.
    float impactX=0,impactZ=0,impactValue=0;
    float incomingFrames=1e9f;bool incomingProjectile=false;
    bool approachingItem=false;
    uint8_t visibleTarget=255;
};
enum TacticalDecision : uint8_t { Original,Guard,Evade,Release,Attack,Flank,Pressure,Space,Bait,Alternative,DecisionCount };
struct TacticalResult {uint32_t commands=0;float x=0,z=0;bool changed=false;uint8_t decision=0;};

// Original state-table bounds end at 0x4b. +11 is an attack class (1..18),
// not a boolean that can be inferred from an invented idle-state fixture.
// The original filter at 38d8b recognizes guard-hold 0x11; the original vertical
// motion path at 43762 recognizes 0xc/0xd/0x48, not guarding.
inline bool IsGuardAction(uint8_t action){return action==0x10||action==0x11;}
inline bool IsAirAction(uint8_t action){return action==0xb||action==0xc||action==0xd||action==0xe||action==0x1c||action==0x1d||action==0x27||action==0x48;}

// v0.93: EXTREME and UNFAIR no longer share one CPU. Every number is a reaction
// time, cooldown, probability or learning rate on top of the same visible-only
// observations: the CPU still never reads input packets, never forces animations,
// never extends reach or damage (UNFAIR's separate 1.25x/0.75x health and damage
// rule is unchanged) and never blocks with certainty.
struct CombatTier {
    uint8_t delay=12;                       // frames between a visible event and the CPU seeing it
    uint8_t defenseBase=24,defenseJitter=15;// cooldown between defensive reactions
    int guardBonus=0,catchBonus=0;          // added to the guard / catch percentages
    uint8_t catchBase=36,catchJitter=12;
    uint8_t readyBase=18,readyJitter=13;    // pause between offensive decisions
    uint8_t noise=8;                        // +-random spread on move scores
    uint8_t learnDivisor=8;                 // in-match outcome learning rate (1/n)
    float learnScale=1.f;                   // weight of learned outcomes in choices
    bool punish=false;                      // counterattack after a block and punish whiffs
    uint8_t punishWindow=0;
    bool strategy=false;                    // play the health lead / deficit
    uint8_t environmentCooldown=120;bool environmentOpen=false; // object lanes also against open opponents
    int dodgeBias=0;                        // extra evasion against weapons and rage
    uint8_t legacyDefense=30,legacyPeriod=6;
};
inline CombatTier TierFor(unsigned difficulty){
    CombatTier t;
    if(difficulty>=4){   // UNFAIR: near-human-best reactions, fast adaptation, relentless punishment
        t.delay=6;t.defenseBase=12;t.defenseJitter=8;t.guardBonus=12;t.catchBonus=15;t.catchBase=24;t.catchJitter=8;
        t.readyBase=10;t.readyJitter=8;t.noise=4;t.learnDivisor=4;t.learnScale=2.f;t.punish=true;t.punishWindow=14;t.strategy=true;
        t.environmentCooldown=60;t.environmentOpen=true;t.dodgeBias=20;t.legacyDefense=18;t.legacyPeriod=4;
    }else if(difficulty==3){   // EXTREME: quick, punishing, strategic
        t.delay=9;t.defenseBase=18;t.defenseJitter=12;t.guardBonus=6;t.catchBonus=8;t.catchBase=30;t.catchJitter=10;
        t.readyBase=14;t.readyJitter=10;t.noise=6;t.learnDivisor=6;t.learnScale=1.4f;t.punish=true;t.punishWindow=10;t.strategy=true;
        t.environmentCooldown=90;t.environmentOpen=false;t.dodgeBias=10;t.legacyDefense=24;t.legacyPeriod=5;
    }
    return t;
}
}
#include "expert_combat.h"
namespace tj::platform {

class TacticalAI {
public:
    enum Trait : uint8_t { Rush,Block,Dodge,Retreat,Jump,Close,Far,Whiff,TraitCount };
    static constexpr unsigned Classes=19,Contexts=8,Window=48,Delay=12;   // Delay: the EXTREME/UNFAIR maximum (see CombatTier)
    struct Summary {
        uint32_t samples=0,attacks=0;std::array<float,TraitCount> tendency{};
        float repetition=0,predictability=0;uint8_t dominant=0;bool confident=false;
    };
    static constexpr size_t ModelBytes=16+4*(TraitCount*2+Classes*2+Contexts*Classes*2+Classes*Classes+12)+8;
private:
    struct Persistent {
        std::array<uint16_t,TraitCount> slow{};
        std::array<uint16_t,Classes> attacks{};
        std::array<std::array<uint16_t,Classes>,Contexts> follow{};
        std::array<std::array<uint8_t,Classes>,Classes> combos{};
        uint32_t samples=0,attackStarts=0,whiffs=0;
    };
    struct Recent {
        std::array<uint8_t,Window> events{};std::array<uint16_t,TraitCount> totals{};
        std::array<uint8_t,32> attacks{};std::array<uint8_t,Classes> counts{};
        unsigned cursor=0,count=0,attackCursor=0,attackCount=0;
        FighterObservation previous{};bool valid=false,wasAttacking=false;
        uint8_t previousAttack=0,context=0,lastFlags=0;uint32_t attackEnd=0;
        float healthAtStart=0,velocityX=0,velocityZ=0;uint8_t watchedCpu=255;
    };
    struct Frame {uint32_t tick=0;std::array<FighterObservation,4> fighters{};bool valid=false;};
    struct Mind {
        uint32_t lastDecision=0,guardUntil=0,defenseReady=0,attackReady=0,releaseTick=0,baitUntil=0;
        uint8_t target=255,choice=0;bool guarding=false,releasePending=false;
    };
    std::array<Persistent,4> models_{};std::array<Recent,4> recent_{};
    std::array<Frame,32> history_{};std::array<Mind,4> minds_{};
    uint32_t lastCapture_=~0u,lastLearn_=~0u;bool dirty_=false;
    ExpertCombat expert_;CombatTier tier_{};
    static float sq(float x){return x*x;}
    static unsigned key(const FighterObservation&o,unsigned fallback){return o.humanSlot<4?o.humanSlot:fallback;}
    static bool ready(uint32_t tick,uint32_t deadline){return (int32_t)(tick-deadline)>=0;}
    static uint64_t hash(const uint8_t*p,size_t n){uint64_t h=1469598103934665603ull;while(n--){h^=*p++;h*=1099511628211ull;}return h;}
    void learn(uint32_t seen,const Frame& frame){
        if(seen==lastLearn_||seen%6)return;lastLearn_=seen;
        unsigned observed=0;
        for(unsigned i=0;i<4;++i){const auto&h=frame.fighters[i];if(!h.active||h.cpu)continue;
            const unsigned slot=key(h,i);if(observed&(1u<<slot))continue;
            unsigned enemy=4;float distance=1e30f;
            for(unsigned j=0;j<4;++j){const auto&c=frame.fighters[j];if(!c.active||!c.cpu||c.team==h.team)continue;
                float d=sq(c.x-h.x)+sq(c.z-h.z);if(d<distance){distance=d;enemy=j;}}
            if(enemy==4)continue;const auto&cpu=frame.fighters[enemy];const float reach=h.radius+cpu.radius;
            // Local original-target observations, not remote world surveillance.
            if(!std::isfinite(reach)||reach<=0||distance>sq(reach*7)||std::fabs(h.y-cpu.y)>reach*2)continue;
            observed|=1u<<slot;auto&r=recent_[slot];auto&m=models_[slot];uint8_t flags=0;
            r.velocityX=r.valid?h.x-r.previous.x:0;r.velocityZ=r.valid?h.z-r.previous.z:0;
            if(r.valid){const float dx=cpu.x-r.previous.x,dz=cpu.z-r.previous.z,n=std::sqrt(dx*dx+dz*dz);
                if(n>.001f){float toward=((h.x-r.previous.x)*dx+(h.z-r.previous.z)*dz)/n;
                    const float lateral=std::fabs(r.velocityX*dz-r.velocityZ*dx)/n;
                    if(toward>reach*.08f)flags|=1u<<Rush;if(toward< -reach*.08f)flags|=1u<<Retreat;
                    if(lateral>reach*.08f&&(cpu.attacking||h.guarding))flags|=1u<<Dodge;}}
            if(h.guarding)flags|=1u<<Block;if(h.dodging)flags|=1u<<Dodge;if(h.airborne)flags|=1u<<Jump;
            if(distance<sq(reach*1.5f))flags|=1u<<Close;if(distance>sq(reach*2.5f))flags|=1u<<Far;
            const bool start=h.attacking&&(!r.wasAttacking||h.action!=r.previous.action);
            if(r.valid&&r.wasAttacking&&!h.attacking){
                r.attackEnd=seen;r.context=3;
                // A miss is established only after the visible attack finishes.
                if(r.watchedCpu==enemy&&cpu.health>=r.healthAtStart-.001f){flags|=1u<<Whiff;if(m.whiffs<0xffffffffu)++m.whiffs;}
            }else if(r.valid&&r.previous.dodging&&!h.dodging)r.context=2;
            else if(r.valid&&r.previous.guarding&&!h.guarding)r.context=1;
            else if(r.valid&&h.health<r.previous.health)r.context=4;
            else if(!r.valid||seen-r.attackEnd>30)r.context=(flags&(1u<<Retreat))?5:distance<sq(reach*1.5f)?6:0;
            if(start){unsigned a=h.attackClass<Classes?h.attackClass:0;
                // Only actual attack transitions are counted, never held frames.
                if(a){
                    if(r.attackCount==r.attacks.size())--r.counts[r.attacks[r.attackCursor]];else ++r.attackCount;
                    r.attacks[r.attackCursor]=a;++r.counts[a];r.attackCursor=(r.attackCursor+1)%r.attacks.size();
                    if(m.attacks[a]>=1024){for(auto&n:m.attacks)n=(n+1)/2;}++m.attacks[a];
                    auto&f=m.follow[r.context];if(f[a]>=512){for(auto&n:f)n=(n+1)/2;}++f[a];
                    if(r.previousAttack){auto&c=m.combos[r.previousAttack];if(c[a]>=127){for(auto&n:c)n=(n+1)/2;}++c[a];}
                    r.previousAttack=a;if(m.attackStarts<0xffffffffu)++m.attackStarts;
                }
                r.healthAtStart=cpu.health;r.watchedCpu=enemy;
            }
            if(r.count==Window){const auto old=r.events[r.cursor];for(unsigned t=0;t<TraitCount;++t)r.totals[t]-=(old>>t)&1u;}else ++r.count;
            r.events[r.cursor]=flags;r.cursor=(r.cursor+1)%Window;
            for(unsigned t=0;t<TraitCount;++t){const int value=(flags&(1u<<t))?256:0;r.totals[t]+=(flags>>t)&1u;
                // Approximately 25 s trend at 60 Hz; recent 4.8 s window has
                // greater weight so a changed playstyle replaces old assumptions.
                const int delta=value-int(m.slow[t]);m.slow[t]=(uint16_t)(int(m.slow[t])+(delta?delta/256+(delta>0?1:-1):0));}
            if(m.samples<0xffffffffu)++m.samples;r.lastFlags=flags;r.previous=h;r.wasAttacking=h.attacking;r.valid=true;dirty_=true;
        }
    }
public:
    void Reset(){models_={};expert_.Reset();dirty_=false;ResetRound();}
    void SetTier(unsigned difficulty){tier_=TierFor(difficulty);if(tier_.delay>Delay)tier_.delay=Delay;expert_.SetTier(tier_);}
    const CombatTier& Tier()const{return tier_;}
    void ResetRound(){expert_.ResetRound();history_={};minds_={};recent_={};lastCapture_=lastLearn_=~0u;}
    bool Dirty()const{return dirty_||expert_.Dirty();}
    void MarkSaved(){dirty_=false;expert_.MarkSaved();}
    ExpertCombat& Expert(){return expert_;}
    const ExpertCombat& Expert()const{return expert_;}
    void Observe(uint32_t tick,const std::array<FighterObservation,4>& f){
        if(tick==lastCapture_)return;lastCapture_=tick;history_[tick%history_.size()]={tick,f,true};
    }
    Summary Describe(unsigned slot)const{
        Summary s;if(slot>=4)return s;const auto&m=models_[slot];const auto&r=recent_[slot];s.samples=m.samples;s.attacks=m.attackStarts;
        s.confident=m.samples>=12;
        for(unsigned t=0;t<TraitCount;++t){const float slow=m.slow[t]/256.f;
            s.tendency[t]=r.count>=12?.8f*r.totals[t]/r.count+.2f*slow:slow;}
        unsigned max=0,sum=0;for(unsigned a=1;a<Classes;++a){unsigned n=r.attackCount>=4?r.counts[a]:m.attacks[a];sum+=n;if(n>max){max=n;s.dominant=a;}}
        s.repetition=sum>=3?float(max)/sum:0;
        unsigned largest=0,total=0;const auto&follow=m.follow[r.context];for(unsigned a=1;a<Classes;++a){total+=follow[a];largest=std::max<unsigned>(largest,follow[a]);}
        s.predictability=total>=4?float(largest)/total:0;
        if(r.previousAttack){largest=total=0;for(auto n:m.combos[r.previousAttack]){total+=n;largest=std::max<unsigned>(largest,n);}
            if(total>=4)s.predictability=std::max(s.predictability,float(largest)/total);}
        return s;
    }
    TacticalResult Decide(uint32_t tick,unsigned self,uint32_t original,float mx,float mz,unsigned preferred=4){
        TacticalResult out{original,mx,mz,false,Original};if(self>=4)return out;
        const uint32_t seen=tick-tier_.delay;const auto&frame=history_[seen%history_.size()];if(!frame.valid||frame.tick!=seen)return out;
        learn(seen,frame);expert_.Observe(seen,frame.fighters);
        const auto&me=frame.fighters[self];if(!me.active||!me.cpu)return out;
        unsigned target=4;float distance=1e30f;
        for(unsigned i=0;i<4;++i){const auto&o=frame.fighters[i];if(i==self||!o.active||o.team==me.team)continue;
            const float d=sq(o.x-me.x)+sq(o.z-me.z);if(d<distance){distance=d;target=i;}}
        if(preferred<4&&preferred!=self&&frame.fighters[preferred].active&&frame.fighters[preferred].team!=me.team){target=preferred;distance=sq(frame.fighters[target].x-me.x)+sq(frame.fighters[target].z-me.z);}
        if(target==4)return out;const auto&foe=frame.fighters[target];const float reach=me.radius+foe.radius;
        if(!std::isfinite(reach)||reach<=0)return out;
        auto&mind=minds_[self];if(mind.target!=target){mind=Mind{};mind.target=target;}
        const auto model=foe.cpu?Summary{}:Describe(key(foe,target));const auto&t=model.tendency;
        // Own animation is immediate proprioception; opponent information stays
        // delayed. Applying that delay to our own combo windows misses them.
        const auto&current=history_[tick%history_.size()];
        if(current.valid&&current.tick==tick&&current.fighters[self].active){
            auto q=expert_.Decide(tick,self,target,current.fighters[self],frame.fighters,original,mx,mz);
            if(q.decision)return q;
        }
        const bool evading=foe.dodging||(!foe.cpu&&(recent_[key(foe,target)].lastFlags&(1u<<Dodge)));
        const bool close=distance<sq(reach*1.25f),near=distance<sq(reach*(foe.armed?1.8f:1.5f));
        const bool sameLevel=std::fabs(foe.y-me.y)<reach*.75f,free=!me.attacking&&!me.dodging&&!me.airborne;
        constexpr uint32_t starts=0xC001Bu,release=0xE0u;
        auto request=[&](uint32_t command,uint8_t decision){out.commands=(out.commands&~(starts|release))|command;out.decision=decision;};
        if(tick-mind.lastDecision>=tier_.legacyPeriod){
            mind.lastDecision=tick;
            // Competent baseline defense, with learned variety and spacing.
            if(near&&sameLevel&&free&&ready(tick,mind.defenseReady)&&
               (foe.attacking||(model.confident&&model.repetition>.7f&&t[Rush]>.3f))){
                mind.defenseReady=tick+tier_.legacyDefense;mind.releasePending=false;
                if((t[Rush]>.25f||model.repetition>.65f)&&((mind.choice++%3)==1)){
                    // 0x4000 is the original right-stick rotation request and
                    // is filtered out unarmed. Use the real A-down jump (4)
                    // for an evasive hop; never invent an unarmed dodge bit.
                    request(0x4,Evade);mind.guardUntil=0;mind.attackReady=tick+18;
                }else mind.guardUntil=tick+8;
            }
            if(free&&sameLevel&&!foe.attacking&&!foe.airborne&&ready(tick,mind.attackReady)&&ready(tick,mind.guardUntil)&&!mind.guarding&&!me.guarding&&!out.decision){
                if(evading&&model.confident&&t[Dodge]>.12f){mind.baitUntil=tick+12;out.decision=Bait;}
                else if(close&&ready(tick,mind.baitUntil)){
                    // Original X/Y attack starts. B is the complete original
                    // pickup/grab/throw request, not pickup-bit 1 on its own.
                    const bool guardHabit=model.confident&&t[Block]>.28f;
                    const bool grab=(foe.guarding||guardHabit)&&!foe.airborne&&(mind.choice++%3)!=0;
                    uint32_t attack=grab?0xC0003u:((mind.choice++&1)?0x8u:0x10u);
                    request(attack,grab?Alternative:Attack);mind.releasePending=!grab;mind.releaseTick=tick+2;
                    const bool punish=model.confident&&(t[Whiff]>.02f||model.predictability>.65f);
                    mind.attackReady=tick+(punish?20:26)+(self*3)%7;
                }
            }
            if(me.clearLocalSpace&&sameLevel){
                const float mag=std::sqrt(mx*mx+mz*mz),d=std::sqrt(distance);
                if(mag>.001f&&d>.001f){
                    float tx=mx,tz=mz;uint8_t decision=Original;
                    if(model.confident&&near&&!me.attacking&&(t[Rush]>.28f||(foe.airborne&&t[Jump]>.25f))){tx=-(foe.x-me.x)/d;tz=-(foe.z-me.z)/d;decision=Space;}
                    else if(model.confident&&t[Retreat]>.25f&&!near){
                        const auto&r=recent_[key(foe,target)];
                        // Short extrapolation of already observed displacement,
                        // bounded to a quarter reach; no input/trajectory peek.
                        const float v=std::sqrt(sq(r.velocityX)+sq(r.velocityZ));
                        const float scale=v>.001f?std::min(.25f*reach/v,1.f):0;
                        tx=(foe.x-me.x+r.velocityX*scale)/d;tz=(foe.z-me.z+r.velocityZ*scale)/d;decision=Pressure;
                    }else if(distance>sq(reach*1.5f)&&distance<sq(reach*4)){
                        bool ally=false;for(unsigned i=0;i<4;++i){const auto&a=frame.fighters[i];if(i!=self&&a.active&&a.cpu&&a.team==me.team)ally|=sq(a.x-foe.x)+sq(a.z-foe.z)<sq(reach*1.5f);}
                        if(ally&&(mx*(foe.x-me.x)+mz*(foe.z-me.z))>0){const float side=(self&1)?1.f:-1.f;tx=mx-side*(foe.z-me.z)/d*mag*.25f;tz=mz+side*(foe.x-me.x)/d*mag*.25f;decision=Flank;}
                    }
                    const float n=std::sqrt(tx*tx+tz*tz);if(decision&&n>.001f){out.x=tx*mag/n;out.z=tz*mag/n;if(!out.decision)out.decision=decision;}
                }
            }
        }
        if(!ready(tick,mind.guardUntil)){
            request(mind.guarding?0x800u:0x400u,Guard);mind.guarding=true;
        }else if(mind.guarding){out.commands|=0x1000;mind.guarding=false;if(!out.decision)out.decision=Release;}
        if(!ready(tick,mind.baitUntil)&&!foe.attacking&&!mind.guarding){out.commands&=~starts;if(!out.decision)out.decision=Bait;}
        if(mind.releasePending&&ready(tick,mind.releaseTick)){out.commands|=release;mind.releasePending=false;if(!out.decision)out.decision=Attack;}
        out.changed=out.commands!=original||out.x!=mx||out.z!=mz;return out;
    }
    // Fixed-width, endian-defined, checksummed sidecar; no pointers/padding or
    // save-game attributes. Only slow bounded trends survive profile matches.
    bool SaveModel(uint8_t*out,size_t size)const{
        if(!out||size!=ModelBytes)return false;std::memset(out,0,size);std::memcpy(out,"WAI1",4);out[4]=1;out[5]=4;out[6]=TraitCount;out[7]=Classes;out[8]=Contexts;
        size_t at=16;auto put=[&](uint32_t v,unsigned bytes){while(bytes--){out[at++]=(uint8_t)v;v>>=8;}};
        for(const auto&m:models_){for(auto v:m.slow)put(v,2);for(auto v:m.attacks)put(v,2);for(auto row:m.follow)for(auto v:row)put(v,2);for(auto row:m.combos)for(auto v:row)put(v,1);put(m.samples,4);put(m.attackStarts,4);put(m.whiffs,4);}
        const uint64_t h=hash(out,at);for(unsigned i=0;i<8;++i)out[at++]=h>>(i*8);return at==size;
    }
    bool LoadModel(const uint8_t*in,size_t size){
        if(!in||size!=ModelBytes||std::memcmp(in,"WAI1",4)||in[4]!=1||in[5]!=4||in[6]!=TraitCount||in[7]!=Classes||in[8]!=Contexts)return false;
        for(unsigned i=9;i<16;++i)if(in[i])return false;
        uint64_t expected=0;for(unsigned i=0;i<8;++i)expected|=uint64_t(in[size-8+i])<<(i*8);if(expected!=hash(in,size-8))return false;
        std::array<Persistent,4> next{};size_t at=16;auto get=[&](unsigned bytes){uint32_t v=0;for(unsigned i=0;i<bytes;++i)v|=uint32_t(in[at++])<<(i*8);return v;};
        for(auto&m:next){for(auto&v:m.slow){v=get(2);if(v>256)return false;}for(auto&v:m.attacks){v=get(2);if(v>1024)return false;}
            for(auto&row:m.follow)for(auto&v:row){v=get(2);if(v>512)return false;}for(auto&row:m.combos)for(auto&v:row){v=get(1);if(v>127)return false;}
            m.samples=get(4);m.attackStarts=get(4);m.whiffs=get(4);}
        if(at!=size-8)return false;models_=next;ResetRound();dirty_=false;return true;
    }
};
}
