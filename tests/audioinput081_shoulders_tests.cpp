#include "runtime/platform/gameplay_shoulders.h"
#include <cassert>
#include <cstdio>
using namespace tj::platform;
int main(){
 unsigned checks=0;
 for(unsigned style:{1u,2u,4u})for(unsigned m=0;m<16;++m){
  GameplayShoulders s;uint64_t b=0;if(m&1)b|=L;if(m&2)b|=R;if(m&4)b|=ZL;if(m&8)b|=ZR;
  auto out=s.Apply(b|A|B|X|Y,b,style,1,1);
  assert((out&(A|B|X|Y))==(A|B|X|Y));assert(bool(out&L)==bool(m&1));assert(bool(out&ZR)==bool(m&2));
  assert(bool(out&R)==((m&12)==12));assert(!(out&ZL));++checks;
 }
 for(unsigned style:{8u,16u}){
  const uint64_t sl=style==8?LeftSL:RightSL,sr=style==8?LeftSR:RightSR;
  for(unsigned lead=0;lead<80;++lead)for(bool rightFirst:{false,true}){
   GameplayShoulders s;uint64_t frame=0;
   auto step=[&](uint64_t raw){auto o=OrientController({raw,0,0,0,0,style,true});auto b=s.Apply(o.buttons,raw,style,1,++frame);assert((b&(L|R|ZR))!=(L|R|ZR));++checks;return b;};
   assert(!step(0));for(unsigned i=0;i<lead;++i){auto b=step(rightFirst?sr:sl);assert(!(b&L));assert(bool(b&ZR)==rightFirst);}
   for(unsigned i=0;i<20;++i){auto b=step(sl|sr);assert((b&(L|R|ZR))==R);}
   for(unsigned i=0;i<5;++i)assert(!(step(rightFirst?sl:sr)&(L|R|ZR)));
   assert(!step(0));assert(!step(sl));auto tag=step(0);assert((tag&(L|R|ZR))==L);
   // Repeated GetState in the same frame observes one stable guest edge.
   assert(s.Apply(0,0,style,1,frame)&L);assert(!step(0));
   assert(step(sr)&ZR);assert(step(sr)&ZR);assert(!step(0));
   step(sl);assert(!(s.Apply(0,0,style,2,++frame)&L)); // no pending tag crosses reassignment
  }
 }
 // Independent shoulder histories for multiple sideways human players.
 GameplayShoulders s[4];
 for(unsigned frame=0;frame<100000;++frame)for(unsigned i=0;i<4;++i){
  unsigned style=i&1?16:8;uint64_t sl=style==8?LeftSL:RightSL,sr=style==8?LeftSR:RightSR;
  auto mode=(frame+i*3)%7;uint64_t raw=mode==0?sl:mode==1?sl|sr:mode==2?sr:0;
  auto b=s[i].Apply(0,raw,style,1,frame);assert(!(b&L));++checks;
 }
 std::printf("{\"passed\":true,\"checks\":%u,\"left_right_orientation_masks\":true,\"delayed_chord_no_tag\":true,\"block_immediate\":true,\"partial_release_consumed\":true,\"four_independent_slots\":true,\"tag_on_solo_release\":true,\"physical_controllers_verified\":false}\n",checks);
}
