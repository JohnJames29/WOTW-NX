// Native execution of the production feature bridge with a bounded guest-memory
// fixture. The supplied original Xbox executable is a PRIVATE test input.
#include "../source/engine/engine.h"
#include "../source/runtime/platform/profile_store.h"
#include "../source/runtime/platform/difficulty_rules.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <vector>
using namespace tj::engine;
namespace {
std::vector<uint8_t> memory(0x4000000);uint32_t nextAllocation=0x3000000;
constexpr uint32_t kHookBase=0xF1000000;
tj::platform::ProfileStore gProfiles;unsigned gDifficulty=1;bool gPs2Layout=false;int screen=20;
unsigned gSwapCount=0,gPlayableControllerSlots=4;bool gPairingSingleMode=false;
bool showControllerPairing(unsigned slots=4,unsigned humans=0){gPlayableControllerSlots=slots;return true;}
bool probeGuest(uint32_t va,void*p,size_t n){if(va>memory.size()||n>memory.size()-va)return false;std::memcpy(p,memory.data()+va,n);return true;}
bool guestWrite(uint32_t va,const void*p,size_t n){if(va>memory.size()||n>memory.size()-va)return false;std::memcpy(memory.data()+va,p,n);return true;}
uint32_t allocHeap(uint32_t n,uint32_t align=16){auto p=(nextAllocation+align-1)&~(align-1);nextAllocation=(p+n+15)&~15u;return nextAllocation<memory.size()?p:0;}
void EngineAddHostCodeRangeStub(uint32_t,uint32_t){}
#define EngineAddHostCodeRange EngineAddHostCodeRangeStub
bool patchPlatformHook(uint32_t va,uint32_t id,const char*){uint8_t b[5]={0xE9};uint32_t r=(kHookBase|id)-(va+5);std::memcpy(b+1,&r,4);return guestWrite(va,b,5);}
int featureScreen(){return screen;}
bool retCdecl(CpuState&s,uint32_t value){uint32_t ret;if(!probeGuest(s.r[ESP],&ret,4))return false;s.r[EAX]=value;s.r[ESP]+=4;s.eip=ret;return true;}
#include "../source/runtime/platform/feature_guest.inc"
// v0.90 tournament bridge lives in tournament_guest.inc (host overlay); neutral here.
static bool tourModeTransition(CpuState&,uint32_t,uint32_t){return false;}
static bool tourLaunchContinue(CpuState&){return false;}
static unsigned tourMatchDifficulty(unsigned level){return level;}
template<class T>void put(uint32_t a,T v){assert(guestWrite(a,&v,sizeof v));}
template<class T>T get(uint32_t a){return featureRead<T>(a);}
void readImage(const char* path){std::ifstream f(path,std::ios::binary);assert(f);f.read((char*)memory.data(),memory.size());assert(f.gcount()>0x180000);}
void tacticsTest(){
    tj::platform::TacticalAI a,b;std::array<tj::platform::FighterObservation,4> f{};
    f[0].active=true;f[0].cpu=true;f[0].team=1;f[1].active=true;f[1].team=0;f[1].x=1;f[0].radius=f[1].radius=.5f;
    unsigned defenses=0,counters=0,dodges=0;bool early=false;
    for(unsigned tick=0;tick<600;++tick){f[1].attacking=(tick%90)<45;f[1].action=(tick%90)<45?0:0x15;f[1].attackClass=f[1].attacking?1:0;
        a.Observe(tick,f);b.Observe(tick,f);auto x=a.Decide(tick,0,0,.5f,0),y=b.Decide(tick,0,0,.5f,0);
        assert(x.commands==y.commands&&x.x==y.x&&x.z==y.z); // same implementation for both advanced levels
        if(tick<12)early|=x.changed;defenses+=x.decision==1;counters+=x.decision==4;dodges+=x.decision==2;
        auto human=a.Decide(tick,1,0,.5f,0);assert(!human.changed);
    }
    assert(!early&&defenses>0&&counters>0&&dodges>0);
    tj::platform::TacticalAI flank;f[0].x=-3;f[0].z=0;f[1].x=0;f[1].attacking=false;f[2]=f[0];f[2].x=-1;
    for(unsigned t=0;t<=12;++t)flank.Observe(t,f);auto result=flank.Decide(12,0,0,1,0);
    assert(result.decision==5&&std::fabs(result.x*result.x+result.z*result.z-1)<1e-5f);
    std::printf("[test] delayed defenses=%u attackEventsIncludingReleases=%u dodges=%u sharedAi=1 noHumanInput=1\n",defenses,counters,dodges);
}
void adaptivePersistenceTest(){
    assert(gProfiles.Select(0));loadAdaptiveModel();
    std::array<tj::platform::FighterObservation,4> f{};
    f[0].active=f[0].cpu=f[1].active=true;f[0].team=1;f[1].humanSlot=0;
    f[0].radius=f[1].radius=.5f;f[1].x=1;f[0].action=f[1].action=0x15;
    auto train=[&](unsigned start,unsigned end){for(unsigned t=start;t<end;++t){f[1].attacking=t%60<20;f[1].action=f[1].attacking?0:0x15;f[1].attackClass=f[1].attacking?1:0;
        gTactics.Observe(t,f);gTactics.Decide(t,0,0,1,0,1);}};
    train(0,360);const auto first=gTactics.Describe(0).samples;assert(first>20&&saveAdaptiveModel()&&!gTactics.Dirty());
    const auto path=adaptivePath();assert(std::filesystem::file_size(path)==tj::platform::TacticalAI::ModelBytes);
    train(360,720);const auto second=gTactics.Describe(0).samples;assert(second>first&&saveAdaptiveModel());
    loadAdaptiveModel();assert(gTactics.Describe(0).samples==second);
    {std::ofstream broken(path,std::ios::binary);broken<<"truncated";}loadAdaptiveModel();assert(gTactics.Describe(0).samples==first);
    assert(gProfiles.Create(1,"Independent model")&&gProfiles.Select(1));loadAdaptiveModel();assert(!gTactics.Describe(0).samples);
    train(0,180);assert(saveAdaptiveModel());const auto other=adaptivePath();assert(other!=path);
    assert(gProfiles.Select(0));loadAdaptiveModel();assert(gTactics.Describe(0).samples==first);
    // An interrupted rename recovers the verified previous complete sidecar.
    std::filesystem::remove(path);loadAdaptiveModel();assert(gTactics.Describe(0).samples==first&&std::filesystem::exists(path));
    std::printf("[test] adaptiveProfileIsolation=1 originalSavesUntouched=1 checkedRecovery=1 sidecarBytes=%zu\n",tj::platform::TacticalAI::ModelBytes);
}
void expertPersistenceTest(){
    using AI=tj::platform::ExpertCombat;
    assert(gProfiles.Create(2,"Expert model")&&gProfiles.Select(2));loadAdaptiveModel();
    const auto progress=gProfiles.SaveDirectory(2)+"/untouched-progress-fixture";
    {std::ofstream f(progress,std::ios::binary);f<<"original progress";}
    auto train=[&](unsigned start,bool success){
        std::array<tj::platform::FighterObservation,4> f{};f[0].active=f[0].cpu=f[1].active=true;
        f[0].team=1;f[1].team=0;f[0].radius=f[1].radius=.5f;f[1].x=1;f[1].humanSlot=0;f[0].action=9;
        for(unsigned n=0;n<30;++n){const unsigned tick=start+n*60;f[1].action=3;gTactics.Expert().Observe(tick,f);
            gTactics.Expert().RecordDamage(success?1:0,success?0:1,20,tick);
            for(unsigned t=1;t<=50;++t){if(t==3)f[1].action=9;gTactics.Expert().Observe(tick+t,f);}}
    };
    train(0,true);assert(saveAdaptiveModel());const auto path=adaptivePath()+".expert";
    const auto good=gTactics.Expert().Learned(0,AI::Open,AI::Primary,true);assert(good>200);
    train(1800,false);assert(saveAdaptiveModel());assert(gTactics.Expert().Learned(0,AI::Open,AI::Primary,true)<-200);
    {std::ofstream broken(path,std::ios::binary);broken<<"interrupted";}
    loadAdaptiveModel();assert(gTactics.Expert().Learned(0,AI::Open,AI::Primary,true)==good);
    assert(gProfiles.Select(0));loadAdaptiveModel();assert(!gTactics.Expert().Learned(0,AI::Open,AI::Primary,true));
    assert(gProfiles.Select(2));loadAdaptiveModel();assert(gTactics.Expert().Learned(0,AI::Open,AI::Primary,true)==good);
    std::ifstream f(progress,std::ios::binary);std::string unchanged((std::istreambuf_iterator<char>(f)),{});assert(unchanged=="original progress");
    std::printf("[test] expertProfileIsolation=1 checkedPreviousRecovery=1 progressUntouched=1 sidecarBytes=%zu\n",AI::ModelBytes);
}
void expertObjectTest(){
    const uint32_t master=featureMaster(),world=0x2800000,descriptor=0x2900000;
    const auto previous=featureRead<uint32_t>(master+0x1C8EC);put(master+0x1C8EC,world);
    std::array<tj::platform::FighterObservation,4> f{};f[0].active=f[1].active=true;f[1].cpu=true;
    f[0].radius=f[1].radius=.5f;f[0].team=0;f[1].team=1;f[0].x=1;
    put(master+0x4E0+0x7080+0x5574,master+0x4E0);put<uint8_t>(descriptor+0x74,1);
    for(unsigned i=0;i<2;++i){const auto object=world+0x2068+i*0x1414;
        put(object+0x13F8,descriptor);put<uint8_t>(object+0x1408,3);put<uint8_t>(object+0x140B,0);put<uint8_t>(object+0x140E,0x63);
        put(object+0x13D0,2.5f+i*.5f);put(object+0x13D4,0.f);put(object+0x13D8,0.f);}
    gObjectTick=~0u;
    for(unsigned t=0;t<6;++t){f[1].impactValue=0;featureObserveObjects(t,f);}
    assert(f[1].impactValue>=2);
    // The same original owner/position schema distinguishes a thrown opponent
    // object from an unowned pickup. No future trajectory is provided.
    const uint32_t object=world+0x2068;
    put<uint8_t>(object+0x140E,0);put<uint8_t>(object+0x1409,0);put(object+0x13D0,4.8f);
    featureObserveObjects(6,f);f[1].incomingProjectile=false;f[1].incomingFrames=1e9f;
    put(object+0x13D0,4.6f);featureObserveObjects(7,f);
    assert(f[1].incomingProjectile&&f[1].incomingFrames>22&&f[1].incomingFrames<24);
    put<uint8_t>(object+0x140B,2);f[1].incomingProjectile=false;f[1].incomingFrames=1e9f;
    featureObserveObjects(8,f);assert(!f[1].incomingProjectile);
    put(master+0x1C8EC,previous);gObjectTick=~0u;gObservedObjects={};gObjectFighters={};
    std::puts("[test] originalObjectContactLanes=1 observedProjectileArrival=1 inactiveObjectRejected=1");
}
}
int main(int argc,char**argv){assert(argc==4);readImage(argv[1]);assert(installFeatureGuestBridge());
    assert(get<uint8_t>(0x27FA5)==2&&get<uint8_t>(0x27FAC)==2&&get<uint8_t>(0x28164)==0x15);
    const uint32_t master=0x2000000,stack=0x2F00000,anim=0x2E00000;put(0x15C470C,master);put<uint8_t>(master+0x1C8E4,4);
    CpuState s{};s.r[ESP]=stack;s.eflags=0x246;s.r[ESI]=anim;
    for(unsigned i=0;i<4;++i){uint32_t f=master+0x4E0+i*0x7080;put<uint8_t>(f+0x7023,1);put<uint8_t>(f+0x7024,1);put<uint8_t>(f+0x7074,i?1:0);put(f+0x559C,100.f);put(f+0x55A4,100.f);
        put<uint8_t>(f+0x5578,i);s.r[ESI]=f+0x5578;assert(featureEscape(s,H_HealthReset));}
    assert(gProfiles.Open(argv[2])&&gProfiles.Create(0,"Test")&&gProfiles.Select(0));assert(chooseDifficulty(4));gDifficulty=1;loadProfileDifficulty();assert(gDifficulty==4);
    assert(chooseDifficulty(3)&&gDifficultyPreview==3);assert(chooseDifficulty(4));
    {std::ofstream bad(difficultyPath(),std::ios::binary);bad<<"damaged";}loadProfileDifficulty();assert(gDifficulty==3);assert(chooseDifficulty(4));
    s.r[ESI]=master;assert(featureEscape(s,H_DifficultyMatchSync));assert(!gMatchReady&&gMatchDifficulty==4);
    applyFeatureHealth();assert(get<float>(master+0x4E0+0x559C)==100.f);
    assert(featureEscape(s,H_MatchBuilt));uint32_t human=master+0x4E0,cpu=human+0x7080;
    assert(get<float>(human+0x559C)==75&&get<float>(cpu+0x559C)==125);put(cpu+0x559C,62.5f);applyFeatureHealth();assert(get<float>(cpu+0x559C)==62.5f);
    // One scaling boundary covers verified attacker-owned combat callers only.
    for(auto caller:{0x3ACCAu})for(unsigned owner=0;owner<2;++owner){
        put(anim+0x834,owner?cpu:human);put(stack,caller);put(stack+4,20.f);s.r[ESI]=anim;s.r[ESP]=stack;s.r[ECX]=(owner?human:cpu)+0x5578;
        assert(featureEscape(s,H_CombatDamage));assert(get<float>(stack+4)==(owner?25:15));assert(s.eflags==0x246);
    }
    put(stack,0x41B75u);put(stack+4,20.f);assert(featureEscape(s,H_CombatDamage));assert(get<float>(stack+4)==20); // environment/status unchanged
    const uint32_t object=0x2D00000;put(stack+0x24,object);put<uint8_t>(object+0x1409,1);put<uint8_t>(object+0x140E,0);
    for(auto caller:{0x3F668u,0x3F688u}){put(stack,caller);put(stack+4,20.f);assert(featureEscape(s,H_CombatDamage));assert(get<float>(stack+4)==25);}
    put<uint8_t>(object+0x140E,0x63);put(stack+4,20.f);assert(featureEscape(s,H_CombatDamage));assert(get<float>(stack+4)==20);
    for(auto caller:{0x3C4AAu,0x3C4F4u,0x3C53Cu}){put(stack,caller);put(stack+4,20.f);assert(featureEscape(s,H_CombatDamage));assert(get<float>(stack+4)==20);}
    put<uint8_t>(object+0x140E,0);s.r[ECX]=human;s.r[ESI]=object;put(stack,0x34E9Fu);assert(featureEscape(s,H_StatusApply));assert(gBurnOrigin[0]==1);
    s.r[ECX]=human+0x5578;put(stack,0x41B75u);put(stack+4,20.f);assert(featureEscape(s,H_CombatDamage));assert(get<float>(stack+4)==25);
    s.r[ECX]=human;assert(featureEscape(s,H_StatusStep));s.r[ECX]=human+2*0x7080;put(stack,0x41C6Cu);assert(featureEscape(s,H_StatusApply));assert(gBurnOrigin[2]==1);
    put<uint8_t>(object+0x140E,0x63);s.r[ECX]=human;put(stack,0x34E9Fu);assert(featureEscape(s,H_StatusApply));assert(gBurnOrigin[0]==-1);
    s.r[ECX]=human+0x5578;
    for(auto row:{std::pair<uint32_t,uint32_t>{0x3FFBC,0x35067},{0x4001F,0x34E70}}){
        put<uint8_t>(object+0x140E,0);put(stack,row.first);put(stack+0x10,row.second);put(stack+0xC,object);put(stack+4,20.f);
        assert(featureEscape(s,H_CombatDamage));assert(get<float>(stack+4)==25);
        put(stack+0x10,0u);put(stack+4,20.f);assert(featureEscape(s,H_CombatDamage));assert(get<float>(stack+4)==20);
    }
    s.r[EDI]=object;put(object+0x7048,cpu);put(stack,0x40A7Du);put(stack+4,20.f);assert(featureEscape(s,H_CombatDamage));assert(get<float>(stack+4)==25);
    put(stack,0x3ACCAu);put(stack+4,20.f);for(unsigned i=0;i<4;++i)put<uint8_t>(human+i*0x7080+0x7074,0);
    assert(featureEscape(s,H_CombatDamage));assert(get<float>(stack+4)==20); // ordinary PvP
    for(unsigned i=1;i<4;++i)put<uint8_t>(human+i*0x7080+0x7074,1);
    put(stack,0x12345678u);s.r[ESP]=stack;assert(featureEscape(s,H_HealthHud));assert(get<float>(human+0x559C)==100&&get<float>(cpu+0x559C)==50);
    assert(featureEscape(s,H_HealthHudReturn));assert(s.eip==0x12345678&&get<float>(human+0x559C)==75&&get<float>(cpu+0x559C)==62.5f);
    put<uint8_t>(0x114C18,0);put<uint16_t>(stack+4,0x9C);s.r[ESP]=stack;assert(featureEscape(s,H_FeatureText));assert(s.r[EAX]==gFeatureStrings);
    gPs2Layout=true;s.r[ESP]=stack;assert(featureEscape(s,H_FeatureText));assert(s.r[EAX]==gFeatureStrings+32);gPs2Layout=false;
    gDifficulty=3;put<uint16_t>(stack+4,0xE3);s.r[ESP]=stack;assert(featureEscape(s,H_FeatureText));assert(s.r[EAX]==gFeatureStrings+64);
    gDifficulty=4;put<uint16_t>(stack+4,0xE4);s.r[ESP]=stack;assert(featureEscape(s,H_FeatureText));assert(s.r[EAX]==gFeatureStrings+96);
    // The original settings byte remains in its validated 0..2 range.
    s.r[ESI]=0x2C00000;unsigned transitions=0;
    for(unsigned level=0;level<5;++level){gDifficulty=level;put<uint8_t>(0x16A269,(uint8_t)std::min(level,2u));assert(featureEscape(s,H_DifficultyInit));
        assert(gDifficultyPreview==level&&get<uint8_t>(s.r[ESI]+0x228)==std::min(level,2u));
        assert(featureEscape(s,H_DifficultyCommit));assert(get<uint8_t>(0x16A269)==std::min(level,2u));}
    for(unsigned level=0;level<5;++level)for(int dir:{-1,1}){gDifficulty=level;put<uint8_t>(0x16A269,(uint8_t)std::min(level,2u));assert(featureEscape(s,H_DifficultyInit));s.r[EBX]=(uint32_t)dir;
        for(unsigned n=0;n<1000;++n){assert(featureEscape(s,H_DifficultyNavigate));assert(featureEscape(s,H_DifficultyLabel));
            const unsigned want=(level+(dir>0?n+1:5000-n-1))%5;assert(gDifficultyPreview==want);
            assert(get<uint8_t>(s.r[ESI]+0x228)==std::min(want,2u));
            assert(get<uint8_t>(s.r[ESI]+0x224)==(want<3?0x45+want:0xE3+want-3));++transitions;}}
    // A stale receiver is rejected before writing through it.
    auto live=s.r[ESI];s.r[ESI]=0xFFFFFFFFu;assert(!featureEscape(s,H_DifficultyLabel));s.r[ESI]=live;
    gDifficultyPreferenceLoaded=false;gDifficulty=1;put<uint8_t>(0x16A269,255);assert(featureEscape(s,H_DifficultyInit));assert(gDifficulty==2&&get<uint8_t>(0x16A269)==2);
    for(unsigned level=0;level<3;++level){assert(chooseDifficulty(level));put<uint8_t>(0x16A269,2);loadProfileDifficulty();
        assert(featureEscape(s,H_DifficultyInit));assert(gDifficulty==level&&get<uint8_t>(0x16A269)==level);}
    for(unsigned repeat=0;repeat<30;++repeat)for(unsigned level=0;level<5;++level){
        gDifficulty=level;put<uint8_t>(0x16A269,(uint8_t)std::min(level,2u));s.r[ESI]=master;assert(featureEscape(s,H_DifficultyMatchSync));assert(gMatchDifficulty==level);
        for(unsigned i=0;i<4;++i){const auto f=human+i*0x7080;put(f+0x559C,100.f);put(f+0x55A4,100.f);s.r[ESI]=f+0x5578;assert(featureEscape(s,H_HealthReset));}
        assert(!gMatchReady);s.r[ESI]=master;assert(featureEscape(s,H_MatchBuilt));
        const float wantHuman=level==4?75:100,wantCpu=level==4?125:100;
        assert(get<float>(human+0x559C)==wantHuman&&get<float>(cpu+0x559C)==wantCpu);
        for(int n=0;n<10;++n)applyFeatureHealth();assert(get<float>(cpu+0x559C)==wantCpu);
    }
    s.r[EAX]=2;s.r[ESP]=stack;assert(featureEscape(s,H_FeatureColor));assert(s.eip==0x165EF);
    assert(get<uint32_t>(stack+0x34)==255&&get<uint32_t>(stack+0x38)==36&&get<uint32_t>(stack+0x3C)==24);
    for(auto id:{0x2Eu,0x9Cu})for(bool ps:{false,true}){gPs2Layout=ps;put<uint16_t>(stack+4,(uint16_t)id);s.r[ESP]=stack;assert(featureEscape(s,H_FeatureText));
        assert(!std::strcmp((char*)memory.data()+s.r[EAX],ps?"PRESS + BUTTON":"PRESS A"));}
    std::printf("[test] safeMenuTransitions=%u repeatedMatchSetups=150 redValueOnly=1 bothTitleIds=1\n",transitions);
    // A failed preference write must not terminate the original guest menu.
    const auto blocked=difficultyPath()+".pending";std::filesystem::create_directory(blocked);
    gDifficulty=3;s.r[ESI]=live;assert(featureEscape(s,H_DifficultyInit));s.r[EBX]=1;assert(featureEscape(s,H_DifficultyNavigate));
    assert(featureEscape(s,H_DifficultyCommit)&&gDifficulty==4&&get<uint8_t>(0x16A269)==2);std::filesystem::remove(blocked);
    tacticsTest();adaptivePersistenceTest();expertPersistenceTest();expertObjectTest();
    std::printf("TRAMPOLINES text=%u regen75=%u regen125=%u pickup75=%u pickup125=%u\n",gFeatureTrampoline[0],gFeatureTrampoline[20],gFeatureTrampoline[21],gFeatureTrampoline[22],gFeatureTrampoline[23]);
    std::printf("BRIDGE_MAP {\"strings\":%u,\"trampolines\":[",gFeatureStrings);for(unsigned i=0;i<32;++i)std::printf("%s%u",i?",":"",gFeatureTrampoline[i]);std::printf("]}\n");
    // Dump only the independently allocated trampolines (private test output).
    std::ofstream out(argv[3],std::ios::binary);out.write((char*)memory.data()+0x3000000,nextAllocation-0x3000000);out.close();
    std::printf("{\"passed\":true,\"healthNoStack\":true,\"damageCpu\":25,\"damageHuman\":15,\"pvpUnchanged\":true,\"hudRestored\":true,\"saveDifficultyMax\":2,\"hardwareTested\":false}\n");
    return 0;
}
