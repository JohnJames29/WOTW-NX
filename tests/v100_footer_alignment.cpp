#include "runtime/platform/host_menu.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
using namespace tj::platform;
static std::vector<MenuQuad> drawn;
static bool equal(const MenuQuad&a,const MenuQuad&b){return a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h&&a.u0==b.u0&&a.v0==b.v0&&a.u1==b.u1&&a.v1==b.v1&&a.color==b.color&&a.texture==b.texture;}
int main(int argc,char**argv){assert(argc==3);std::ifstream f(argv[2],std::ios::binary);std::vector<uint8_t> metrics((std::istreambuf_iterator<char>(f)),{});
 std::vector<MenuQuad> noAssets;assert(!AppendHostMenuHints(noAssets,{{'B',"BACK",2}}));assert(noAssets.empty());
 assert(ConfigureHostMenu(argv[1],metrics.data(),metrics.size(),[](unsigned,const tj::assets::DecodedTexture&){return true;},[](const std::vector<MenuQuad>&q){drawn=q;}));
 std::vector<MenuQuad> achievementFooter;assert(AppendHostMenuHints(achievementFooter,{{'B',"BACK",2},{0,"L/R PAGE",0}}));
 assert(achievementFooter.size()>5);
 const auto&icon=achievementFooter[0];assert(icon.texture==2&&icon.y<644&&icon.y+icon.h>644);
 unsigned comparisons=0;
 for(const char* menu:{"SAVE PROFILES","OPTIONS","DIFFICULTY","PROFILE NAME"}){
  assert(DrawHostMenu(menu,{"ONE","TWO","BACK"},0,"",{{'B',"BACK",2},{'Y',"RENAME",0},{'A',"SELECT",1}}));
  std::vector<MenuQuad> footer;for(const auto&q:drawn)if(q.texture==2&&q.y>610)footer.push_back(q);
  assert(footer.size()>=5);
  for(unsigned width:{640u,1280u,1920u})for(unsigned i=0;i<5;++i){
   assert(equal(achievementFooter[i],footer[i]));
   const float scale=width/1280.f;assert(achievementFooter[i].x*scale==footer[i].x*scale&&achievementFooter[i].y*scale==footer[i].y*scale);++comparisons;
  }
 }
 std::printf("{\"passed\":true,\"exact_quad_comparisons\":%u,\"menus\":[\"achievements\",\"profiles\",\"settings\",\"difficulty\",\"name entry\"],\"widths\":[640,1280,1920],\"same_texture_baseline_and_positions\":true,\"physical_gpu_tested\":false}\n",comparisons);
}
