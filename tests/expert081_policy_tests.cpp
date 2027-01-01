#include "../source/runtime/platform/adaptive_ai.h"
#include <cassert>
#include <cstdio>
#include <chrono>
using namespace tj::platform;
static std::array<FighterObservation,4> world(){
    std::array<FighterObservation,4> f{};f[0].active=f[0].cpu=f[1].active=true;
    f[0].team=1;f[1].team=0;f[0].radius=f[1].radius=.5f;
    f[0].action=f[1].action=9;f[1].humanSlot=0;f[1].x=1;return f;
}
static void observeExample(ExpertCombat&ai,unsigned tick,bool successful){
    auto f=world();f[1].action=3;f[1].attacking=true;f[1].attackClass=4;
    ai.Observe(tick,f);
    ai.RecordDamage(successful?1:0,successful?0:1,20,tick);
    for(unsigned i=1;i<=50;++i){if(i==3){f[1].action=9;f[1].attacking=false;}ai.Observe(tick+i,f);}
}
static std::array<unsigned,3> decisions(ExpertCombat ai){
    auto f=world();std::array<unsigned,3> counts{};ai.ResetRound();
    for(unsigned i=0;i<500;++i){auto q=ai.Decide(12+i*40,0,1,f[0],f,0,1,0);
        if(q.commands&16)++counts[0];if(q.commands&8)++counts[1];if(q.commands&2)++counts[2];}
    return counts;
}
static unsigned defenseDecisions(ExpertCombat ai){
    auto f=world();f[1].action=3;f[1].attacking=true;ai.ResetRound();unsigned guards=0;
    for(unsigned i=0;i<500;++i){ai.Observe(12+i*60,f);auto q=ai.Decide(12+i*60,0,1,f[0],f,0,1,0);guards+=(q.commands&0x400)!=0;}
    return guards;
}
int main(){
    std::setbuf(stdout,nullptr);ExpertCombat ai;
    for(unsigned i=0;i<30;++i)observeExample(ai,i*60,true);
    const int learned=ai.Learned(0,ExpertCombat::Open,ExpertCombat::Primary,true);assert(learned>200);
    const auto baselineChoices=decisions(ExpertCombat{}),trainedChoices=decisions(ai);
    assert(trainedChoices[0]>baselineChoices[0]+80);
    for(unsigned i=30;i<60;++i)observeExample(ai,i*60,false);
    const int changed=ai.Learned(0,ExpertCombat::Open,ExpertCombat::Primary,true);assert(changed< -200);
    const auto changedChoices=decisions(ai);assert(changedChoices[0]<trainedChoices[0]-80);
    std::printf("selected_primary_before=%u successful_imitation=%u after_punishment=%u of_500_choices\n",baselineChoices[0],trainedChoices[0],changedChoices[0]);
    std::printf("successful_imitation=%d changed_to_punished=%d\n",learned,changed);
    ExpertCombat defensive;auto df=world();df[0].attacking=true;df[0].action=3;df[1].action=0x11;df[1].guarding=true;
    for(unsigned t=0;t<1600;++t)defensive.Observe(t,df);
    defensive.Settle();const auto plainDefense=defenseDecisions(ExpertCombat{}),learnedDefense=defenseDecisions(defensive);
    assert(learnedDefense>plainDefense+15);
    std::printf("guard_choices_before=%u successful_defense_imitation=%u of_500\n",plainDefense,learnedDefense);
    // Rapid two-frame state changes are observed, rather than skipped by the
    // old six-frame trend sampler. No player button or queued input is supplied.
    ai.Reset();auto f=world();for(unsigned t=0;t<600;++t){f[1].action=t%6<2?0:t%6<4?1:2;ai.Observe(t,f);}
    assert(ai.EvidenceByMove()[ExpertCombat::Secondary].observed==300);
    ai.Reset();f=world();f[1].action=0x12;f[1].armed=false;ai.Observe(0,f);
    assert(ai.EvidenceByMove()[ExpertCombat::WeaponThrow].observed==1);
    ai.Reset();f=world();f[1].incomingProjectile=true;ai.Observe(0,f);
    f[1].incomingProjectile=false;f[1].action=0x13;f[1].armed=true;ai.Observe(1,f);
    f[1].action=9;ai.Observe(2,f);ai.Settle();
    assert(ai.EvidenceByMove()[ExpertCombat::Catch].observed==1&&ai.Learned(0,ExpertCombat::Weapon,ExpertCombat::Catch,true)>0);
    // State-aware double jump executor. Character class is not the game's
    // held-weapon restriction; the downstream original filter owns eligibility.
    ai.Reset();f=world();f[1].x=2;ai.Observe(0,f);
    TacticalResult q{};unsigned started=0;
    for(unsigned t=12;t<100;++t){q=ai.Decide(t,0,1,f[0],f,0,1,0);if(q.commands&4){started=t;break;}}
    assert(started);
    f[0].action=0xc;f[0].airborne=true;f[0].characterClass=2;
    q=ai.Decide(started+4,0,1,f[0],f,0,1,0);assert(q.commands&4);
    f[0].action=0xd;q=ai.Decide(started+5,0,1,f[0],f,0,1,0);assert(q.commands&(8|16));
    assert(IsAirAction(0x1c)&&IsAirAction(0x1d)&&IsAirAction(0x27)&&!IsAirAction(0x11)&&!IsAirAction(0x1e));
    ai.Reset();f=world();f[0].action=0;f[0].animationClock=3;
    q=ai.Decide(12,0,1,f[0],f,0,1,0);assert(!(q.commands&8));
    f[0].animationClock=4;q=ai.Decide(13,0,1,f[0],f,0,1,0);assert(q.commands&8);
    f[0].action=1;q=ai.Decide(16,0,1,f[0],f,0,1,0);assert(q.commands&8);
    ai.Reset();f=world();f[0].armed=true;f[0].action=0x1e;f[0].animationClock=8;
    q=ai.Decide(12,0,1,f[0],f,0,1,0);assert(!(q.commands&0xe0));
    f[0].animationClock=9;q=ai.Decide(13,0,1,f[0],f,0,1,0);assert(!(q.commands&0xe0));
    f[0].animationClock=9.125f;q=ai.Decide(14,0,1,f[0],f,0,1,0);assert((q.commands&0xe0)==0xe0);
    ai.Reset();f=world();f[0].armed=true;f[1].x=3;
    q=ai.Decide(12,0,1,f[0],f,0,1,0);assert(q.commands&0x100000);
    for(bool retreat:{false,true}){ai.Reset();f=world();
        for(unsigned tick=0;tick<600;++tick){f[1].x=retreat?1.2f+(tick%60)*.025f:3.f-(tick%60)*.025f;
            ai.Observe(tick,f);ai.Decide(tick,0,1,f[0],f,0,1,0);}
        bool reached=false;for(unsigned move=0;move<ExpertCombat::MoveCount;++move)reached|=ai.Learned(0,retreat?ExpertCombat::Retreating:ExpertCombat::Rushing,move)!=0;
        assert(reached);}
    // Expert baseline is immediately capable of punishing guard/taunt, building
    // rage only at a safe distance, and attempting defense against a projectile.
    unsigned grabs=0,taunts=0,rages=0,catches=0,guards=0,environment=0;
    for(unsigned scenario=0;scenario<6;++scenario){ai.Reset();f=world();
        if(scenario==0){f[1].guarding=true;f[1].action=0x11;}
        if(scenario==1){f[1].taunting=true;f[1].action=0x3a;}
        if(scenario==2){f[1].action=0x14;f[1].x=3.3f;}
        if(scenario==3){f[0].rage=100;}
        if(scenario==4){f[0].incomingProjectile=true;f[0].incomingFrames=16;}
        if(scenario==5){f[1].guarding=true;f[1].action=0x11;f[0].impactValue=3;f[0].impactX=1;f[0].impactZ=2;}
        for(unsigned t=12;t<180;++t){q=ai.Decide(t,0,1,f[0],f,0,1,0);
            grabs+=(q.commands&2)!=0;taunts+=(q.commands&0x10000)!=0;rages+=(q.commands&0x8000)!=0;
            catches+=scenario==4&&(q.commands&2)!=0;guards+=(q.commands&0xc00)!=0;environment+=q.decision==Flank;
            assert(std::fabs(q.x*q.x+q.z*q.z-1)<.00001f);
        }
    }
    assert(grabs&&taunts&&rages&&catches&&environment);
    ai.Reset();f=world();f[1].action=0x14;f[1].x=3.3f;f[0].incomingProjectile=true;f[0].incomingFrames=30;
    q=ai.Decide(12,0,1,f[0],f,0,1,0);assert(!(q.commands&0x10000));
    std::printf("expert_baseline grabs=%u taunts=%u rage=%u catch_attempts=%u environment_positions=%u\n",grabs,taunts,rages,catches,environment);
    // Signed utilities are persisted in a separate versioned sidecar. Every
    // byte is covered by the checksum; invalid input leaves the model intact.
    for(unsigned i=0;i<30;++i)observeExample(ai,4000+i*60,true);
    std::array<uint8_t,ExpertCombat::ModelBytes> bytes{};assert(ai.Save(bytes.data(),bytes.size()));
    ExpertCombat restored;assert(restored.Load(bytes.data(),bytes.size()));
    assert(restored.Learned(0,ExpertCombat::Open,ExpertCombat::Primary,true)==ai.Learned(0,ExpertCombat::Open,ExpertCombat::Primary,true));
    for(unsigned i=0;i<bytes.size();++i){auto broken=bytes;broken[i]^=1;assert(!restored.Load(broken.data(),broken.size()));}
    assert(!restored.Load(bytes.data(),bytes.size()-1));
    auto start=std::chrono::steady_clock::now();ai.Reset();f=world();
    for(unsigned tick=0;tick<1000000;++tick){f[1].action=tick%90<20?3:9;f[1].attacking=f[1].action==3;
        ai.Observe(tick,f);q=ai.Decide(tick,0,1,f[0],f,0,1,0);assert(std::isfinite(q.x)&&std::isfinite(q.z));}
    auto us=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
    std::printf("expert_1m_frames_us=%lld objectBytes=%zu sidecarBytes=%zu\n",(long long)us,sizeof(ExpertCombat),bytes.size());
    std::printf("{\"passed\":true,\"per_frame_observations\":600,\"expert_baseline\":true,\"successful_imitation_then_strategy_change\":true,\"sidecar_corruptions\":%u,\"stress_frames\":1000000,\"full_combat_balance_verified\":false,\"physical_switch_verified\":false}\n",(unsigned)bytes.size());
}
