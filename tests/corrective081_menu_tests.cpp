#include "runtime/platform/host_menu.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <cmath>
#include <cstring>
using namespace tj::platform;
static std::filesystem::path output;static unsigned uploads=0,frames=0;static size_t quads=0;
static bool upload(unsigned slot,const tj::assets::DecodedTexture& t){
    assert(t.ok&&t.width>0&&t.height>0);++uploads;
    std::ofstream f(output/("texture"+std::to_string(slot)+".argb"),std::ios::binary);
    f.write((char*)&t.width,4);f.write((char*)&t.height,4);f.write((char*)t.rgba.data(),t.rgba.size()*4);return bool(f);
}
static void draw(const std::vector<MenuQuad>& q){++frames;quads+=q.size();
    for(auto&v:q){assert(std::isfinite(v.x)&&std::isfinite(v.y)&&v.w>0&&v.h>0);assert(v.texture==1||v.texture==2);
        assert(v.u0>=0&&v.v0>=0&&v.u1<=1&&v.v1<=1);assert(v.x>=0&&v.y>=0&&v.x+v.w<=1281&&v.y+v.h<=721);}
    if(frames==1){std::ofstream f(output/"profile-quads.bin",std::ios::binary);f.write((char*)q.data(),q.size()*sizeof(MenuQuad));}
}
int main(int argc,char**argv){assert(argc==4);output=argv[3];std::filesystem::create_directories(output);
    uint8_t metrics[0x26C];std::ifstream f(argv[2],std::ios::binary);f.seekg(0xF6400);f.read((char*)metrics,sizeof metrics);assert(f.gcount()==sizeof metrics);
    assert(!DrawHostMenu("SAVE PROFILES",{"EMPTY"},0,"A SELECT"));
    assert(ConfigureHostMenu(argv[1],metrics,sizeof metrics,upload,draw));assert(uploads==2);
    const std::vector<std::string> profiles={"PROFILE 1   ORIGINAL PROGRESS","PROFILE 2   JOHN","PROFILE 3   EMPTY - CREATE PROFILE","PROFILE 4   EMPTY - CREATE PROFILE","RETURN TO TITLE"};
    for(unsigned i=0;i<500;++i)assert(DrawHostMenu("SAVE PROFILES",profiles,i%5,"A SELECT   B BACK   Y RENAME"));
    assert(DrawControllerHint("CONTROLLERS: L + R + MINUS"));assert(uploads==2&&frames==501);
    // Real loader with corrupt/truncated copies. No installed original is edited.
    auto path=std::filesystem::path(argv[1])/"GFX/FE/BG1.xmf";std::ifstream in(path,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(in)),{});
    unsigned rejects=0;for(auto length:{0u,55u,100u,191u}){auto p=output/("short"+std::to_string(length)+".xmf");std::ofstream o(p,std::ios::binary);o.write(bytes.data(),length);o.close();assert(!LoadNamedMenuTexture(p.string(),"BG10").ok);++rejects;}
    for(auto at:{12u,36u,40u,148u}){auto copy=bytes;std::memset(copy.data()+at,0xFF,4);auto p=output/("bad"+std::to_string(at)+".xmf");std::ofstream o(p,std::ios::binary);o.write(copy.data(),copy.size());o.close();assert(!LoadNamedMenuTexture(p.string(),"BG10").ok);++rejects;}
    DestroyHostMenu();assert(!DrawControllerHint("NO DRAW"));
    std::printf("{\"passed\":true,\"original_font_and_background\":true,\"frames\":%u,\"quads\":%zu,\"corrupt_assets_rejected\":%u,\"switch_verified\":false}\n",frames,quads,rejects);
}
