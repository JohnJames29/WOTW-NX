#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace tj::platform {
// Bounded contextual imitation and an engine-command executor. No player input
// packets, RNG inspection, guest action writes or changes to animation timing.
class ExpertCombat {
public:
    enum Move : uint8_t { Primary,Secondary,AirHeavy,AirTravel,Grab,Defend,Hop,Taunt,Rage,Catch,WeaponChain,WeaponThrow,MoveCount,NoMove=255 };
    enum Context : uint8_t { Open,Rushing,Guarding,Aerial,Recovery,Weapon,EnemyRage,Taunting,Retreating,Objects,ContextCount };
    static constexpr size_t ModelBytes=16+4*ContextCount*MoveCount*8+8;
    struct Evidence {uint32_t observed=0,executed=0,landed=0,received=0,refused=0;};
private:
    struct Stat {int16_t utility=0,imitation=0;uint16_t trials=0,examples=0;};
    struct Pending {uint32_t tick=0;uint8_t move=NoMove,context=0,enemy=255;float dealt=0,taken=0,rage=0,distance=0;bool executed=false,escape=false;};
    struct Learner {Pending pending{};FighterObservation previous{};uint32_t actionSince=0;uint8_t lastAction=255;bool valid=false;};
    struct Mind {Pending pending{};uint32_t ready=0,started=0,lastPulse=0,guardUntil=0,defenseReady=0,catchUntil=0,environmentUntil=0,environmentReady=0,punishUntil=0;
        uint8_t move=NoMove,target=255,lastState=255,stage=0,lastChoice=NoMove;bool guarding=false;uint32_t rng=0x574f5457;};
    std::array<std::array<std::array<Stat,MoveCount>,ContextCount>,4> stats_{};
    std::array<Learner,4> learners_{};std::array<Mind,4> minds_{};
    std::array<FighterObservation,4> lastWorld_{};
    std::array<FighterObservation,4> previousWorld_{};
    std::array<Evidence,MoveCount> evidence_{};
    struct Damage {uint32_t tick=0;uint8_t attacker=0,victim=0;float amount=0;};
    std::array<Damage,128> damages_{};unsigned damageRead_=0,damageCount_=0;uint32_t damageDrops_=0;
    uint32_t observedTick_=~0u;bool dirty_=false;CombatTier tier_{};uint32_t punishes_=0,strategyTurns_=0;
    static bool ready(uint32_t t,uint32_t d){return int32_t(t-d)>=0;}
    static float square(float a){return a*a;}
    static float dist(const FighterObservation&a,const FighterObservation&b){return std::sqrt(square(a.x-b.x)+square(a.z-b.z));}
    static bool ground(uint8_t a){return a==7||a==8||a==9||a==10;}
    static bool vulnerable(uint8_t a){return a==0x14||a==0x15||a==0x19||a==0x1a;}
    static unsigned human(const FighterObservation&f,unsigned fallback){return f.humanSlot<4?f.humanSlot:fallback;}
    static uint32_t random(Mind&m){uint32_t x=m.rng;x^=x<<13;x^=x>>17;x^=x<<5;return m.rng=x;}
    static uint8_t classify(const FighterObservation&f,const FighterObservation&old){
        if(f.action<=2)return Secondary;if(f.action>=3&&f.action<=5)return Primary;
        if(f.action==0x1c)return AirTravel;if(f.action==0x1d)return AirHeavy;
        if(f.action>=0x1e&&f.action<=0x26)return WeaponChain;
        // Throw animation outlives possession: +556F becomes empty after the
        // release. Original unarmed filtering cannot start this weapon state.
        if(f.action==0x12)return WeaponThrow;
        if(f.action==0x13&&old.incomingProjectile)return Catch;
        if(f.action==0x31||f.action==0x13)return Grab;
        if(f.guarding)return Defend;if(f.action==0x3a)return Taunt;
        if(f.action==0x28)return Rage;if(f.action==0xd&&old.action==0xc)return Hop;
        return NoMove;
    }
    static uint8_t context(const FighterObservation&f,const FighterObservation&enemy,const FighterObservation*previous=nullptr){
        const float reach=f.radius+enemy.radius;
        if(enemy.raging)return EnemyRage;if(enemy.taunting)return Taunting;
        if(enemy.guarding)return Guarding;if(enemy.armed||f.incomingProjectile)return Weapon;
        if(vulnerable(enemy.action))return Recovery;if(enemy.airborne)return Aerial;
        if(previous&&dist(f,enemy)-dist(f,*previous)>reach*.015f)return Retreating;
        if(previous&&dist(f,*previous)-dist(f,enemy)>reach*.015f)return Rushing;
        if(f.impactValue>0||enemy.approachingItem)return Objects;return Open;
    }
    void update(unsigned slot,Pending&p,bool imitation,const FighterObservation&me,const FighterObservation&foe){
        if(slot>=4||p.move>=MoveCount||p.context>=ContextCount)return;
        // Exact accepted HP loss is supplied by the health-return hook. Requests
        // rejected by animation rules never count as successful executions.
        float reward=p.dealt-p.taken;
        if((p.move==Defend||p.move==Catch)&&p.executed&&p.taken==0)reward+=8;
        if(p.move==Catch&&me.armed)reward+=3;
        if(p.move==Taunt)reward+=(me.rage-p.rage)*.5f;
        if(p.move==AirTravel||p.move==Hop){float gain=dist(me,foe)-p.distance;
            reward+=p.escape?std::max(-4.f,std::min(4.f,gain)):std::max(-4.f,std::min(4.f,-gain));}
        if(!p.executed)reward=-3;
        const int value=int(std::max(-32.f,std::min(32.f,reward))*16);
        auto&s=stats_[slot][p.context][p.move];auto&q=imitation?s.imitation:s.utility;auto&n=imitation?s.examples:s.trials;
        q=int16_t(int(q)+(value-int(q))/std::max<int>(2,tier_.learnDivisor));if(n<4096)++n;dirty_=true;p=Pending{};
    }
    void begin(Mind&m,unsigned move,unsigned cx,unsigned enemy,uint32_t tick,const FighterObservation&me,const FighterObservation&foe){
        m.move=uint8_t(move);m.target=uint8_t(enemy);m.started=tick;m.stage=0;m.lastState=255;m.lastPulse=tick-8;
        m.pending={tick,uint8_t(move),uint8_t(cx),uint8_t(enemy),0,0,me.rage,dist(me,foe),false};
        m.pending.escape=move==Hop||cx==EnemyRage||(cx==Rushing&&me.health<foe.health*.65f);
        m.lastChoice=uint8_t(move);
    }
public:
    void SetTier(const CombatTier&t){tier_=t;}
    uint32_t Punishes()const{return punishes_;}uint32_t StrategyTurns()const{return strategyTurns_;}
    void Reset(){stats_={};evidence_={};dirty_=false;damageDrops_=0;ResetRound(false);}
    void Settle(){
        for(unsigned i=0;i<4;++i){auto&m=minds_[i];if(m.pending.enemy<4&&!lastWorld_[m.pending.enemy].cpu)update(human(lastWorld_[m.pending.enemy],m.pending.enemy),m.pending,false,lastWorld_[i],lastWorld_[m.pending.enemy]);
            auto&r=learners_[i];if(r.pending.enemy<4)update(i,r.pending,true,r.previous,lastWorld_[r.pending.enemy]);}
    }
    void ResetRound(bool settle=true){
        if(settle)Settle();
        learners_={};minds_={};lastWorld_={};previousWorld_={};observedTick_=~0u;damageRead_=damageCount_=0;
        for(unsigned i=0;i<4;++i)minds_[i].rng=0x574f5457u+i*0x9e3779b9u;}
    bool Dirty()const{return dirty_;}void MarkSaved(){dirty_=false;}
    const auto& EvidenceByMove()const{return evidence_;}
    uint32_t DamageDrops()const{return damageDrops_;}
    int Learned(unsigned slot,unsigned cx,unsigned move,bool imitation=false)const{
        if(slot>=4||cx>=ContextCount||move>=MoveCount)return 0;const auto&s=stats_[slot][cx][move];return imitation?s.imitation:s.utility;
    }
    void RecordDamage(unsigned attacker,unsigned victim,float damage,uint32_t tick){
        if(attacker>=4||victim>=4||!std::isfinite(damage)||damage<=0)return;
        auto credit=[&](Pending&p,bool dealt){if(p.move<MoveCount&&tick-p.tick<120&&(!dealt||p.executed)){if(dealt)p.dealt+=damage;else p.taken+=damage;}};
        credit(minds_[attacker].pending,true);credit(minds_[victim].pending,false);
        // Human observation and its outcome must advance on the same delayed
        // timeline. Immediate hit notifications must not label a previous move.
        if(damageCount_<damages_.size()){damages_[(damageRead_+damageCount_)%damages_.size()]={tick,uint8_t(attacker),uint8_t(victim),damage};++damageCount_;}else ++damageDrops_;
        if(minds_[attacker].pending.move<MoveCount&&minds_[attacker].pending.executed)++evidence_[minds_[attacker].pending.move].landed;
        if(minds_[victim].pending.move<MoveCount)++evidence_[minds_[victim].pending.move].received;
    }
    void Observe(uint32_t tick,const std::array<FighterObservation,4>&f){
        if(observedTick_==tick)return;observedTick_=tick;
        for(unsigned i=0;i<4;++i){const auto&h=f[i];if(!h.active||h.cpu)continue;
            unsigned slot=human(h,i),enemy=4;float nearest=1e30f;
            for(unsigned j=0;j<4;++j)if(f[j].active&&f[j].cpu&&f[j].team!=h.team){float d=dist(h,f[j]);if(d<nearest){enemy=j;nearest=d;}}
            if(h.visibleTarget<4&&f[h.visibleTarget].active&&f[h.visibleTarget].cpu&&f[h.visibleTarget].team!=h.team){enemy=h.visibleTarget;nearest=dist(h,f[enemy]);}
            if(enemy==4||nearest>(h.radius+f[enemy].radius)*7)continue;
            auto&r=learners_[slot];const auto&foe=f[enemy];uint8_t move=classify(h,r.previous);
            if(r.pending.move<MoveCount&&(tick-r.pending.tick>=48||(move<MoveCount&&move!=r.pending.move)))update(slot,r.pending,true,h,foe);
            const bool defensive=move==Defend||move==Catch,threat=foe.attacking||h.incomingProjectile||(move==Catch&&r.previous.incomingProjectile);
            if(h.action!=r.lastAction||(defensive&&threat&&r.pending.move==NoMove)){r.lastAction=h.action;r.actionSince=tick;
                if(move<MoveCount&&(!defensive||threat)){++evidence_[move].observed;
                    // Collapse the three stages into one contextual technique.
                    if(r.pending.move!=move){r.pending={tick,move,move==Catch?uint8_t(Weapon):context(h,foe,lastWorld_[enemy].active?&lastWorld_[enemy]:nullptr),uint8_t(enemy),0,0,h.rage,nearest,true};
                        r.pending.escape=move==Hop||(move==AirTravel&&r.valid&&nearest>dist(r.previous,foe));}}}
            r.previous=h;r.valid=true;
        }
        while(damageCount_&&ready(tick,damages_[damageRead_].tick)){
            const auto hit=damages_[damageRead_];damageRead_=(damageRead_+1)%damages_.size();--damageCount_;
            for(unsigned i=0;i<4;++i){if(!f[i].active||f[i].cpu)continue;auto&p=learners_[human(f[i],i)].pending;
                if(p.move>=MoveCount||int32_t(hit.tick-p.tick)<0||hit.tick-p.tick>=120)continue;
                if(i==hit.attacker&&p.enemy==hit.victim)p.dealt+=hit.amount;
                if(i==hit.victim&&p.enemy==hit.attacker)p.taken+=hit.amount;
            }
        }
        previousWorld_=lastWorld_;lastWorld_=f;
    }
    TacticalResult Decide(uint32_t tick,unsigned self,unsigned target,const FighterObservation&me,
                          const std::array<FighterObservation,4>&world,uint32_t original,float mx,float mz){
        TacticalResult out{original,mx,mz,false,Original};if(self>=4||target>=4||!me.cpu)return out;
        const auto&foe=world[target];const float reach=me.radius+foe.radius,d=dist(me,foe);
        if(!std::isfinite(reach)||reach<=0||!std::isfinite(d))return out;
        auto&m=minds_[self];const unsigned slot=foe.cpu?4:human(foe,target);const bool level=std::fabs(me.y-foe.y)<reach;
        if(m.target!=target){if(m.pending.enemy<4){const auto&old=world[m.pending.enemy];update(old.cpu?4:human(old,m.pending.enemy),m.pending,false,me,old);}
            m.move=NoMove;m.stage=0;m.lastState=255;m.rng^=(tick+1)*0x9e3779b9u+target*0x85ebca6bu;if(!m.rng)m.rng=1;m.target=uint8_t(target);}
        const uint8_t cx=context(world[self],foe,previousWorld_[target].active?&previousWorld_[target]:nullptr);
        auto learned=[&](unsigned where,unsigned move){if(slot>=4)return 0;const auto&s=stats_[slot][where][move];return int((int(s.utility)+std::max(0,int(s.imitation)))*tier_.learnScale);};
        constexpr uint32_t requestBits=0xC0003u|4|8|16|0xE0|0x400|0x800|0x1000|0x8000|0x10000|0x100000;
        auto pulse=[&](uint32_t command,uint8_t decision){out.commands=(original&~requestBits)|command;out.decision=decision;};
        if(m.pending.move<MoveCount){
            uint8_t actual=classify(me,me);if(actual==m.pending.move||(m.pending.move==Catch&&(me.action==0x13||me.armed))||(m.pending.move==Hop&&(me.action==0xc||me.action==0xd))){
                if(!m.pending.executed)++evidence_[m.pending.move].executed;m.pending.executed=true;}
            if(tick-m.pending.tick>=60){if(!m.pending.executed)++evidence_[m.pending.move].refused;update(slot,m.pending,false,me,foe);}
        }
        if(me.inhibited){m.move=NoMove;return out;}
        // Constant-velocity estimate from two *observed* object positions. The
        // estimate is already twelve frames old; attempt the actual contextual
        // catch near its predicted arrival, with misses and a real cooldown.
        const auto&seenMe=world[self];
        if(ground(me.action)&&seenMe.incomingProjectile&&seenMe.incomingFrames>=12&&seenMe.incomingFrames<=19&&ready(tick,m.defenseReady)){
            m.defenseReady=tick+tier_.catchBase+random(m)%std::max<uint32_t>(1,tier_.catchJitter);
            const int chance=std::max(40,std::min(90+tier_.catchBonus/2,75+tier_.catchBonus+(learned(Weapon,Catch)-learned(Weapon,Defend)/2)/16));
            if(int(random(m)%100)<chance){if(m.pending.move<MoveCount)update(slot,m.pending,false,me,foe);
                begin(m,Catch,Weapon,target,tick,me,foe);m.catchUntil=tick+3;}
        }
        if(!ready(tick,m.catchUntil)){pulse(0xc0003,Alternative);out.changed=out.commands!=original;return out;}
        // Ground chains use the character's actual original combination window.
        // No animation, position, facing or damage value is forced by this code.
        if(!me.armed&&(me.action<=1||(me.action>=3&&me.action<=4))){
            unsigned move=me.action<3?Secondary:Primary;float threshold=me.action<3?me.comboWindowA:me.comboWindowB;
            if(me.animationClock>=threshold&&tick-m.lastPulse>=3&&m.lastState!=me.action){
                pulse(move==Secondary?8:16,Attack);m.lastPulse=tick;m.lastState=me.action;
            }else if(m.pending.move==move){pulse(0,Attack);
            }
        }else if(me.armed&&(me.action==0x1e||me.action==0x1f||me.action==0x21||me.action==0x22||me.action==0x24||me.action==0x25)){
            // Original selector condition 10 at 383A7 requires clock > 9.
            if(me.animationClock>9&&tick-m.lastPulse>=3&&m.lastState!=me.action){pulse(0xe0,Attack);m.lastPulse=tick;m.lastState=me.action;}
        }else if(m.move==AirHeavy||m.move==AirTravel){
            if(tick-m.started>64||me.armed){m.move=NoMove;}
            else if(ground(me.action)&&m.stage==0){pulse(4,Evade);m.stage=1;m.lastPulse=tick;}
            // Original 38950 checks the actual held-weapon state (+556E), not
            // the character class. Keep that downstream check authoritative.
            else if(me.action==0xc&&m.stage==1&&tick-m.lastPulse>=4){pulse(4,Evade);m.stage=2;m.lastPulse=tick;}
            else if(me.action==0xd&&m.stage>=1){pulse(m.move==AirHeavy?16:8,Attack);m.stage=3;m.lastPulse=tick;m.move=NoMove;}
        }
        if(out.decision){out.changed=out.commands!=original;return out;}
        // Defense observes only delayed visible attacks. Cooldowns plus bounded
        // variation intentionally leave real openings and never guarantee a block.
        if(ground(me.action)&&level&&d<reach*(foe.armed?1.9f:1.55f)&&foe.attacking&&ready(tick,m.defenseReady)){
            if(m.pending.move<MoveCount)update(slot,m.pending,false,me,foe);
            begin(m,Defend,cx,target,tick,me,foe);
            m.defenseReady=tick+tier_.defenseBase+(random(m)%std::max<uint32_t>(1,tier_.defenseJitter));m.guardUntil=tick+6+random(m)%5;m.guarding=false;
            // Weapons and rage are better dodged than blocked: the higher tiers hop more.
            const int dodge=(foe.armed||foe.raging)?tier_.dodgeBias:0;
            const int guardChance=std::max(45,std::min(90+tier_.guardBonus/2,80+tier_.guardBonus-dodge+(learned(cx,Defend)-learned(cx,Hop))/16));
            if(int(random(m)%100)>=guardChance&&!me.armed){begin(m,Hop,cx,target,tick,me,foe);pulse(4,Evade);m.guardUntil=tick;}
        }
        if(!ready(tick,m.guardUntil)){
            pulse(m.guarding?0x800:0x400,Guard);m.guarding=true;
        }else if(m.guarding&&tier_.punish&&foe.attacking&&level&&d<reach*1.9f&&tick-m.started<40){
            pulse(0x800,Guard);m.guardUntil=tick+2;   // hold the block through the whole swing
        }else if(m.guarding){pulse(0x1000,Release);m.guarding=false;
            // Counterattack: the swing was absorbed, has ended, and the attacker is still in reach.
            if(tier_.punish&&level&&d<reach*1.45f&&!foe.airborne&&!foe.attacking){m.punishUntil=tick+tier_.punishWindow;m.ready=tick;}}
        if(out.decision){out.changed=out.commands!=original;return out;}
        const bool punishing=tier_.punish&&(!ready(tick,m.punishUntil)||(vulnerable(foe.action)&&d<reach*1.4f));
        if((!ready(tick,m.ready)&&!punishing)||!ground(me.action)||!level||m.move==AirHeavy||m.move==AirTravel)return out;
        if(me.armed){
            if(d<reach*6&&!foe.airborne&&!foe.attacking){
                float chain=d<reach*2?35.f:-1000.f,throwScore=d>reach*1.4f&&me.clearLocalSpace?27.f:-1000.f;
                if(slot<4){const auto&c=stats_[slot][cx][WeaponChain];const auto&t=stats_[slot][cx][WeaponThrow];
                    chain+=c.utility/24.f+std::max(0,int(c.imitation))/24.f;throwScore+=t.utility/24.f+std::max(0,int(t.imitation))/24.f;}
                if(std::max(chain,throwScore)<-500)return out;
                const unsigned move=throwScore+float(random(m)%13)>chain?WeaponThrow:WeaponChain;
                if(m.pending.move<MoveCount)update(slot,m.pending,false,me,foe);
                // Original CPU routines 49B5E/49E2A/49EF1 also request 100000;
                // the unchanged weapon filter/state selector admits the throw.
                begin(m,move,cx,target,tick,me,foe);pulse(move==WeaponThrow?0x100000:0xe0,Attack);m.lastPulse=tick;m.ready=tick+24;
                out.changed=out.commands!=original;return out;
            }return out; // preserve original navigation/throw choices outside range
        }
        if(foe.airborne&&!foe.attacking&&d<reach*1.5f&&me.clearLocalSpace){
            pulse(0,Bait);float mag=std::sqrt(mx*mx+mz*mz);if(mag>.001f&&d>.001f){out.x=-(foe.x-me.x)*mag/d;out.z=-(foe.z-me.z)*mag/d;}
            out.changed=out.commands!=original||out.x!=mx||out.z!=mz;return out;
        }
        // Position on the far side of the chosen collision lane *before* a
        // legal grab. The original grab/throw mechanics determine the launch.
        // We do not create collisions, extend grab range, or force a direction.
        if(me.impactValue>0&&me.clearLocalSpace&&(foe.guarding||foe.taunting||(tier_.environmentOpen&&!foe.airborne&&me.impactValue>=foe.health*.1f))&&d<reach*3&&d>reach*.8f&&!foe.attacking){
            if(ready(tick,m.environmentReady)){m.environmentUntil=tick+24;m.environmentReady=tick+tier_.environmentCooldown;}
            float ix=me.impactX-foe.x,iz=me.impactZ-foe.z,n=std::sqrt(ix*ix+iz*iz);
            if(n>.001f){float sx=foe.x-ix/n*reach*1.05f-me.x,sz=foe.z-iz/n*reach*1.05f-me.z;
                float travel=std::sqrt(sx*sx+sz*sz),mag=std::sqrt(mx*mx+mz*mz);
                if(!ready(tick,m.environmentUntil)&&travel>reach*.6f&&mag>.001f){out.x=sx*mag/travel;out.z=sz*mag/travel;out.decision=Flank;out.changed=out.x!=mx||out.z!=mz;return out;}}
        }
        std::array<float,MoveCount> score{};score.fill(-1000);
        const bool opening=!foe.attacking&&!foe.airborne;
        if(d<reach*1.35f&&opening){score[Primary]=35;score[Secondary]=33;}
        if(d<reach*1.2f&&(foe.guarding||foe.taunting||foe.action==9)){score[Grab]=foe.guarding?88:foe.taunting?93:24;}
        if(d>reach*1.05f&&d<reach*3.8f&&me.clearLocalSpace){score[AirHeavy]=opening?46:12;score[AirTravel]=24;}
        if(cx==Retreating&&score[AirTravel]>-500)score[AirTravel]+=25;
        if((cx==Rushing&&me.health<foe.health*.65f)||me.approachingItem){if(score[AirTravel]>-500)score[AirTravel]+=35;}
        if(foe.approachingItem&&opening){if(score[AirHeavy]>-500)score[AirHeavy]+=24;if(score[Primary]>-500)score[Primary]+=12;}
        if(foe.raging&&!me.raging&&foe.health>12){score[AirTravel]=80;score[AirHeavy]-=65;score[Primary]-=60;score[Secondary]-=60;}
        if(me.rage>=100&&!me.raging&&d<reach*3&&opening)score[Rage]=65;
        bool safe= d>reach*2.8f&&vulnerable(foe.action)&&!foe.raging&&me.rage<95&&!seenMe.incomingProjectile;
        for(unsigned i=0;i<4;++i)if(i!=self&&world[i].active&&world[i].team!=me.team&&i!=target&&dist(me,world[i])<reach*3)safe=false;
        if(safe)score[Taunt]=55;
        if(me.impactValue>0){score[Grab]+=15;score[AirHeavy]+=8;}
        if(punishing&&d<reach*1.4f){   // counterattack / whiff punish: the fastest sure hit
            if(foe.guarding){if(score[Grab]>-500)score[Grab]+=40;else score[Grab]=70;}
            else{score[Primary]=std::max(score[Primary],35.f)+40;score[Secondary]=std::max(score[Secondary],33.f)+36;}}
        bool pressing=false;
        if(tier_.strategy){const float lead=me.health-foe.health;
            if(lead>20&&!punishing){   // ahead: stay safe, make the opponent come in
                if(score[Primary]>-500)score[Primary]-=8;if(score[Secondary]>-500)score[Secondary]-=8;if(score[AirTravel]>-500)score[AirTravel]+=10;}
            else if(lead< -20){        // behind: take the initiative
                pressing=true;if(score[Primary]>-500)score[Primary]+=8;if(score[Secondary]>-500)score[Secondary]+=6;if(score[AirHeavy]>-500)score[AirHeavy]+=8;if(score[Grab]>-500)score[Grab]+=6;}}
        // Weighted exploration, expert priors, learned outcomes and only
        // successful human examples. Bad imitation is never an automatic bonus.
        unsigned choice=MoveCount;float best=-999;
        for(unsigned i=0;i<MoveCount;++i){if(score[i]<-500)continue;
            const Stat empty{};const auto&s=slot<4?stats_[slot][cx][i]:empty;score[i]+=(s.utility/24.f+std::max(0,int(s.imitation))/24.f)*tier_.learnScale;
            score[i]+=float(random(m)%(2u*tier_.noise+1))-float(tier_.noise);if(m.lastChoice==i)score[i]-=9;
            if(score[i]>best){best=score[i];choice=i;}}
        if(choice==MoveCount)return out;
        if(m.pending.move<MoveCount)update(slot,m.pending,false,me,foe);
        begin(m,choice,cx,target,tick,me,foe);
        {const uint32_t base=pressing?tier_.readyBase*3u/4u:tier_.readyBase;m.ready=tick+base+random(m)%std::max<uint32_t>(1,tier_.readyJitter);}
        if(punishing&&(choice==Primary||choice==Secondary||choice==Grab)){++punishes_;m.punishUntil=tick;}
        if(pressing)++strategyTurns_;
        switch(choice){
            case Primary:pulse(16,Attack);break;case Secondary:pulse(8,Attack);break;
            case AirHeavy:case AirTravel:pulse(4,Evade);m.stage=1;m.lastPulse=tick;break;
            case Grab:pulse(0xc0003,Alternative);break;case Taunt:pulse(0x10000,Alternative);m.ready=tick+100;break;
            case Rage:pulse(0x8000,Alternative);break;default:break;
        }
        if(choice==AirTravel&&me.clearLocalSpace&&!me.approachingItem){float mag=std::sqrt(mx*mx+mz*mz);
            if(mag>.001f&&d>.001f){float sign=(foe.raging&&!me.raging)||(cx==Rushing&&me.health<foe.health*.65f)?-1:1;out.x=sign*(foe.x-me.x)*mag/d;out.z=sign*(foe.z-me.z)*mag/d;}}
        out.changed=out.commands!=original||out.x!=mx||out.z!=mz;return out;
    }
    bool Save(uint8_t*out,size_t size)const{
        if(!out||size!=ModelBytes)return false;std::memset(out,0,size);std::memcpy(out,"WEX1",4);out[4]=1;out[5]=4;out[6]=ContextCount;out[7]=MoveCount;
        size_t at=16;auto put=[&](uint16_t v){out[at++]=uint8_t(v);out[at++]=uint8_t(v>>8);};
        for(const auto&m:stats_)for(const auto&cx:m)for(const auto&s:cx){put(uint16_t(s.utility));put(uint16_t(s.imitation));put(s.trials);put(s.examples);}
        uint64_t h=1469598103934665603ull;for(size_t i=0;i<at;++i){h^=out[i];h*=1099511628211ull;}for(unsigned i=0;i<8;++i)out[at++]=uint8_t(h>>(i*8));return at==size;
    }
    bool Load(const uint8_t*in,size_t size){
        if(!in||size!=ModelBytes||std::memcmp(in,"WEX1",4)||in[4]!=1||in[5]!=4||in[6]!=ContextCount||in[7]!=MoveCount)return false;
        for(unsigned i=8;i<16;++i)if(in[i])return false;
        uint64_t h=1469598103934665603ull,expected=0;for(size_t i=0;i<size-8;++i){h^=in[i];h*=1099511628211ull;}for(unsigned i=0;i<8;++i)expected|=uint64_t(in[size-8+i])<<(i*8);if(h!=expected)return false;
        decltype(stats_) next{};size_t at=16;auto get=[&](){uint16_t v=in[at]|uint16_t(in[at+1])<<8;at+=2;return v;};
        for(auto&m:next)for(auto&cx:m)for(auto&s:cx){s.utility=int16_t(get());s.imitation=int16_t(get());s.trials=get();s.examples=get();if(std::abs(int(s.utility))>512||std::abs(int(s.imitation))>512||s.trials>4096||s.examples>4096)return false;}
        stats_=next;ResetRound(false);dirty_=false;return true;
    }
};
}
