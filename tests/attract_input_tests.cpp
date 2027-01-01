#include "runtime/platform/attract_input.h"
#include "runtime/platform/unified_input.h"
#include <array>
#include <cassert>
#include <cstdio>
using namespace tj::platform;
static std::array<uint8_t,24> packet(uint64_t buttons){
 std::array<uint8_t,24> s{};if(buttons&Plus)s[4]=16;
 UnifiedInput input;input.MapGuest(0,0,7,false,false,true);
 WriteXboxAnalog(input.MapGuest(0,buttons,7,false,false,true),buttons,s.data()+6);return s;
}
int main(){unsigned cases=0;
 for(unsigned mode=0;mode<256;++mode)for(unsigned family=0;family<256;++family){
  AttractInput a;auto neutral=packet(0);a.Apply(0,0,mode,family,false,1,neutral.data());auto p=packet(A);const auto old=p;
  const bool applied=a.Apply(0,A,mode,family,false,1,p.data());assert(applied==(mode==7&&family==5));
  assert(p==(applied?packet(Plus):old));++cases;
 }
 AttractInput a;
 for(unsigned port=0;port<4;++port){auto s=packet(A);assert(!a.Apply(port,A,7,5,false,1,s.data())); // held on entry
  s=packet(0);assert(!a.Apply(port,0,7,5,false,1,s.data()));
  for(unsigned n=0;n<10;++n){s=packet(A);assert(a.Apply(port,A,7,5,false,1,s.data()));assert(s==packet(Plus));}
  s=packet(A);assert(!a.Apply(port,A,7,5,true,1,s.data()));assert(!a.Apply(port,A,7,5,false,1,s.data()));
  s=packet(0);a.Apply(port,0,7,5,false,1,s.data());s=packet(A);assert(a.Apply(port,A,7,5,false,1,s.data()));
  s=packet(A);assert(!a.Apply(port,A,7,5,false,2,s.data())); // reconnect: release first
  s=packet(0);a.Apply(port,0,7,5,false,2,s.data());s=packet(A);assert(a.Apply(port,A,7,5,false,2,s.data()));
  s=packet(Plus);const auto plus=s;assert(!a.Apply(port,Plus,7,5,false,2,s.data()));assert(s==plus);
  s=packet(A);assert(!a.Apply(port,A,7,0,false,2,s.data()));assert(s==packet(A)); // ordinary combat preserved
 }
 std::printf("{\"passed\":true,\"mode_family_cases\":%u,\"ports\":4,\"A_packet_equals_original_Plus_packet\":true,\"entry_and_reconnect_release_gate\":true,\"gameplay_and_plus_unchanged\":true,\"hardware_tested\":false}\n",cases);
}
