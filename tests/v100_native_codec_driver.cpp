#include "xmf_compat.h"
#include <fstream>
#include <iostream>
#include <iterator>
wotw_setup::Bytes load(const char* p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
int main(int n,char** a){
    if(n!=2&&n!=4)return 2;
    try{auto b=load(a[1]);wotw_setup::inspect_xmf(b);
        if(n==4){auto out=wotw_setup::convert_retail_arena(b,load(a[2]));std::ofstream f(a[3],std::ios::binary);f.write((const char*)out.data(),out.size());if(!f)return 3;}
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what();return 1;}
}
