#include "disc_image.h"
#include <windows.h>
#include <bcrypt.h>
#include <cstdio>
#include <fstream>
#include <vector>
int main(int argc,char**argv){
 try{
  if(argc!=2)return 2;wotw_setup::DiscImageSource source(std::filesystem::u8path(argv[1]));
  BCRYPT_ALG_HANDLE alg{};if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return 3;
  for(const auto&e:std::filesystem::recursive_directory_iterator(source.Folder()))if(e.is_regular_file()){
   std::ifstream f(e.path(),std::ios::binary);std::vector<unsigned char>b((std::istreambuf_iterator<char>(f)),{});unsigned char hash[32];
   if(BCryptHash(alg,nullptr,0,b.data(),(ULONG)b.size(),hash,32)<0)return 4;
   std::printf("%s\t%zu\t",e.path().lexically_relative(source.Folder()).generic_u8string().c_str(),b.size());for(auto c:hash)std::printf("%02x",c);std::puts("");
  }BCryptCloseAlgorithmProvider(alg,0);return 0;
 }catch(const std::exception&e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
