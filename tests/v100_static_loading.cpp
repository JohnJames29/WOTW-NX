#include "runtime/platform/host_menu.h"
#include <cassert>
#include <cstdio>
int main(int argc,char**argv){assert(argc==3);
 auto t=tj::platform::LoadNamedMenuTexture(std::string(argv[1])+"/GFX/FE/LOAD_ENB.xmf","LENB");
 assert(t.ok&&t.width==512&&t.height==512&&t.rgba.size()==512*512);
 FILE* f=std::fopen(argv[2],"wb");assert(f);
 for(uint32_t c:t.rgba){uint8_t p[]={uint8_t(c>>16),uint8_t(c>>8),uint8_t(c),uint8_t(c>>24)};assert(std::fwrite(p,1,4,f)==4);}
 assert(std::fclose(f)==0);std::puts("PASS production static cover: original LENB texture decoded at original dimensions; unchanged RGBA exported for independent comparison");
}
