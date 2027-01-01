#include "runtime/platform/controller_mapping.h"
#include "runtime/platform/profile_store.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
using namespace tj::platform;
namespace fs=std::filesystem;
static std::string read(const fs::path&p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
static void write(const fs::path&p,const std::string&s){fs::create_directories(p.parent_path());std::ofstream f(p,std::ios::binary);f<<s;}
int main(int argc,char**argv){
    assert(argc==2);fs::path root=fs::absolute(argv[1]);assert(!fs::exists(root));fs::create_directories(root);
    uint64_t inputChecks=0;
    const uint64_t digital[]={Up,Down,Left,Right,Plus,Minus,LS,RS};
    for(bool ps2:{false,true})for(uint64_t mask=0;mask<65536;++mask){
        ControllerSample s{mask,-32768,32767,-12345,23456,1,true};auto p=MapController(s,ps2);
        uint16_t want=0;for(unsigned i=0;i<8;++i)if(mask&digital[i])want|=1u<<i;assert(p.digital==want);
        const uint64_t analog[8]={ps2?B:A,ps2?A:B,ps2?Y:X,ps2?X:Y,R,L,ZL,ZR};
        for(unsigned i=0;i<8;++i)assert(p.analog[i]==((mask&analog[i])?255:0));
        assert(p.axes[0]==-32768&&p.axes[1]==32767&&p.axes[2]==-12345&&p.axes[3]==23456);++inputChecks;
    }
    for(bool ps2:{false,true})for(unsigned style:{8u,16u}){
        const uint64_t raw[4]={style==8?Down:X,style==8?Left:A,style==8?Right:Y,style==8?Up:B};
        const unsigned channel[4]={ps2?1u:0u,ps2?0u:1u,ps2?3u:2u,ps2?2u:3u};
        for(unsigned i=0;i<4;++i){ControllerSample s{};s.style=style;s.buttons=raw[i];auto p=MapController(s,ps2);for(unsigned j=0;j<4;++j)assert(p.analog[j]==(j==channel[i]?255:0));++inputChecks;}
        ControllerSample s{};s.style=style;s.lx=12345;s.ly=-23456;s.rx=-22222;s.ry=11111;
        auto p=MapController(s,ps2);assert(p.axes[0]==(style==8?23456:11111)&&p.axes[1]==(style==8?12345:22222));assert(p.axes[2]==0&&p.axes[3]==0);++inputChecks;
        s.buttons=(style==8?LeftSR:RightSR);assert(MapController(s,ps2).analog[7]==255);
        s.buttons=(style==8?LeftSL:RightSL);assert(MapController(s,ps2).analog[4]==255);
        s.buttons|=style==8?LS:RS;assert(MapController(s,ps2).analog[6]==255);
        s.buttons=(style==8?LeftSR|LS:RightSR|RS);assert(MapController(s,ps2).analog[5]==255);inputChecks+=4;
        s.buttons=style==8?Minus:Plus;assert(MapController(s,ps2).digital&16);++inputChecks;
    }
    InputHistory history;XboxPacket packet;ControllerSample sample{};sample.connected=true;
    for(unsigned i=0;i<4;++i){assert(history.Read(i,sample,false,packet)&&packet.number==1);assert(history.Read(i,sample,false,packet)&&packet.number==1);sample.connected=false;assert(!history.Read(i,sample,false,packet));sample.connected=true;assert(history.Read(i,sample,false,packet)&&packet.number==2);}
    ProfileStore profiles;write(root/"_SAVES/nested/save.xsv",std::string(24,'H')+std::string(116,'P'));auto original=read(root/"_SAVES/nested/save.xsv");
    assert(profiles.Open(root.u8string()));assert(profiles.MigrateLegacy((root/"_SAVES").u8string()));assert(profiles.Get(0).name=="Original progress");
    assert(read(fs::u8path(profiles.SaveDirectory(0))/"nested/save.xsv")==original&&read(root/"_SAVES/nested/save.xsv")==original);
    for(unsigned i=1;i<4;++i){assert(profiles.Create(i,"Player "+std::to_string(i+1)));assert(profiles.Select(i));assert(AtomicWriteFile(profiles.SaveDirectory(i)+"/save.xsv",&i,sizeof i));}
    assert(!profiles.Create(4,"Fifth")&&!profiles.Create(0,"Overwrite"));assert(!profiles.Rename(0," bad"));assert(profiles.Rename(0,"My progress"));
    ProfileStore reopened;assert(reopened.Open(root.u8string()));assert(reopened.Get(0).name=="My progress");
    // Interrupted replacement and corrupt-primary metadata recover the previous generation.
    const auto meta=root/"_PROFILES/slot1/profile.dat";auto previous=read(meta.string()+".previous");assert(!previous.empty());fs::remove(meta);
    ProfileStore recover;assert(recover.Open(root.u8string()));assert(recover.Get(0).name=="Original progress");write(meta,"corrupt");assert(recover.Open(root.u8string()));
    const auto game=root/"atomic/save.xsv";assert(AtomicWriteFile(game.u8string(),"FIRST",5));write(game.string()+".pending","INCOMPLETE");assert(read(game)=="FIRST");assert(AtomicWriteFile(game.u8string(),"SECOND",6));assert(read(game)=="SECOND"&&read(game.string()+".previous")=="FIRST");
    fs::remove(game);assert(RecoverAtomicFile(game.u8string())&&read(game)=="FIRST");
    for(unsigned i=1;i<4;++i){unsigned value=99;auto bytes=read(fs::u8path(profiles.SaveDirectory(i))/"save.xsv");assert(bytes.size()==4);std::memcpy(&value,bytes.data(),4);assert(value==i);}
    assert(read(root/"_SAVES/nested/save.xsv")==original);
    // A power interruption after committing the copied directory but before
    // profile metadata must verify every byte before completing registration.
    for(bool corrupt:{false,true}){
        auto recovery=root/(corrupt?"resume-corrupt":"resume-valid");
        write(recovery/"_SAVES/progress.xsv","ORIGINAL");
        write(recovery/"_PROFILES/slot1/_SAVES/progress.xsv",corrupt?"CHANGED":"ORIGINAL");
        write(recovery/"_PROFILES/slot1/migration.ready","verified legacy copy v1\n");
        ProfileStore interrupted;assert(interrupted.Open(recovery.u8string()));
        assert(interrupted.MigrateLegacy((recovery/"_SAVES").u8string())!=corrupt);
        assert(read(recovery/"_SAVES/progress.xsv")=="ORIGINAL");
        assert(interrupted.Get(0).present!=corrupt);
    }
    std::cout<<"{\"passed\":true,\"input_states\":"<<inputChecks<<",\"independent_profiles\":4,\"legacy_copy_verified\":true,\"interrupted_write_recovery\":true,\"hardware_tested\":false}\n";
}
