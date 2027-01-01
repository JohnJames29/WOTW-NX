// Included by main.cpp inside its platform namespace. All addresses and displaced
// instruction boundaries were checked against the supported original Xbox XBE.
// Guest executable bytes are changed only in RAM; the installed XBE/save format
// stays compatible with v0.80.0. Unknown signatures stop installation of the bridge.
enum FeatureHook : uint32_t { H_FeatureText=80,H_DifficultyInit,H_DifficultyHard,H_DifficultyCommit,
    H_TacticalAI,H_HealthReset,H_CombatDamage,H_HealthRegen,H_HealthHud,H_HealthHudReturn,H_FighterStep,H_DifficultyMatchSync=93,H_HealthPickup,H_HealthInvulnerable,H_StatusStep,H_StatusApply,
    H_DifficultyNavigate=98,H_DifficultyLabel=99,H_FeatureColor=104,H_MatchBuilt=105,H_ModeTransition=106,
    H_ChallengeEntry=107,H_TransitionAudit=108,H_DamageReturn=109,H_TourLaunch=110,
    H_TourKO=111,H_TourPerfect=112,H_TourTimeUp=113,H_TourRoundEnd=114,H_FeSound=115,H_TourSoundReturn=116,H_ChallengeWon=117,H_PurrfectCheck=118,H_FlaskDevolve=119,H_BeesCalled=120,H_FastFinishInput=121 };
