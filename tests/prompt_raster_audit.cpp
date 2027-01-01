#include "runtime/platform/tour_ui.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
using namespace tj::platform;
static std::map<unsigned,tj::assets::DecodedTexture> textures;
static std::vector<MenuQuad> quads;
static unsigned checks=0;
static void check(const MenuQuad&q,unsigned width,const tj::assets::DecodedTexture&t){
 const float scale=width/1280.f;
 int x0=99999,x1=-1,y0=99999,y1=-1;
 auto alpha=[&](int x,int y){x=std::clamp(x,0,t.width-1);y=std::clamp(y,0,t.height-1);return float(t.rgba[(size_t)y*t.width+x]>>24);};
 for(int y=(int)std::floor(q.y*scale);y<(int)std::ceil((q.y+q.h)*scale);++y)
 for(int x=(int)std::floor(q.x*scale);x<(int)std::ceil((q.x+q.w)*scale);++x){
  const float u=q.u0+(q.u1-q.u0)*((x+.5f)/scale-q.x)/q.w,v=q.v0+(q.v1-q.v0)*((y+.5f)/scale-q.y)/q.h;
  const float tx=u*t.width-.5f,ty=v*t.height-.5f;const int a=(int)std::floor(tx),b=(int)std::floor(ty);const float fx=tx-a,fy=ty-b;
  const float value=(alpha(a,b)*(1-fx)+alpha(a+1,b)*fx)*(1-fy)+(alpha(a,b+1)*(1-fx)+alpha(a+1,b+1)*fx)*fy;
  if(value>=16){x0=std::min(x0,x);x1=std::max(x1,x);y0=std::min(y0,y);y1=std::max(y1,y);}
 }
 const int w=x1-x0+1,h=y1-y0+1;
 if(std::abs(w-h)>1||std::fabs(h-41*scale)>2){std::fprintf(stderr,"bad raster %ux: ink=%dx%d expected=%.2f quad=%.2fx%.2f\n",width,w,h,41*scale,q.w,q.h);std::abort();}
 ++checks;
}
int main(int argc,char**argv){assert(argc==3);std::ifstream f(argv[2],std::ios::binary);std::vector<uint8_t> metrics((std::istreambuf_iterator<char>(f)),{});
 tui::Atlas atlas;assert(tui::BuildAtlas(argv[1],metrics.data(),metrics.size(),atlas));const auto image=atlas.Texture();
 for(unsigned id=tui::SpButtonA;id<=tui::SpDpad;++id)for(float size:{16.f,30.f,45.f,80.f})for(float view:{.5f,1.f,1.5f}){
  tui::Canvas c(&atlas);c.View(view,0,0);c.Sprite(id,180,180,size,size*.4f);assert(c.q.size()==1);
  for(unsigned width:{640u,1280u,1920u})check(c.q.front(),width,image);
 }
 assert(ConfigureHostMenu(argv[1],metrics.data(),metrics.size(),[](unsigned slot,const tj::assets::DecodedTexture&t){textures[slot]=t;return true;},[](const std::vector<MenuQuad>&q){quads=q;}));
 for(const char* name:{"SAVE PROFILES","OPTIONS","DIFFICULTY","PROFILE NAME"}){
  assert(DrawHostMenu(name,{"ONE","TWO","THREE"},1,"",{{'B',"BACK",2},{'Y',"RENAME",0},{'A',"SELECT",1}}));
  unsigned icons=0;for(const auto&q:quads)if(q.texture==2&&q.u0*512>256&&q.w<100){++icons;for(unsigned width:{640u,1280u,1920u})check(q,width,textures[2]);}assert(icons==3);
 }
 std::vector<MenuQuad> achievementFooter;assert(AppendHostMenuHints(achievementFooter,{{'B',"BACK",2},{0,"L/R PAGE",0}}));
 unsigned achievementIcons=0;for(const auto&q:achievementFooter)if(q.texture==2&&q.u0*512>256&&q.w<100){++achievementIcons;for(unsigned width:{640u,1280u,1920u})check(q,width,textures[2]);}assert(achievementIcons==1);
 std::printf("{\"passed\":true,\"raster_checks\":%u,\"method\":\"production atlas and host menu quads, bilinear texture sampling, alpha threshold 16\",\"widths\":[640,1280,1920],\"visible_height_at_720p\":41,\"max_aspect_error_pixels\":1,\"hardware_tested\":false}\n",checks);
}
