// Reuse the real production save/model bridge with isolated guest/profile data.
// This is a persistence/round-state workload, not full Challenge gameplay.
#define main existing_feature_fixture_main
#include "features081_guest_tests.cpp"
#undef main
static std::string stored(const std::string& p){std::ifstream f(p,std::ios::binary);assert(f);return std::string((std::istreambuf_iterator<char>(f)),{});}
int main(int argc,char**argv){
    assert(argc==3);const auto root=std::filesystem::absolute(argv[2]);assert(!std::filesystem::exists(root));
    readImage(argv[1]);assert(gProfiles.Open(root.u8string()));
    for(unsigned p=0;p<4;++p){assert(gProfiles.Create(p,"Stability "+std::to_string(p+1)));
        const auto save=gProfiles.SaveDirectory(p)+"/progress-fixture";
        assert(tj::platform::AtomicWriteFile(save,("PROGRESS-"+std::to_string(p)).data(),10));}
    unsigned forced=0,reloads=0;
    for(unsigned round=0;round<80;++round){
        const unsigned slot=round%4;assert(gProfiles.Select(slot));loadAdaptiveModel();
        auto &ai=gTactics.Expert();std::array<tj::platform::FighterObservation,4> f{};
        f[0].active=f[0].cpu=f[1].active=true;f[0].team=1;f[1].team=0;f[1].humanSlot=0;
        f[0].radius=f[1].radius=.5f;f[0].action=9;f[1].x=1;
        for(unsigned tick=0;tick<300;++tick){
            f[1].action=tick%30<10?(round%2?0:3):9;ai.Observe(tick,f);
            if(tick%30==1)ai.RecordDamage(round%3?1:0,round%3?0:1,20,tick);
            ai.Decide(tick,0,1,f[0],f,0,.5f,0);
        }
        gTactics.ResetRound();assert(saveAdaptiveModel());
        const auto expert=adaptivePath()+".expert";assert(std::filesystem::file_size(expert)==tj::platform::ExpertCombat::ModelBytes);
        if(round<4){
            const auto before=stored(expert),pending=expert+".pending";
            for(unsigned tick=300;tick<360;++tick){f[1].action=tick%20<5?3:9;ai.Observe(tick,f);if(tick%20==1)ai.RecordDamage(1,0,20,tick);}
            assert(std::filesystem::create_directory(pending));
            assert(!saveAdaptiveModel()&&stored(expert)==before);assert(std::filesystem::remove(pending));++forced;
            assert(saveAdaptiveModel());
        }
        const auto model=stored(expert);loadAdaptiveModel();assert(stored(expert)==model);++reloads;
        for(unsigned p=0;p<4;++p)assert(stored(gProfiles.SaveDirectory(p)+"/progress-fixture")=="PROGRESS-"+std::to_string(p));
        tj::platform::ProfileStore reopened;assert(reopened.Open(root.u8string()));
        for(unsigned p=0;p<4;++p)assert(reopened.Get(p).present&&reopened.Get(p).name=="Stability "+std::to_string(p+1));
    }
    std::printf("{\"passed\":true,\"modeled_round_boundaries\":80,\"profiles\":4,\"production_model_save_reload_cycles\":%u,\"forced_save_failures\":%u,\"original_progress_fixtures_unchanged\":true,\"real_challenge_matches_executed\":false,\"physical_switch_verified\":false}\n",reloads,forced);
}
