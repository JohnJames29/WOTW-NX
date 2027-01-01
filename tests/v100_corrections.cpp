#include "runtime/platform/unified_prompts.h"
#include "runtime/platform/boot_progress.h"
#include "runtime/platform/title_prompt.h"
#include "runtime/platform/render_geometry.h"
#include "runtime/assets/xmf_texture.h"
#include <cassert>
#include <cstdio>
int main(){using namespace tj::platform;
 for(int id=0;id<5;++id){auto image=tj::assets::DecodeDxtPixels(kUnifiedPromptPixels[id],1344,15,32,32);
  const auto measured=MeasurePrompt(image.rgba.data(),32,32),known=UnifiedPromptShape(id);
  assert(measured.x0==known.x0&&measured.x1==known.x1&&measured.y0==known.y0&&measured.y1==known.y1);
  for(float oldW:{15.f,45.f,100.f})for(float oldH:{12.f,45.f,80.f})for(float y:{60.f,360.f,644.f}){
   RenderVertex v[4];float xs[]={100,100+oldW,100+oldW,100},ys[]={y,y,y+oldH,y+oldH};
   for(int i=0;i<4;++i)v[i]={xs[i]/640-1,1-ys[i]/360,0,1,float(i==1||i==2),float(i>=2),0};
   assert(NormalizePromptVertices(v,4,6,known)==1);
   const float w=(v[1].x-v[0].x)*640,h=(v[0].y-v[2].y)*360;
   const float originalAspect=(known.x1-known.x0)/(known.y1-known.y0);
   assert(std::fabs(w*(known.x1-known.x0)/32-41*originalAspect)<.001f&&std::fabs(h*(known.y1-known.y0)/32-41)<.001f);
   assert(std::fabs(360-v[0].y*360+h*(known.y0+known.y1)/64-(y+oldH/2))<.001f);
   RenderVertex tri[]={v[0],v[1],v[2],v[0],v[2],v[3]};assert(NormalizePromptVertices(tri,6,5,known)==1);
   tri[0].u=.5f;tri[3].u=.5f;tri[5].u=.5f;assert(NormalizePromptVertices(tri,6,5,known)==0);
  }
 }
 BootProgress p;assert(p.Fraction()==0);
 for(unsigned i=1;i<=9;++i){assert(p.Complete((BootStep)i));assert(std::fabs(p.Fraction()-i/9.f)<.000001f);assert(!p.Complete((BootStep)(i-1)));
 }
 assert(p.Fraction()==1); // never elapsed-time/fake progress
 IntroHandoff handoff;assert(!handoff.Cover(0));handoff.Begin(10);assert(handoff.Cover(10));handoff.Rebase(12);assert(handoff.Cover(12));
 assert(!handoff.Cover(13));for(unsigned i=0;i<20;++i){handoff.Rebase(13+i);assert(!handoff.Cover(13+i));} // cannot replay at later loads
 char slots[128];std::memset(slots,0x55,sizeof slots);assert(InitializeTitleTextSlots(slots,sizeof slots));
 assert(std::strcmp(slots,"PRESS + / A")==0&&std::strcmp(slots+32,kTitlePrompt)==0);
 for(unsigned i=64;i<128;++i)assert(slots[i]==0x55); // difficulty strings are untouched
 assert(!InitializeTitleTextSlots(slots,63));
 for(unsigned lang=0;lang<8;++lang)for(unsigned index=0;index<228;++index)assert(TitleTextOverride(lang,index)==(lang<6&&(index==46||index==156)));
 for(unsigned lang=0;lang<6;++lang)for(bool demo:{false,true}){
  static const char* originals[]={"PRESS START BUTTON","APPUYEZ SUR LA\nTOUCHE START","START DR\xDC" "CKEN","PULSA EL BOT\xD3" "N START","PREMI START","DRUK OP START"};
  std::string s=originals[lang];if(lang==1&&demo)s="APPUYEZ SUR LA TOUCHE START";
  const auto at=s.find("START");for(const char* token:{"START","A","+","+ OR A","+ / A"}){
   auto text=s;text.replace(at,5,token);char r[255]{};std::memcpy(r,text.data(),text.size());
   assert(SetTitlePrompt(r,255,lang,demo));assert(std::strstr(r,"+ / A"));assert(SetTitlePrompt(r,255,lang,demo));
   if(lang==0)assert(std::strcmp(r,kTitlePrompt)==0);
  }
 }
 char invalid[255]="UNKNOWN ORIGINAL TEXT";assert(!SetTitlePrompt(invalid,255,0,false)&&std::strcmp(invalid,"UNKNOWN ORIGINAL TEXT")==0);
 char shortRecord[4]={'a','b','c','d'};assert(!SetTitlePrompt(shortRecord,4,0,false));
 std::puts("PASS real DDS alpha bounds, guest stretched quads/triangles, preserved centers, cropped-art rejection; one-shot CRT handoff across 20 later loads; runtime title slots/lookup and 60 localized input variants");
}