// v0.91 tournament bridge (tournament_guest.inc)
static bool tourModeTransition(CpuState&s,uint32_t fe,uint32_t old);
static bool tourLaunchContinue(CpuState&s);
static unsigned tourMatchDifficulty(unsigned level);
static bool tourSkipModePairing();
static bool tourOverrideString(unsigned index,uint32_t& out);
static void tourRoundKO(unsigned team);
static void tourRoundPerfect(unsigned team);
static void tourRoundTimeUp(unsigned winner);
static void tourRoundEnd();
static bool tourSoundReturn(CpuState&s);
// v0.93 achievements (achievements.inc)
static void achievementsLoadProfile();static void achChallengeEntry();static void achChallengeWon(unsigned character);
static void achPurrfect(unsigned team);static void achMatchBuilt(unsigned difficulty);
static void achRoundKO(unsigned team);static void achRoundTimeUp(unsigned team);static void achFlask(uint32_t object);
// v0.95: one original damage call as the achievements see it: the call site, who dealt it,
// the hit class (achievements.inc AchHit), the item (descriptor +0x7D kind of the held or
// thrown object, -1 none), the effect index the original selected (table 0x1740A0) and,
// for strikes, the strike column (+0x928: combo position 0..2, 3/4 heavy).
struct AchDmg{uint32_t caller=0,object=0;int attacker=-1,victim=-1;unsigned kind=255;int item=-1,effect=-1,column=-1;float amount=0;bool blast=false;};
static void achDamage(const AchDmg&d);
static void achBeesCalled(uint32_t carrier);
static void achTestAssist(const AchDmg&d);
static void achDiagDamage(const CpuState&s,uint32_t caller,int attacker,int victim,float amount);
static void achStatusApplied(const CpuState&s,uint32_t caller,int victim,int origin);
static bool achOpenPage();static uint32_t achOptionsLabel();
static uint32_t gAchStrings=0;   // guest buffer: the OPTIONS row "ACHIEVEMENTS:n/55"
static uint32_t gTourStrings=0; // guest buffer for tournament prompt strings
static uint32_t gLastFeSwap=0;  // last swap on which the original front-end loop ran (perf_session.inc)
static uint32_t gFeatureTrampoline[48]{},gFeatureStrings=0,gDifficultyUi=0;
// Host-owned preview never enters original arrays/tables that only accept 0..2.
static unsigned gDifficultyPreview=1,gMatchDifficulty=1;
// A checked per-profile preference is authoritative even for Easy/Medium/Hard.
// Without one, adopt the original save's 0..2 value for v0.80 migration.
static bool gDifficultyPreferenceLoaded=false;
static bool gDifficultyEditing=false,gMatchReady=false,gMatchBuilding=false;
static bool gModePairingActive=false;
static uint64_t gMatchEpoch=0;
static tj::platform::TacticalAI gTactics;
struct FeatureFighter {float maxHealth=100;bool pending=false;};
static FeatureFighter gFeatureFighters[4];
static uint64_t gTacticDecisions[tj::platform::DecisionCount]{},gScaledHits=0,gRoundResets=0;
static uint32_t gModelLogFrame=0;
struct ObservedObject {float x=0,y=0,z=0,radius=0;uint8_t owner=255,type=0;bool visible=false;};
static std::array<ObservedObject,50> gObservedObjects{};static uint32_t gObjectTick=~0u;
static std::array<tj::platform::FighterObservation,4> gObjectFighters{};
static void featureObserveObjects(uint32_t tick,std::array<tj::platform::FighterObservation,4>&fighters);
static int gBurnOrigin[4]={-1,-1,-1,-1},gStatusUpdateSource=-1;
struct HudFeatureState {uint32_t ret=0;std::array<uint32_t,4> fighter{};float hp[4]{},trail[4]{};};
static std::vector<HudFeatureState> gFeatureHudStack;
struct CombatReturn {uint32_t ret=0,victim=0,tick=0;int attacker=-1;float before=0;};
// The guest health routine is nonrecursive today; keep a bounded stack for
// nested host escapes and never allocate during a combat hit.
static std::array<CombatReturn,8> gCombatReturns{};static unsigned gCombatDepth=0;
static std::string difficultyPath(){auto root=gProfiles.SaveDirectory(gProfiles.Active());return root.substr(0,root.size()-7)+"/difficulty.dat";}
static std::string adaptivePath(){auto root=gProfiles.SaveDirectory(gProfiles.Active());return root.substr(0,root.size()-7)+"/ai_model.dat";}
static bool saveAdaptiveModel(){
    gTactics.Expert().Settle();
    if(!gTactics.Dirty()||gProfiles.Active()<0)return true;
    std::array<uint8_t,tj::platform::TacticalAI::ModelBytes> bytes{};
    std::array<uint8_t,tj::platform::ExpertCombat::ModelBytes> expert{};
    const bool ok=gTactics.SaveModel(bytes.data(),bytes.size())&&tj::platform::AtomicWriteFile(adaptivePath(),bytes.data(),bytes.size())&&
        gTactics.Expert().Save(expert.data(),expert.size())&&tj::platform::AtomicWriteFile(adaptivePath()+".expert",expert.data(),expert.size());
    if(ok)gTactics.MarkSaved();
    std::printf("[adaptive-save] profile=%d bytes=%u persisted=%u\n",gProfiles.Active()+1,(unsigned)bytes.size(),ok);return ok;
}
static void loadAdaptiveModel(){
    gTactics.Reset();gModelLogFrame=gSwapCount;if(gProfiles.Active()<0)return;
    auto path=adaptivePath();tj::platform::RecoverAtomicFile(path);bool loaded=false;
    for(const auto&p:{path,path+".previous"}){
        std::array<uint8_t,tj::platform::TacticalAI::ModelBytes> bytes{};FILE*f=std::fopen(p.c_str(),"rb");if(!f)continue;
        const size_t n=std::fread(bytes.data(),1,bytes.size(),f);const int extra=std::fgetc(f);const bool clean=std::ferror(f)==0;std::fclose(f);
        if(clean&&n==bytes.size()&&extra==EOF&&gTactics.LoadModel(bytes.data(),bytes.size())){loaded=true;break;}
    }
    std::printf("[adaptive-load] profile=%d checked=%u invalidOrAbsentUsesFreshModel=1\n",gProfiles.Active()+1,loaded);
    const auto expertPath=path+".expert";tj::platform::RecoverAtomicFile(expertPath);bool expertLoaded=false;
    for(const auto&p:{expertPath,expertPath+".previous"}){
        std::array<uint8_t,tj::platform::ExpertCombat::ModelBytes> bytes{};FILE*f=std::fopen(p.c_str(),"rb");if(!f)continue;
        const size_t n=std::fread(bytes.data(),1,bytes.size(),f);const int extra=std::fgetc(f);const bool clean=std::ferror(f)==0;std::fclose(f);
        if(clean&&n==bytes.size()&&extra==EOF&&gTactics.Expert().Load(bytes.data(),bytes.size())){expertLoaded=true;break;}
    }
    std::printf("[expert-load] profile=%d checked=%u bytes=%u existingProgressUntouched=1\n",gProfiles.Active()+1,expertLoaded,(unsigned)tj::platform::ExpertCombat::ModelBytes);
}
static bool readDifficultyPreference(const std::string& path,unsigned& level){
    uint8_t b[8]{};FILE*f=std::fopen(path.c_str(),"rb");if(!f)return false;
    const size_t n=std::fread(b,1,8,f);const int extra=std::fgetc(f);const bool clean=std::ferror(f)==0;std::fclose(f);
    if(!clean||n!=8||extra!=EOF||std::memcmp(b,"WDF1",4)||b[4]>4||b[5]!=(uint8_t)(b[4]^0xA5)||b[6]||b[7])return false;
    level=b[4];return true;
}
static void loadProfileDifficulty(){
    gDifficulty=1;gDifficultyPreferenceLoaded=false;if(gProfiles.Active()<0)return;
    auto path=difficultyPath();tj::platform::RecoverAtomicFile(path);
    gDifficultyPreferenceLoaded=readDifficultyPreference(path,gDifficulty);
    if(!gDifficultyPreferenceLoaded&&readDifficultyPreference(path+".previous",gDifficulty)){
        gDifficultyPreferenceLoaded=true;
        std::printf("[difficulty] recovered previous checked preference; original files preserved\n");
    }
}
static bool chooseDifficulty(unsigned level){
    if(level>4||gProfiles.Active()<0)return false;
    uint8_t b[8]={'W','D','F','1',(uint8_t)level,(uint8_t)(level^0xA5),0,0};
    const bool saved=tj::platform::AtomicWriteFile(difficultyPath(),b,sizeof b);
    gDifficulty=level;gDifficultyPreview=level;gDifficultyPreferenceLoaded=true;
    const uint8_t original=(uint8_t)std::min(level,2u);guestWrite(0x16A269,&original,1);
    std::printf("[difficulty] selected=%s originalSaveValue=%u ai=%s statistics=%s persisted=%u\n",tj::platform::DifficultyName(level),original,level==4?"unfair":level==3?"extreme":"original",level==4?"cpu125-human75":"unchanged",saved);return saved;
}
template<class T> static T featureRead(uint32_t va,T fallback={}){T value;return probeGuest(va,&value,sizeof value)?value:fallback;}
static uint32_t featureMaster(){return featureRead<uint32_t>(0x15C470C);}
static void featureObserveObjects(uint32_t tick,std::array<tj::platform::FighterObservation,4>&fighters){
    if(gObjectTick==tick)return;
    const uint32_t world=featureRead<uint32_t>(featureMaster()+0x1C8EC);std::array<ObservedObject,50> objects{};
    // Original searches 34150/34260 use exactly fifty objects, stride 1414,
    // descriptor 13F8, position 13D0, class 1408, lifecycle 140B. Only original
    // pickup/contact types 3/6 are interpreted; no guessed static wall layout.
    for(unsigned i=0;world&&i<objects.size();++i){const uint64_t address=uint64_t(world)+0x2068+i*0x1414;
        if(address+0x1414>0x100000000ull)break;const auto a=uint32_t(address);auto&o=objects[i];
        o.type=featureRead<uint8_t>(a+0x1408);const auto state=featureRead<uint8_t>(a+0x140B,255);
        if((o.type!=3&&o.type!=6)||state==2||state==3||state==255)continue;
        const uint32_t descriptor=featureRead<uint32_t>(a+0x13F8);if(!descriptor)continue;
        o.radius=featureRead<uint8_t>(descriptor+0x74);o.x=featureRead<float>(a+0x13D0);o.y=featureRead<float>(a+0x13D4);o.z=featureRead<float>(a+0x13D8);
        o.owner=featureRead<uint8_t>(a+0x140E,0x63)==0x63?255:featureRead<uint8_t>(a+0x1409,255);
        o.visible=std::isfinite(o.x)&&std::isfinite(o.y)&&std::isfinite(o.z)&&o.radius>0;
    }
    for(unsigned f=0;f<4;++f){auto&me=fighters[f];if(!me.active)continue;
        if(tick-gObjectTick==1&&(tick%6)&&gObjectFighters[f].active){me.impactValue=gObjectFighters[f].impactValue;me.impactX=gObjectFighters[f].impactX;me.impactZ=gObjectFighters[f].impactZ;}
        // Use only the original selected opponent and locally visible objects.
        const uint32_t a=featureMaster()+0x4E0+f*0x7080;uint32_t target=featureRead<uint32_t>(featureRead<uint32_t>(a+0x584+0x64));
        if(!target)target=featureRead<uint32_t>(a+0x5574);if(!target)target=featureRead<uint32_t>(a+0x7038);
        const uint32_t first=featureMaster()+0x4E0;unsigned targetIndex=target>=first&&(target-first)%0x7080==0?(target-first)/0x7080:4;
        for(unsigned i=0;i<objects.size();++i){const auto&o=objects[i];if(!o.visible||std::fabs(o.y-me.y)>me.radius*3)continue;
            const float dx=o.x-me.x,dz=o.z-me.z,d2=dx*dx+dz*dz;if(d2>me.radius*me.radius*400)continue;
            if(o.owner==255&&d2<me.radius*me.radius*36&&tick-gObjectTick==1&&gObjectFighters[f].active){
                const float vx=me.x-gObjectFighters[f].x,vz=me.z-gObjectFighters[f].z;
                if(vx*dx+vz*dz>me.radius*.01f)me.approachingItem=true;
            }
            if(targetIndex<4&&o.owner==255&&o.type==3&&(i%6)==(tick%6)){const auto&foe=fighters[targetIndex];float ix=o.x-foe.x,iz=o.z-foe.z,n=std::sqrt(ix*ix+iz*iz),reach=me.radius+foe.radius;
                if(n>reach*.4f&&n<reach*4){float score=1;
                    for(const auto&other:objects)if(other.visible&&other.type==3&&other.owner==255){float tx=other.x-foe.x,tz=other.z-foe.z,along=(tx*ix+tz*iz)/n,cross=std::fabs(tx*iz-tz*ix)/n;
                        if(along>0&&along<reach*4&&cross<other.radius+foe.radius)score+=1;}
                    if(score>me.impactValue){me.impactValue=score;me.impactX=o.x;me.impactZ=o.z;}}
            }
            const auto&old=gObservedObjects[i];if(tick-gObjectTick!=1||!old.visible||o.owner>=4||fighters[o.owner].team==me.team)continue;
            const float vx=o.x-old.x,vz=o.z-old.z,speed=vx*vx+vz*vz;if(speed<.0001f)continue;
            const float arrival=-(dx*vx+dz*vz)/speed;
            if(arrival<0||arrival>40)continue;float ex=dx+vx*arrival,ez=dz+vz*arrival;
            if(ex*ex+ez*ez<(me.radius+o.radius)*(me.radius+o.radius)&&arrival<me.incomingFrames){me.incomingProjectile=true;me.incomingFrames=arrival;}
        }
    }
    gObservedObjects=objects;gObjectFighters=fighters;gObjectTick=tick;
}
static bool writeDifficultyPreview(uint32_t ui){
    // Only the live menu event handlers touch their receiver. Text rendering
    // uses explicit string IDs and never dereferences a retained menu pointer.
    if(ui<0x10000||(uint64_t)ui+0x229>0x100000000ull||gDifficultyPreview>4)return false;
    const uint8_t original=(uint8_t)std::min(gDifficultyPreview,2u);
    const uint8_t label=(uint8_t)(gDifficultyPreview<3?0x45+gDifficultyPreview:0xE3+gDifficultyPreview-3);
    return guestWrite(ui+0x228,&original,1)&&guestWrite(ui+0x224,&label,1);
}
static int fighterIndex(uint32_t fighter){const uint32_t master=featureMaster();if(!master||fighter<master+0x4E0)return -1;
    uint32_t delta=fighter-master-0x4E0;return delta%0x7080==0&&delta/0x7080<4?(int)(delta/0x7080):-1;}
