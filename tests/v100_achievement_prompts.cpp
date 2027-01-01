#include "runtime/platform/tour_ui.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <cstdio>
int main(int argc,char**argv){
 assert(argc==3);std::ifstream file(argv[2],std::ios::binary);std::vector<uint8_t> metrics((std::istreambuf_iterator<char>(file)),{});
 tj::platform::tui::Atlas atlas;assert(tj::platform::tui::BuildAtlas(argv[1],metrics.data(),metrics.size(),atlas));
 using namespace tj::platform::tui;Canvas c(&atlas);
 Hints(c,{{SpButtonB,"BACK",HintLeft},{SpWhite,"L/R PAGE"}},kMenuHintY);
 const auto&r=atlas.r[SpButtonB];unsigned buttons=0;
 for(const auto&q:c.q)if(std::fabs(q.u0-r.u0)<.00001f&&std::fabs(q.v0-r.v0)<.00001f&&std::fabs(q.u1-r.u1)<.00001f&&std::fabs(q.v1-r.v1)<.00001f){
  assert(std::fabs(q.w-q.h)<.001&&std::fabs(q.h*(r.prompt.y1-r.prompt.y0)/r.h-41)<.001);assert(std::fabs(q.y+q.h*(r.prompt.y0+r.prompt.y1)/(2*r.h)-kMenuHintY)<.001);++buttons;
 }
 assert(buttons==1);
 Canvas board(&atlas);Hints(board,{{SpButtonB,"BACK",HintLeft},{SpButtonX,"SIMULATE ALL CPU MATCHES",HintCenter},{SpButtonA,"PLAY NEXT MATCH",HintRight}},690);
 unsigned boardButtons=0;
 for(const auto&q:board.q)for(auto icon:{SpButtonA,SpButtonB,SpButtonX}){const auto&b=atlas.r[icon];if(std::fabs(q.u0-b.u0)<.00001f&&std::fabs(q.v0-b.v0)<.00001f&&std::fabs(q.u1-b.u1)<.00001f&&std::fabs(q.v1-b.v1)<.00001f){assert(std::fabs(q.w-q.h)<.001&&std::fabs(q.h*(b.prompt.y1-b.prompt.y0)/b.h-41)<.001);++boardButtons;}}
 assert(boardButtons==3);
 for(unsigned id=SpButtonA;id<=SpDpad;++id)for(float size:{16.f,30.f,45.f,80.f})for(float scale:{.5f,1.f,1.5f}){
  Canvas test(&atlas);test.View(scale,0,0);test.Sprite(id,100,100,size,size*.4f);assert(test.q.size()==1);
  const auto&q=test.q[0];const auto&s=atlas.r[id].prompt;
  assert(std::fabs(q.w*(s.x1-s.x0)/s.w-41)<1&&std::fabs(q.h*(s.y1-s.y0)/s.h-41)<.001);
 }
 std::puts("PASS production achievement/board and every A/B/X/Y/D-pad atlas sprite: 41px visible square ink, 4 requested sizes, 3 view scales; no squashing");
}
