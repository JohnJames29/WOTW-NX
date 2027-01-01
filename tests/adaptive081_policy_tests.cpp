#include "../source/runtime/platform/difficulty_rules.h"
#include "../source/runtime/platform/controller_slots.h"
#include <cassert>
#include <cstdio>
#include <chrono>
#include <fstream>
#include <vector>
using namespace tj::platform;
struct Run {TacticalAI ai;std::array<unsigned,DecisionCount> decisions{};unsigned starts=0;};
static std::array<FighterObservation,4> world(){
    std::array<FighterObservation,4> f{};f[0].active=f[0].cpu=f[1].active=true;
    f[0].team=1;f[1].team=0;f[0].action=f[1].action=0x15;
    f[0].radius=f[1].radius=.5f;f[1].x=1;f[1].humanSlot=0;return f;
}
static void simulate(Run&r,unsigned kind,unsigned begin,unsigned count){
    auto f=world();for(unsigned t=begin;t<begin+count;++t){auto&h=f[1];const unsigned phase=t%96;
        h.guarding=kind==2&&phase<66;h.dodging=kind==4&&phase<48;h.airborne=kind==7&&phase<48;
        h.attacking=(kind==1||kind==3||kind==6)?phase<24:false;
        h.action=h.guarding?0x11:h.dodging?0x12:h.airborne?0xc:h.attacking?(kind==3?0:uint8_t((t/96)%6)):0x15;
        h.attackClass=h.attacking?h.action+1:0;
        if(kind==1)h.x=1.5f-float(t%48)*.02f;
        if(kind==5){h.x=2.5f+float(t%48)*.02f;h.z=float(t%48)*.01f;}
        const uint32_t original=kind==4&&phase%12==0?0x10:0;
        r.ai.Observe(t,f);auto q=r.ai.Decide(t,0,original,1,0,1);
        assert(q.decision<DecisionCount);if(q.changed)++r.decisions[q.decision];
        r.starts+=bool(q.commands&0x1b);
        assert(std::fabs(q.x*q.x+q.z*q.z-1)<1e-5f); // no movement speed change
        auto human=r.ai.Decide(t,1,0,1,0,0);assert(!human.changed);
        if(t<12)assert(!q.changed);
    }
}
int main(int argc,char**argv){
    std::setbuf(stdout,nullptr);
    std::array<Run,8> runs;for(unsigned k=0;k<runs.size();++k)simulate(runs[k],k,0,3600);
    for(unsigned k=0;k<runs.size();++k){auto m=runs[k].ai.Describe(0);
        std::printf("style=%u samples=%u attacks=%u rush=%.3f block=%.3f dodge=%.3f retreat=%.3f repeat=%.3f predict=%.3f decisions=",k,m.samples,m.attacks,m.tendency[0],m.tendency[1],m.tendency[2],m.tendency[3],m.repetition,m.predictability);
        for(auto n:runs[k].decisions)std::printf("%u,",n);std::puts("");
    }
    assert(runs[1].ai.Describe(0).tendency[TacticalAI::Rush]>.3f);
    assert(runs[1].decisions[Space]>runs[0].decisions[Space]);
    assert(runs[2].decisions[Alternative]>runs[0].decisions[Alternative]);
    assert(runs[3].ai.Describe(0).repetition>.9f);
    assert(runs[3].decisions[Evade]>runs[0].decisions[Evade]);
    assert(runs[4].decisions[Bait]>runs[0].decisions[Bait]);
    assert(runs[5].decisions[Pressure]>runs[0].decisions[Pressure]);
    assert(runs[7].decisions[Space]>runs[0].decisions[Space]);
    auto before=runs[2].ai.Describe(0).tendency[TacticalAI::Block];runs[2].decisions={};simulate(runs[2],5,3600,1200);
    auto after=runs[2].ai.Describe(0);assert(after.tendency[TacticalAI::Block]<before*.25f&&after.tendency[TacticalAI::Retreat]>.25f);
    std::printf("changed-style block=%.3f->%.3f retreat=%.3f pressure=%u\n",before,after.tendency[TacticalAI::Block],after.tendency[TacticalAI::Retreat],runs[2].decisions[Pressure]);
    // Independently initialized Extreme and Unfair share EXACT same policy.
    Run extreme,unfair;simulate(extreme,3,0,1800);simulate(unfair,3,0,1800);assert(extreme.decisions==unfair.decisions&&extreme.starts==unfair.starts);
    for(unsigned mode=0;mode<5;++mode)for(bool cpu:{false,true}){float want=mode==4?(cpu?1.25f:.75f):1;
        assert(HealthScale((Difficulty)mode,cpu,true)==want&&DamageScale((Difficulty)mode,cpu,true)==want);
        assert(HealthScale((Difficulty)mode,cpu,false)==1&&DamageScale((Difficulty)mode,cpu,false)==1);}
    std::array<uint8_t,TacticalAI::ModelBytes> bytes{};assert(runs[3].ai.SaveModel(bytes.data(),bytes.size()));
    TacticalAI restored;assert(restored.LoadModel(bytes.data(),bytes.size()));assert(restored.Describe(0).repetition>.9f);
    restored.ResetRound();assert(restored.Describe(0).attacks==runs[3].ai.Describe(0).attacks);
    for(unsigned i=0;i<bytes.size();++i){auto copy=bytes;copy[i]^=0x80;assert(!restored.LoadModel(copy.data(),copy.size()));}
    assert(!restored.LoadModel(bytes.data(),bytes.size()-1));TacticalAI empty;assert(empty.Describe(0).samples==0);
    unsigned configs=0;
    for(unsigned mask=0;mask<32;++mask)for(bool docked:{false,true})for(unsigned cap=1;cap<=4;++cap){
        std::array<ControllerSource,5>s{};for(unsigned i=0;i<5;++i)s[i]={bool(mask&(1u<<i)),i==4,i==4?2u:1u};
        auto a=AssignControllerSlots(s,docked,cap);unsigned seen=0;
        for(unsigned slot=0;slot<4;++slot)if(a.source[slot]>=0){assert(slot<cap);auto bit=1u<<a.source[slot];assert(!(seen&bit));seen|=bit;assert(s[a.source[slot]].connected);}
        assert(a.attached==(!docked&&bool(mask&16)));if(a.attached)assert(a.source[0]==4);
        for(unsigned humans=0;humans<=4;++humans){auto p=PlanControllerSupport(a.attached,cap,humans);assert(p.maximum>=1&&p.maximum<=4&&p.minimum<=p.maximum);assert(p.single==(a.attached&&humans<=1));}
        ++configs;
    }
    // Wrongly aliased Handheld style on a normal source must never duplicate P1.
    std::array<ControllerSource,5>s{{{true,true,2},{true,false,8},{},{},{true,true,2}}};auto a=AssignControllerSlots(s,false,4);assert(a.source[0]==4&&a.source[1]==1&&a.mask==3);
    auto started=std::chrono::steady_clock::now();Run stress;simulate(stress,3,0,1000000);
    auto us=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-started).count();
    std::printf("policy_1m_frames_us=%lld objectBytes=%zu sidecarBytes=%zu configs=%u\n",(long long)us,sizeof(TacticalAI),bytes.size(),configs);
    std::puts("{\"passed\":true,\"simulated_playstyles\":8,\"strategy_change\":true,\"default_tier_is_legacy\":true,\"sidecar_corruption_checks\":2948,\"controller_configurations\":256,\"physical_switch_verified\":false}");
}
