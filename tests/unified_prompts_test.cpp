#include "runtime/platform/unified_prompts.h"
#include <cassert>
#include <cstdio>
int main(){
 using namespace tj::platform;using namespace nxci;
 UnifiedInput input;const uint64_t physical[]={kSwA,kSwB,kSwX,kSwY};
 for(unsigned port=0;port<4;++port)for(bool gameplay:{false,true}){
  input.Map(port,0,gameplay);
  for(int original=0;original<4;++original){
   for(size_t n:{size_t(1024),size_t(1280),size_t(1344)})assert(UnifiedPromptSource(kUnifiedPromptPixels[original],n,15,32,32)==original);
   const int icon=UnifiedPromptPhysical(input,port,original);assert(icon>=0);
   assert(input.Map(port,physical[icon],gameplay)&Bit(static_cast<OrigButton>(original)));
   input.Map(port,0,gameplay);
  }
 }
 input.Map(0,0,true);input.Map(0,kSwB,true);input.Map(0,kSwB,false);
 assert(UnifiedPromptPhysical(input,0,0)==1);input.Map(0,0,false);assert(UnifiedPromptPhysical(input,0,0)==0);
 auto bytes=std::array<uint8_t,1344>{};std::memcpy(bytes.data(),kUnifiedPromptPixels[0],bytes.size());bytes[9]^=1;
 assert(UnifiedPromptSource(bytes.data(),bytes.size(),15,32,32)<0);
 assert(UnifiedPromptSource(kUnifiedPromptPixels[0],1023,15,32,32)<0);
 assert(UnifiedPromptSource(kUnifiedPromptPixels[0],1344,14,32,32)<0);
 assert(UnifiedPromptSource(kUnifiedPromptPixels[0],1344,15,64,32)<0);
 std::puts("PASS production prompt recognition and input agreement: four slots, both contexts, held transition, unknown-art rejection");
}