static bool isCpuFighter(uint32_t fighter){return fighterIndex(fighter)>=0&&featureRead<uint8_t>(fighter+0x7074)==1;}
static uint32_t ownedObjectFighter(uint32_t object){
    if(!object||featureRead<uint8_t>(object+0x140E,0x63)==0x63)return 0;
    const unsigned index=featureRead<uint8_t>(object+0x1409,255);return index<4?featureMaster()+0x4E0+index*0x7080:0;
}
static bool featureCpuMatch(){const uint32_t m=featureMaster();if(!m)return false;auto count=featureRead<uint8_t>(m+0x1C8E4);if(!count||count>4)return false;
    bool cpu=false,human=false;for(unsigned i=0;i<count;++i){auto f=m+0x4E0+i*0x7080;
        if(featureRead<uint8_t>(f+0x7023)){if(isCpuFighter(f))cpu=true;else human=true;}}
    return cpu&&human;
}
static void applyFeatureHealth(){
    if(!gMatchReady)return;
    const uint32_t m=featureMaster();const bool mixed=featureCpuMatch();
    for(unsigned i=0;m&&i<4;++i){auto&ledger=gFeatureFighters[i];if(!ledger.pending)continue;
        const uint32_t f=m+0x4E0+i*0x7080;if(!featureRead<uint8_t>(f+0x7023))continue;
        ledger.pending=false;ledger.maxHealth=100.f*tj::platform::HealthScale((tj::platform::Difficulty)gMatchDifficulty,isCpuFighter(f),mixed);
        if(ledger.maxHealth!=100.f){float hp=featureRead<float>(f+0x559C),trail=featureRead<float>(f+0x55A4);
            hp*=ledger.maxHealth*.01f;trail*=ledger.maxHealth*.01f;guestWrite(f+0x559C,&hp,4);guestWrite(f+0x55A4,&trail,4);}
        ++gRoundResets;std::printf("[difficulty-health] epoch=%llu fighter=%u cpu=%u max=%.0f initial=%.3f reset=%llu\n",(unsigned long long)gMatchEpoch,i,isCpuFighter(f),ledger.maxHealth,featureRead<float>(f+0x559C),(unsigned long long)gRoundResets);
    }
}
// v0.94: original FAST FINISH (0x45F74 "No Humans Left!" sets master+1C90E; the HUD shows
// "X Fast Finish", 0x5BD34). While it is up, 0x18D23 calls 0x17950, which answers whether a
// HUMAN fighter's controller (fighter+7020) holds logical button ESI (0x10 = Xbox A); if so
// every CPU fighter's health is drained (0x45B70, x0.992 per frame, floor 1). A match with
// no human fighter at all (a watched CPU match of a port tournament; the original front end
// always has a human) shows the prompt after its first KO but no controller can answer it.
// Only for such a match, every connected pad is asked instead, with the original "held"
// test (pad+C2 current and +C4 previous buttons, logical map pad+8+id*2, as 0x13F50).
// Returns false (original code runs) whenever a human fighter is in the match. Hooked at
// the caller (0x18D1E "mov esi,0x10", then call 0x17950), not at 0x17950's entry: the
// argument register is set here instead of being read back from the guest.
static bool fastFinishSpectator(unsigned id,bool& held){
    static uint64_t loggedEpoch=~0ull;static bool wasHeld=false;
    const uint32_t m=featureMaster();if(!m||id>=0x1E||featureRead<uint8_t>(m+0x1C910,1))return false;
    const unsigned count=std::min<unsigned>(featureRead<uint8_t>(m+0x1C8E4),4);if(!count)return false;
    for(unsigned i=0;i<count;++i)if(!featureRead<uint8_t>(m+0x4E0+i*0x7080+0x7074,0))return false;
    const uint32_t mgr=featureRead<uint32_t>(m+0x4BC),pads=mgr?featureRead<uint32_t>(mgr+4):0;if(!pads)return false;
    const unsigned n=std::min<unsigned>(featureRead<uint32_t>(mgr+0xC),4);held=false;int by=-1;
    for(unsigned p=0;p<n&&!held;++p){const uint32_t pad=featureRead<uint32_t>(pads+p*4);if(!pad)continue;
        const uint16_t mask=featureRead<uint16_t>(pad+8+id*2),now=featureRead<uint16_t>(pad+0xC2),before=featureRead<uint16_t>(pad+0xC4);
        if(mask&&(now&mask)&&(before&mask)){held=true;by=(int)p;}}
    if(loggedEpoch!=gMatchEpoch){loggedEpoch=gMatchEpoch;wasHeld=false;
        std::printf("[fast-finish] f=%u no human fighter in this match: any controller answers the FAST FINISH prompt (pads=%u)\n",gSwapCount,n);}
    if(held!=wasHeld){wasHeld=held;std::printf("[fast-finish] f=%u spectator hold %s%s\n",gSwapCount,held?"started by controller ":"released",held?std::to_string(by+1).c_str():"");}
    return true;
}
static void featureTacticalStep(CpuState&s){
    if(!gMatchReady||gMatchDifficulty<3||!featureCpuMatch())return;const uint32_t m=featureMaster(),f=s.r[ESI];const int self=fighterIndex(f);if(self<0||!isCpuFighter(f))return;
    // Original 0x48F17 loads AI+0x64 then dereferences that slot; when empty,
    // 0x48F25 uses the fighter's +0x5574 target. It is not a direct fighter pointer.
    uint32_t target=featureRead<uint32_t>(featureRead<uint32_t>(f+0x584+0x64));
    if(!target)target=featureRead<uint32_t>(f+0x5574);
    const int preferred=fighterIndex(target);if(preferred<0)return;
    // 0x15C4710 is the inactivity timer (2E000 resets it on player input),
    // not a simulation clock. Delayed observations need a monotonic frame ID.
    const uint32_t tick=gSwapCount;std::array<tj::platform::FighterObservation,4> snapshot{};
    for(unsigned i=0;i<4;++i){auto a=m+0x4E0+i*0x7080;auto&o=snapshot[i];o.active=featureRead<uint8_t>(a+0x7023)&&featureRead<uint8_t>(a+0x7024);
        o.x=featureRead<float>(a+0x6F9C);o.y=featureRead<float>(a+0x6FA0);o.z=featureRead<float>(a+0x6FA4);
        o.radius=featureRead<float>(a+0x6C8C);
        if(!std::isfinite(o.x)||!std::isfinite(o.y)||!std::isfinite(o.z)){o.active=false;continue;}
        o.team=featureRead<uint8_t>(a+0x701C);o.cpu=isCpuFighter(a);o.action=featureRead<uint8_t>(a+0x5510);
        if(o.action<0x4C)o.attackClass=featureRead<uint8_t>(0x172D00+o.action*14+11);
        o.attacking=o.attackClass>0&&o.attackClass<19;
        o.guarding=tj::platform::IsGuardAction(o.action);o.airborne=tj::platform::IsAirAction(o.action);
        o.clearLocalSpace=featureRead<uint8_t>(a+0x584+0x2A4,255)==0;
        o.health=featureRead<float>(a+0x559C);o.humanSlot=featureRead<uint8_t>(a+0x7020,255);
        if(!std::isfinite(o.health))o.active=false;
        o.armed=featureRead<uint8_t>(a+0x556F)!=0x63;
        {const int target=fighterIndex(featureRead<uint32_t>(a+0x7038));if(target>=0)o.visibleTarget=uint8_t(target);}
        o.animationClock=featureRead<float>(a+0x868+0x4C90);
        o.rage=featureRead<float>(a+0x5590);o.raging=featureRead<uint8_t>(a+0x5594)!=0;o.taunting=o.action==0x3A;
        o.inhibited=(featureRead<uint32_t>(a+0x7068)&0x800)!=0;
        const uint32_t descriptor=featureRead<uint32_t>(a+0x10B4);
        o.characterClass=featureRead<uint8_t>(descriptor+3,255);
        if(o.characterClass<11){o.comboWindowA=featureRead<uint8_t>(0x175140+o.characterClass*10+(o.action==1),4);o.comboWindowB=featureRead<uint8_t>(0x175142+o.characterClass*10+(o.action==4),6);}
        if(!std::isfinite(o.animationClock)||!std::isfinite(o.rage))o.active=false;
    }
    featureObserveObjects(tick,snapshot);gTactics.Observe(tick,snapshot);
    const uint32_t sp=s.r[ESP];uint32_t command=featureRead<uint32_t>(sp+0x24);float mx=featureRead<float>(sp+0x2C),mz=featureRead<float>(sp+0x34);
    if(!std::isfinite(mx)||!std::isfinite(mz))return;
    if(!snapshot[preferred].active||snapshot[preferred].team==snapshot[self].team)return;
    auto result=gTactics.Decide(tick,self,command,mx,mz,(unsigned)preferred);if(result.changed&&result.decision<tj::platform::DecisionCount){guestWrite(sp+0x24,&result.commands,4);guestWrite(sp+0x2C,&result.x,4);guestWrite(sp+0x34,&result.z,4);++gTacticDecisions[result.decision];
        const uint64_t count=gTacticDecisions[result.decision];if(count<=4||(count%2048)==0)std::printf("[difficulty-ai] epoch=%llu fighter=%d decision=%u count=%llu commands=%08X original=%08X observationDelayFrames=%u punishes=%u strategyTurns=%u\n",(unsigned long long)gMatchEpoch,self,result.decision,(unsigned long long)count,result.commands,command,gTactics.Tier().delay,gTactics.Expert().Punishes(),gTactics.Expert().StrategyTurns());}
    if(tick-gModelLogFrame>=600){gModelLogFrame=tick;
        for(unsigned i=0;i<4;++i){const auto model=gTactics.Describe(i);if(!model.samples)continue;
            std::printf("[adaptive-model] profile=%d humanSlot=%u observations=%u attackStarts=%u rush=%u block=%u evade=%u retreat=%u jump=%u close=%u far=%u miss=%u repeat=%u context=%u dominant=%u delayedFrames=%u\n",gProfiles.Active()+1,i+1,model.samples,model.attacks,
                (unsigned)(model.tendency[0]*100),(unsigned)(model.tendency[1]*100),(unsigned)(model.tendency[2]*100),(unsigned)(model.tendency[3]*100),
                (unsigned)(model.tendency[4]*100),(unsigned)(model.tendency[5]*100),(unsigned)(model.tendency[6]*100),(unsigned)(model.tendency[7]*100),
                (unsigned)(model.repetition*100),(unsigned)(model.predictability*100),model.dominant,gTactics.Tier().delay);
        }
        for(unsigned i=0;i<tj::platform::ExpertCombat::MoveCount;++i){const auto&v=gTactics.Expert().EvidenceByMove()[i];
            if(v.observed||v.executed||v.landed||v.refused)std::printf("[expert-outcome] move=%u observed=%u executed=%u acceptedHits=%u receivedHits=%u refused=%u eventDrops=%u exactHealthReturns=1\n",i,v.observed,v.executed,v.landed,v.received,v.refused,gTactics.Expert().DamageDrops());}
    }
}
static bool featureEscape(CpuState&s,uint32_t id){
    auto resume=[&](){s.eip=gFeatureTrampoline[id-80];return s.eip!=0;};
    switch(id){
    case H_ChallengeEntry:{
        // Original main-menu Challenge setup clears 502/504..507 but omits
        // 508, unlike Quick Game. A preceding Tournament leaves it set: the
        // post-match factory then omits all ordinary completion/menu screens.
        // Initialize the mode at its real entry, not at the null dereference.
        const uint32_t fe=featureRead<uint32_t>(featureMaster()+0x4D4);
        if(fe){const uint8_t zero=0;const unsigned old=featureRead<uint8_t>(fe+0x508);guestWrite(fe+0x508,&zero,1);
            std::printf("[challenge-entry] clearedTournament=%u originalProgressAndRewards=1\n",old);}
        achChallengeEntry();return resume();}
    // Original Challenge progress, final-stage branch (0x2DEAB): DL = the character.
    case H_ChallengeWon:achChallengeWon(s.r[EDX]&0xFF);return resume();
    // v0.93: original PURRFECT test (0x45F12: each winner's health compared with 100.0,
    // anything below clears [ESP+10]). With UNFAIR's scaled health (human 75, CPU 125)
    // a human could never be PURRFECT and a CPU was after losing up to 25. The test is
    // against the fighter's own maximum instead; at 100 it is the original comparison
    // (NaN keeps the flag, as the original's unordered result did).
    // The member pointer is read from [EDX] (the slot 0x45F10 loads into EAX).
    case H_PurrfectCheck:{const uint32_t f=featureRead<uint32_t>(s.r[EDX]);s.r[EAX]=f;const int n=fighterIndex(f);const float health=featureRead<float>(f+0x559C,0.f);
        const float maximum=n>=0?gFeatureFighters[n].maxHealth:100.f;
        if(health<maximum){const uint8_t zero=0;guestWrite(s.r[ESP]+0x10,&zero,1);}
        std::printf("[purrfect-check] f=%u fighter=%d health=%.2f max=%.0f keep=%u\n",gSwapCount,n,health,maximum,!(health<maximum));
        s.eip=0x45F2A;return true;}
    case H_TourLaunch:return tourLaunchContinue(s);
    // Original front-end sound call 0x705E0 (thiscall, [ESP+4] = sound id): logged.
    case H_FeSound:{static unsigned logs=0;if(logs<300){++logs;std::printf("[fe-sound] f=%u id=%u caller=%08X\n",gSwapCount,featureRead<uint32_t>(s.r[ESP]+4,0xFFFF),featureRead<uint32_t>(s.r[ESP]));}return resume();}
    // A tournament-screen sound (issued as Swap's return, tourSwapReturn) has returned:
    // finish Swap for its caller (EAX = D3D_OK).
    case H_TourSoundReturn:return tourSoundReturn(s);
    // Original round-over sites: KO (BL = winning team), PURRFECT ([ESP+11] = team),
    // time up after the average-health comparison ([ESP+11] = team or 0x42 draw).
    case H_TourKO:tourRoundKO(s.r[EBX]&0xFF);achRoundKO(s.r[EBX]&0xFF);return resume();
    // v0.94: original flask devolve (0x3F437, EBP = the object that hit Monster Jerry)
    case H_FlaskDevolve:achFlask(s.r[EBP]);return resume();
    // v0.95: a fighter loses the beehive stuck on its head (0x44510 -> Ciao Meow 0x689B0,
    // [ESP+4] = that fighter): the original calls the stage's bees
    case H_BeesCalled:achBeesCalled(featureRead<uint32_t>(s.r[ESP]+4));return resume();
    // v0.94: FAST FINISH in a match without human fighters (0x18D1E: the 0x17950 call's answer)
    case H_FastFinishInput:{bool held=false;if(!fastFinishSpectator(0x10,held))return resume();
        s.r[ESI]=0x10;s.r[EAX]=(s.r[EAX]&~0xFFu)|(held?1u:0u);s.eip=0x18D28;return true;}
    case H_TourPerfect:{const unsigned team=featureRead<uint8_t>(s.r[ESP]+0x11,0xFF);tourRoundPerfect(team);achPurrfect(team);return resume();}
    case H_TourTimeUp:{const unsigned winner=featureRead<uint8_t>(s.r[ESP]+0x11,0x42);tourRoundTimeUp(winner);achRoundTimeUp(winner);return resume();}
    // Round-over message 0x104 (0x172F9): a drawn round normally starts another round.
    case H_TourRoundEnd:tourRoundEnd();return resume();
    case H_TransitionAudit:{const uint32_t fe=s.r[EBP],next=featureRead<uint32_t>(fe+0x60,255);
        if(next>=22||!featureRead<uint32_t>(fe+4+next*4))std::printf("[frontend-invalid-transition] current=%u next=%u tournament=%u previous=%u matchEpoch=%llu\n",featureRead<uint32_t>(fe),next,featureRead<uint8_t>(fe+0x508),featureRead<uint32_t>(fe+0x50C),(unsigned long long)gMatchEpoch);
        return resume();}
    case H_ModeTransition:{
        gLastFeSwap=gSwapCount;
        const uint32_t fe=s.r[EBP],old=featureRead<uint32_t>(fe,0xFFFFFFFF),requested=s.r[EAX];
        if(requested!=old){static unsigned feLogs=0;if(feLogs<400){++feLogs;
            std::printf("[fe] screen %u -> %u family=%u tournament=%u arena=%u players=%u epoch=%llu\n",old,requested,featureRead<uint8_t>(fe+0x502),
                featureRead<uint8_t>(fe+0x508),featureRead<uint8_t>(fe+0x501),featureRead<uint8_t>(fe+0x500),(unsigned long long)gMatchEpoch);}}
        // v0.94: OPTIONS -> 9 is the ACHIEVEMENTS row (the original VIDEO entry, never shown
        // by this build): the achievements page opens over OPTIONS instead.
        if(old==6&&requested==9){if(achOpenPage())s.r[EAX]=old;return resume();}
        if(tourModeTransition(s,fe,old))return true; // tournament launch: original commit, then H_TourLaunch
        const uint32_t next=s.r[EAX];
        unsigned slots=0,humans=0;
        if(old==4&&next==11)slots=tourSkipModePairing()?0:4; // original main-menu Quick Game/Tournament choices
        else if(old==11&&(next==12||(next==16&&featureRead<uint8_t>(fe+0x508)==1))){
            const uint32_t setup=featureRead<uint32_t>(fe+0x30);unsigned active=0;
            for(unsigned i=0;setup&&i<4;++i){const unsigned type=featureRead<uint8_t>(setup+0x2DD8+i*0x84,2);if(type<2)++active;if(type==0)++humans;}
            if(active>=2)slots=active==2?2:4;
            if(slots==gPlayableControllerSlots&&!(gPairingSingleMode&&humans>1))slots=0;
        }
        if(slots&&!gModePairingActive){gModePairingActive=true;
            std::printf("[controllers-flow] source=%u destination=%u tournament=%u slots=%u\n",old,next,featureRead<uint8_t>(fe+0x508),slots);
            if(!showControllerPairing(slots,humans))s.r[EAX]=old;
            gModePairingActive=false;
        }
        return resume();}
    case H_FeatureText:{
        const unsigned language=featureRead<uint8_t>(0x114C18,6);const unsigned index=featureRead<uint16_t>(s.r[ESP]+4,0xFFFF);
        {uint32_t custom=0;if(tourOverrideString(index,custom))return retCdecl(s,custom);}
        // v0.94: OPTIONS shows the unused VIDEO row (string 0x49) as ACHIEVEMENTS:n/55
        if(index==0x49&&featureScreen()==6){if(const uint32_t label=achOptionsLabel())return retCdecl(s,label);}
        if(index==0xE3||index==0xE4)return retCdecl(s,gFeatureStrings+(index==0xE3?64:96));
        if(tj::platform::TitleTextOverride(language,index))return retCdecl(s,gFeatureStrings);
        return resume();}
    case H_DifficultyInit:{if(!gDifficultyPreferenceLoaded&&gDifficulty<3)gDifficulty=std::min<unsigned>(featureRead<uint8_t>(0x16A269,1),2);
        const uint8_t safe=(uint8_t)std::min(gDifficulty,2u);if(!guestWrite(0x16A269,&safe,1))return false;
        gDifficultyUi=s.r[ESI];gDifficultyPreview=std::min(gDifficulty,4u);gDifficultyEditing=true;
        if(!writeDifficultyPreview(gDifficultyUi))return false;s.eip=0x27BD6;return true;}
    case H_DifficultyNavigate:{if(!gDifficultyEditing||gDifficultyUi!=s.r[ESI]){
            gDifficultyUi=s.r[ESI];gDifficultyPreview=std::min(gDifficulty,4u);gDifficultyEditing=true;}
        const int delta=(int8_t)(s.r[EBX]&255);gDifficultyPreview=(unsigned)((int(gDifficultyPreview)+delta%5+5)%5);
        if(!writeDifficultyPreview(s.r[ESI]))return false;s.eip=0x27FB6;return true;}
    case H_DifficultyLabel:{if(!gDifficultyEditing||gDifficultyUi!=s.r[ESI]){
            // The original menu can update its label during confirmation/exit.
            // Adopt the current event receiver; never fail merely because the
            // just-committed editing session was closed. No retained reads.
            gDifficultyUi=s.r[ESI];gDifficultyPreview=std::min(gDifficulty,4u);gDifficultyEditing=true;}
        if(!writeDifficultyPreview(s.r[ESI]))return false;s.eip=0x2817A;return true;}
    case H_DifficultyCommit:{const unsigned value=gDifficultyEditing&&gDifficultyUi==s.r[ESI]?gDifficultyPreview:std::min(s.r[ECX]&255,2u);
        if(!chooseDifficulty(value))std::printf("[difficulty] WARNING preference not persisted; selection remains active for this session\n");
        gDifficultyEditing=false;gDifficultyUi=0;s.eip=0x28079;return true;}
    case H_FeatureColor:{if(s.r[EAX]==2){const uint32_t color[]={255,36,24,featureRead<uint32_t>(s.r[EBX]+12,127)};
        if(!guestWrite(s.r[ESP]+0x34,color,sizeof color))return false;s.eip=0x165EF;return true;}return resume();}
    case H_TacticalAI:featureTacticalStep(s);return resume();
    case H_HealthReset:{const int n=fighterIndex(s.r[ESI]-0x5578);
        if(n>=0&&featureRead<uint8_t>(s.r[ESI],255)==(unsigned)n){gFeatureFighters[n].pending=true;gFeatureFighters[n].maxHealth=100;gBurnOrigin[n]=-1;gTactics.ResetRound();}return resume();}
    case H_FighterStep:applyFeatureHealth();return resume();
    case H_DifficultyMatchSync:{if(!gDifficultyPreferenceLoaded&&gDifficulty<3)gDifficulty=std::min<unsigned>(featureRead<uint8_t>(0x16A269,1),2);
        const unsigned level=std::min(tourMatchDifficulty(gDifficulty),4u); // tournament matches use the tournament's CPU level
        const uint8_t safe=(uint8_t)std::min(level,2u);if(!guestWrite(0x16A269,&safe,1))return false;
        gTactics.ResetRound();saveAdaptiveModel();gObjectTick=~0u;gObservedObjects={};gObjectFighters={};gMatchDifficulty=level;gTactics.SetTier(level);achMatchBuilt(level);gMatchReady=false;gMatchBuilding=true;++gMatchEpoch;
        for(unsigned i=0;i<4;++i){gFeatureFighters[i]={};gBurnOrigin[i]=-1;}
        {const auto&tier=gTactics.Tier();std::printf("[difficulty-match] epoch=%llu selected=%s building=1 cpuTier delay=%u defense=%u+%u guard+%d ready=%u+%u noise=%u learn=1/%u x%.1f punish=%u strategy=%u\n",(unsigned long long)gMatchEpoch,
            tj::platform::DifficultyName(gMatchDifficulty),tier.delay,tier.defenseBase,tier.defenseJitter,tier.guardBonus,tier.readyBase,tier.readyJitter,tier.noise,tier.learnDivisor,tier.learnScale,tier.punish,tier.strategy);}return resume();}
    case H_MatchBuilt:{if(gMatchBuilding){gMatchBuilding=false;gMatchReady=true;
        // Role assignment and original round initialization have completed.
        const unsigned count=featureRead<uint8_t>(featureMaster()+0x1C8E4);
        for(unsigned i=0;i<std::min(count,4u);++i)gFeatureFighters[i].pending=true;
        applyFeatureHealth();}return resume();}
    case H_StatusStep:gStatusUpdateSource=fighterIndex(s.r[ECX]);return resume();
    case H_StatusApply:{const int victim=fighterIndex(s.r[ECX]);if(victim>=0){const uint32_t caller=featureRead<uint32_t>(s.r[ESP]);int origin=-1;
        if(caller==0x34E9F)origin=fighterIndex(ownedObjectFighter(s.r[ESI]));
        else if((caller==0x41C6C||caller==0x41C8A)&&gStatusUpdateSource>=0)origin=gBurnOrigin[gStatusUpdateSource];
        else if(caller==0x3BA9A&&featureRead<uint8_t>(s.r[ECX]+0x7008)==2)origin=gBurnOrigin[victim];
        gBurnOrigin[victim]=origin;achStatusApplied(s,caller,victim,origin);}return resume();}
    case H_CombatDamage:{
        // Normal strikes, thrown fighters/objects, grabs and owned burn damage.
        // Unowned arena damage deliberately retains the original amount.
        if(gMatchReady){
            uint32_t caller=featureRead<uint32_t>(s.r[ESP]),owner=0;unsigned kind=255;AchDmg d;
            auto objectKind=[](uint32_t o){const uint32_t ds=o?featureRead<uint32_t>(o+0x13F8):0;return ds?(int)featureRead<uint8_t>(ds+0x7D,255):-1;};
            // strike 0x3ACCA: armed when the striker holds an item, as the original's own
            // item lookup (0x3A973: [ESI+0x834]+0x556F, not for attack class 9 at 0x3A989);
            // BL = the effect it selected, [ESI+0x928] = the strike column
            if(caller==0x3ACCA){owner=featureRead<uint32_t>(s.r[ESI]+0x834);const uint8_t held=fighterIndex(owner)>=0?featureRead<uint8_t>(owner+0x556F,0x63):0x63;
                kind=held!=0x63&&featureRead<uint8_t>(featureRead<uint32_t>(s.r[ESI]+0x84C)+3,9)!=9?1:0;
                d.effect=s.r[EBX]&0xFF;d.column=featureRead<uint8_t>(s.r[ESI]+0x928,255);
                if(kind==1){const uint32_t w=featureRead<uint32_t>(featureMaster()+0x1C8EC);d.object=w&&held<50?w+0x2068+held*0x1414:0;d.item=objectKind(d.object);}}
            else if(caller==0x40A7D){owner=featureRead<uint32_t>(s.r[EDI]+0x7048);kind=3;}
            else if(caller==0x3F668||caller==0x3F688){
                // Object-contact routine 0x3F400 keeps its original object arg
                // at ESP+0x24 here. +0x140E==0x63 means unowned environment;
                // otherwise +0x1409 is the throwing fighter index (also used
                // by the game's own hit-credit/AI bookkeeping at 0x3F451).
                const auto object=featureRead<uint32_t>(s.r[ESP]+0x24);
                owner=ownedObjectFighter(object);kind=2;d.object=object;d.item=objectKind(object);
                const uint32_t e=s.r[EBP];if(caller==0x3F688&&e>=0x1740A0&&e<0x1740A0+18*0x1C)d.effect=(int)((e-0x1740A0)/0x1C);
            }
            else if((caller==0x3FFBC&&featureRead<uint32_t>(s.r[ESP]+0x10)==0x35067)||
                    (caller==0x4001F&&featureRead<uint32_t>(s.r[ESP]+0x10)==0x34E70)){d.object=featureRead<uint32_t>(s.r[ESP]+0xC);owner=ownedObjectFighter(d.object);kind=2;d.item=objectKind(d.object);}
            // v0.95: blast 0x39110 (radius damage) from an exploding object (object update
            // 0x34B20 call sites 0x350CA/0x354B2/0x355E8, whose object ESI 0x39110 saves at
            // its entry): credited to the object's thrower, like its contact hits
            else if(caller==0x39205){const uint32_t site=featureRead<uint32_t>(s.r[ESP]+0x1C);
                if(site==0x350CF||site==0x354B7||site==0x355ED){d.object=featureRead<uint32_t>(s.r[ESP]+0xC);owner=ownedObjectFighter(d.object);kind=2;d.item=objectKind(d.object);d.blast=true;}}
            else if(caller==0x41B75){const int victim=fighterIndex(s.r[ECX]-0x5578);if(victim>=0&&gBurnOrigin[victim]>=0)owner=featureMaster()+0x4E0+(uint32_t)gBurnOrigin[victim]*0x7080;kind=4;}
            const uint32_t victim=s.r[ECX]-0x5578;
            d.caller=caller;d.attacker=fighterIndex(owner);d.victim=fighterIndex(victim);d.kind=kind;d.amount=featureRead<float>(s.r[ESP]+4);
            achDiagDamage(s,caller,d.attacker,d.victim,d.amount);
            achTestAssist(d);
            achDamage(d);
            if(gMatchDifficulty>=3&&featureCpuMatch()&&fighterIndex(owner)>=0&&fighterIndex(victim)>=0&&(isCpuFighter(owner)||isCpuFighter(victim))){float damage=featureRead<float>(s.r[ESP]+4);
                if(std::isfinite(damage)&&damage>0){
                    if(gCombatDepth<gCombatReturns.size()){auto&pending=gCombatReturns[gCombatDepth++];pending={caller,victim,gSwapCount,fighterIndex(owner),featureRead<float>(victim+0x559C)};
                        const uint32_t callback=kHookBase|H_DamageReturn;guestWrite(s.r[ESP],&callback,4);}
                    if(gMatchDifficulty==4){const float base=damage;damage*=tj::platform::DamageScale(tj::platform::Difficulty::Unfair,isCpuFighter(owner),true);guestWrite(s.r[ESP]+4,&damage,4);++gScaledHits;
                        if(gScaledHits<=32)std::printf("[difficulty-damage] epoch=%llu caller=%08X attacker=%d cpu=%u base=%.3f applied=%.3f\n",(unsigned long long)gMatchEpoch,caller,fighterIndex(owner),isCpuFighter(owner),base,damage);}}}
        }return resume();}
    case H_DamageReturn:{if(!gCombatDepth)return false;const auto pending=gCombatReturns[--gCombatDepth];
        const int victim=fighterIndex(pending.victim);const float after=featureRead<float>(pending.victim+0x559C);
        if(pending.attacker>=0&&victim>=0&&std::isfinite(after)&&std::isfinite(pending.before))gTactics.Expert().RecordDamage(pending.attacker,victim,std::max(0.f,pending.before-after),pending.tick);
        s.eip=pending.ret;return true;}
    case H_HealthRegen:case H_HealthPickup:{int n=fighterIndex(s.r[ECX]-0x5578);if(n>=0&&gFeatureFighters[n].maxHealth!=100){s.eip=gFeatureTrampoline[20+(id==H_HealthPickup?2:0)+(gFeatureFighters[n].maxHealth>100)];return s.eip!=0;}return resume();}
    case H_HealthInvulnerable:{int n=fighterIndex(s.r[EDI]-0x5578);const float maximum=n>=0?gFeatureFighters[n].maxHealth:100.f;guestWrite(s.r[EDI]+0x24,&maximum,4);s.eip=0x45DAB;return true;}
    case H_HealthHud:{
        HudFeatureState state;state.ret=featureRead<uint32_t>(s.r[ESP]);const uint32_t m=featureMaster();
        for(unsigned i=0;m&&i<4;++i)if(gFeatureFighters[i].maxHealth!=100){auto f=m+0x4E0+i*0x7080;
            state.fighter[i]=f;state.hp[i]=featureRead<float>(f+0x559C);state.trail[i]=featureRead<float>(f+0x55A4);
            float hp=state.hp[i]*100.f/gFeatureFighters[i].maxHealth,trail=state.trail[i]*100.f/gFeatureFighters[i].maxHealth;
            guestWrite(f+0x559C,&hp,4);guestWrite(f+0x55A4,&trail,4);}
        gFeatureHudStack.push_back(state);const uint32_t ret=kHookBase|H_HealthHudReturn;guestWrite(s.r[ESP],&ret,4);return resume();}
    case H_HealthHudReturn:{if(gFeatureHudStack.empty())return false;auto state=gFeatureHudStack.back();gFeatureHudStack.pop_back();
        for(unsigned i=0;i<4;++i)if(auto f=state.fighter[i]){guestWrite(f+0x559C,&state.hp[i],4);guestWrite(f+0x55A4,&state.trail[i],4);}s.eip=state.ret;return true;}
    default:return false;
    }
}
// v0.90: every host-generated trampoline/clone lives in one registered 4 KiB arena, so
// translated stores elsewhere never need an SMC guard (see EngineAddHostCodeRange).
static uint32_t gTrampArena=0,gTrampUsed=0;
static uint32_t allocTramp(uint32_t n){
    if(!gTrampArena){gTrampArena=allocHeap(4096,4096);if(!gTrampArena)return 0;EngineAddHostCodeRange(gTrampArena,gTrampArena+4096);}
    n=(n+15)&~15u;if(gTrampUsed+n>4096)return 0;const uint32_t p=gTrampArena+gTrampUsed;gTrampUsed+=n;return p;
}
static bool featureHook(uint32_t va,uint32_t id,std::initializer_list<uint8_t> expected,int relativeCall=-1){
    std::vector<uint8_t> bytes(expected);std::vector<uint8_t> actual(bytes.size());if(!probeGuest(va,actual.data(),actual.size())||actual!=bytes){std::printf("[features] unsupported signature at %08X\n",va);return false;}
    const uint32_t tramp=allocTramp(bytes.size()+5);if(!tramp)return false;
    if(relativeCall>=0){uint32_t relative;std::memcpy(&relative,bytes.data()+relativeCall+1,4);relative+=va-tramp;std::memcpy(bytes.data()+relativeCall+1,&relative,4);}
    const uint32_t rel=va+(uint32_t)bytes.size()-(tramp+(uint32_t)bytes.size()+5);bytes.push_back(0xE9);for(unsigned i=0;i<4;++i)bytes.push_back((uint8_t)(rel>>(i*8)));
    if(!guestWrite(tramp,bytes.data(),bytes.size()))return false;gFeatureTrampoline[id-80]=tramp;
    return patchPlatformHook(va,id,"v081 feature");
}
// v0.94: guest code redirect. The verified bytes at `va` are replaced by a jump to `code`
// (written to the trampoline arena) followed by a jump back to va + expected.size().
static bool featureGuestPatch(uint32_t va,std::initializer_list<uint8_t> expected,std::vector<uint8_t> code){
    std::vector<uint8_t> want(expected),actual(want.size());
    if(want.size()<5||!probeGuest(va,actual.data(),actual.size())||actual!=want){std::printf("[features] unsupported signature at %08X\n",va);return false;}
    const uint32_t tramp=allocTramp((uint32_t)code.size()+5);if(!tramp)return false;
    const uint32_t back=va+(uint32_t)want.size()-(tramp+(uint32_t)code.size()+5);code.push_back(0xE9);for(unsigned i=0;i<4;++i)code.push_back((uint8_t)(back>>(i*8)));
    if(!guestWrite(tramp,code.data(),code.size()))return false;
    std::vector<uint8_t> jump(want.size(),0x90);const uint32_t to=tramp-(va+5);jump[0]=0xE9;for(unsigned i=0;i<4;++i)jump[1+i]=(uint8_t)(to>>(i*8));
    if(!guestWrite(va,jump.data(),jump.size()))return false;
    std::printf("[features] guest patch %08X -> %08X (%u bytes)\n",va,tramp,(unsigned)code.size());return true;
}
// v0.94: the original OPTIONS screen (0x27590) builds a VIDEO row (+0x1A8, string 0x49,
// result screen 9) that this build never adds. It is added between CREDITS and CHEATS
// MENU (the element list order is the cursor order) as ACHIEVEMENTS; CHEATS MENU and EXIT
// move down one row (rows 0.07 apart, EXIT keeps its gap).
static bool installOptionsAchievementsRow(){
    auto f32=[](float v){uint32_t u;std::memcpy(&u,&v,4);return u;};
    std::vector<uint8_t> code={0x8B,0x16, 0x8D,0x86,0xA8,0x01,0x00,0x00, 0x50, 0x8B,0xCE, 0xFF,0x52,0x18};   // AddElement(this+0x1A8)
    auto store=[&](uint32_t offset,float value){const uint32_t v=f32(value);code.insert(code.end(),{0xC7,0x86,(uint8_t)offset,(uint8_t)(offset>>8),0,0});
        for(unsigned i=0;i<4;++i)code.push_back((uint8_t)(v>>(i*8)));};
    store(0x1EC,.58f);store(0x270,.65f);store(0x480,.77f);                                                 // y: ACHIEVEMENTS, CHEATS MENU, EXIT
    code.insert(code.end(),{0x8B,0x16, 0x8D,0x86,0x2C,0x02,0x00,0x00});                                     // displaced: mov edx,[esi]; lea eax,[esi+0x22C]
    return featureGuestPatch(0x2787D,{0x8B,0x16,0x8D,0x86,0x2C,0x02,0x00,0x00},code);
}
static bool installFeatureGuestBridge(){
    // Every displaced instruction is guarded. The caller aborts guest startup if
    // any signature differs; partially installed hooks are never executed.
    gFeatureStrings=allocHeap(128);if(!gFeatureStrings)return false;
    gTourStrings=allocHeap(512);if(!gTourStrings)return false;
    gAchStrings=allocHeap(64);if(!gAchStrings)return false;
    char strings[128]{};if(!tj::platform::InitializeTitleTextSlots(strings,sizeof strings))return false;
    std::memcpy(strings+64,"\x07" "2EXTREME\x07" "0",12);std::memcpy(strings+96,"\x07" "2UNFAIR\x07" "0",11);
    if(!guestWrite(gFeatureStrings,strings,sizeof strings))return false;
    if(!featureHook(0x19910,H_FeatureText,{0xE8,0xCB,0xFF,0xFF,0xFF},0)||
       !featureHook(0x214C3,H_ChallengeEntry,{0x8B,0x15,0x0C,0x47,0x5C,0x01})||
       !featureHook(0x1D46D,H_TransitionAudit,{0x8B,0x45,0x60,0x89,0x45,0x00})||
       !featureHook(0x1D4D2,H_ModeTransition,{0x8B,0xF8,0x8B,0x45,0x00})||
       !featureHook(0x27B84,H_DifficultyInit,{0x0F,0xB6,0x05,0x69,0xA2,0x16,0x00})||
       !featureHook(0x27F97,H_DifficultyNavigate,{0x00,0x9E,0x28,0x02,0x00,0x00})||
       !featureHook(0x28153,H_DifficultyLabel,{0x0F,0xBE,0x86,0x28,0x02,0x00,0x00})||
       !featureHook(0x16181,H_FeatureColor,{0x48,0x0F,0x85,0x67,0x04,0x00,0x00},2)||
       !featureHook(0x28073,H_DifficultyCommit,{0x88,0x0D,0x69,0xA2,0x16,0x00})||
       !featureHook(0x42ECE,H_TacticalAI,{0xD9,0x5C,0x24,0x14,0x8B,0x0D,0x0C,0x47,0x5C,0x01})||
       !featureHook(0x4625B,H_HealthReset,{0x8B,0xCE,0xE8,0x7E,0xFF,0xFF,0xFF},2)||
       !featureHook(0x45BE0,H_CombatDamage,{0x83,0xEC,0x0C,0x53,0x55,0x56})||
       !featureHook(0x45AF0,H_HealthRegen,{0xD9,0x41,0x24,0xD8,0x05,0x4C,0x12,0x0F,0x00})||
       !featureHook(0x5E8A0,H_HealthHud,{0x51,0x53,0x8A,0x1D,0x54,0xA2,0x16,0x00})||
       !featureHook(0x42E3D,H_FighterStep,{0x33,0xD2,0x8A,0x96,0x1C,0x70,0x00,0x00})||
       !featureHook(0x1839A,H_DifficultyMatchSync,{0x8D,0x8E,0x90,0xC7,0x01,0x00})||
       !featureHook(0x18A32,H_MatchBuilt,{0x8B,0xB6,0xD4,0x04,0x00,0x00})||
       !featureHook(0x46120,H_HealthPickup,{0x0F,0xB7,0x44,0x24,0x04,0x89,0x44,0x24,0x04})||
       !featureHook(0x45DA4,H_HealthInvulnerable,{0xC7,0x47,0x24,0x00,0x00,0xC8,0x42})||
       !featureHook(0x41B20,H_StatusStep,{0x83,0xEC,0x08,0x56,0x8B,0xF1})||
       !featureHook(0x3FA20,H_StatusApply,{0x64,0xA1,0x00,0x00,0x00,0x00})||
       !featureHook(0x45FED,H_TourKO,{0xA1,0x0C,0x47,0x5C,0x01})||
       !featureHook(0x45F38,H_TourPerfect,{0x6A,0x01,0x6A,0x00,0x68,0x00,0x00,0x40,0x3F})||
       !featureHook(0x41F55,H_TourTimeUp,{0x0F,0xB6,0x44,0x24,0x50})||
       !featureHook(0x172F9,H_TourRoundEnd,{0x8B,0x15,0x6C,0x46,0x18,0x00})||
       !featureHook(0x705E0,H_FeSound,{0x8B,0x54,0x24,0x04,0x83,0xEC,0x0C})||
       !featureHook(0x2DEAB,H_ChallengeWon,{0x0F,0xB6,0xCA,0xC1,0xE1,0x04})||
       !featureHook(0x45F12,H_PurrfectCheck,{0xD9,0x80,0x9C,0x55,0x00,0x00,0xD8,0x1D,0x04,0xFF,0x0E,0x00})||
       !featureHook(0x3F437,H_FlaskDevolve,{0xC6,0x05,0xC4,0x47,0x5C,0x01,0x01})||
       !featureHook(0x689B0,H_BeesCalled,{0x64,0xA1,0x00,0x00,0x00,0x00})||
       !featureHook(0x18D1E,H_FastFinishInput,{0xBE,0x10,0x00,0x00,0x00})||
       !installOptionsAchievementsRow())return false;
    for(unsigned i=0;i<2;++i){
        // Clone the whole original regeneration function, with only its two
        // maximum-health constants specialized. All x87 arithmetic stays guest-side.
        uint8_t code[46];if(!probeGuest(0x45AF0,code,sizeof code))return false;
        // Its first nine bytes were just replaced; recover them from its trampoline.
        if(!probeGuest(gFeatureTrampoline[H_HealthRegen-80],code,9))return false;
        auto p=allocTramp(52);if(!p)return false;const float maximum=i?125.f:75.f;const uint32_t constant=p+48;
        std::memcpy(code+14,&constant,4);std::memcpy(code+28,&maximum,4);
        if(!guestWrite(p,code,sizeof code)||!guestWrite(constant,&maximum,4))return false;gFeatureTrampoline[20+i]=p;
        uint8_t pickup[42];if(!probeGuest(0x46120,pickup,sizeof pickup)||!probeGuest(gFeatureTrampoline[H_HealthPickup-80],pickup,9))return false;
        const uint32_t pp=allocTramp(52),pc=pp+48;if(!pp)return false;
        std::memcpy(pickup+21,&pc,4);std::memcpy(pickup+35,&maximum,4);
        if(!guestWrite(pp,pickup,sizeof pickup)||!guestWrite(pc,&maximum,4))return false;gFeatureTrampoline[22+i]=pp;
    }
    // Original save-menu state 0 loads an existing save; an empty profile goes
    // straight to state 2 (create) instead of the redundant Xbox YES/NO dialog.
    const struct {uint32_t va;uint8_t before,after;} menu[]={{0x22F73,1,2}};
    for(auto&p:menu){uint8_t value;if(!probeGuest(p.va,&value,1)||value!=p.before||!guestWrite(p.va,&p.after,1))return false;}
    std::printf("[features] title/profile gate, five difficulties, shared delayed tactical AI, per-fighter health/damage and HUD bridge installed\n");return true;
}
