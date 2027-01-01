#include "../tools/windows_setup/xmf_compat.h"
#include <fstream>
#include <iterator>
#include <iostream>
wotw_setup::Bytes read(const char* path) {
    std::ifstream f(path,std::ios::binary);
    if (!f) throw std::runtime_error("Cannot read fixture");
    return {std::istreambuf_iterator<char>(f),{}};
}
int main(int argc,char** argv) {
    try {
        if (argc<2) return 2;
        auto bytes=read(argv[1]); auto x=wotw_setup::inspect_xmf(bytes);
        std::cout<<x.instances<<" instances, "<<x.objects<<" objects, "<<x.materials<<" materials, "<<x.textures<<" textures\n";
        if (argc==4) {
            auto result=wotw_setup::convert_retail_arena(bytes,read(argv[2]));
            std::ofstream f(argv[3],std::ios::binary);
            if (!f.write(reinterpret_cast<const char*>(result.data()),result.size())) return 3;
        }
        return 0;
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
