// Browser ABI around the existing, unchanged production XMF validator/converter.
#include "xmf_compat.h"
#include <exception>
#include <string>
#include "runtime/platform/host_menu.h"
#include <cstdio>
static wotw_setup::Bytes result;
static std::string error;
static unsigned previewWidth=0,previewHeight=0;
extern "C" {
int inspect_asset(const unsigned char* data,unsigned size){
    result.clear();error.clear();
    try{wotw_setup::inspect_xmf({data,data+size});return 1;}
    catch(const std::exception& e){error=e.what();return 0;}
}
int convert_arena(const unsigned char* data,unsigned size,const unsigned char* kitchen,unsigned kitchenSize){
    result.clear();error.clear();
    try{result=wotw_setup::convert_retail_arena({data,data+size},{kitchen,kitchen+kitchenSize});return 1;}
    catch(const std::exception& e){error=e.what();return 0;}
}
int normalize_arena(const unsigned char* data,unsigned size,const unsigned char* kitchen,unsigned kitchenSize){
    result.clear();error.clear();
    try{result=wotw_setup::convert_retail_arena({data,data+size},{kitchen,kitchen+kitchenSize});return 1;}
    catch(const std::exception& e){
        if(std::string(e.what())=="arena already contains MEAT"){result.assign(data,data+size);return 1;}
        error=e.what();return 0;
    }
}
const unsigned char* result_data(){return result.data();}
unsigned result_size(){return result.size();}
const char* result_error(){return error.c_str();}
int preview_image(const unsigned char* data,unsigned size){
    result.clear();error.clear();previewWidth=previewHeight=0;
    if(size>16*1024*1024){error="Loading art exceeds the supported container size";return 0;}
    FILE* f=std::fopen("/preview.xmf","wb");if(!f){error="Cannot open preview buffer";return 0;}
    const bool written=std::fwrite(data,1,size,f)==size;std::fclose(f);
    if(!written){std::remove("/preview.xmf");error="Cannot write preview buffer";return 0;}
    const auto image=tj::platform::LoadNamedMenuTexture("/preview.xmf","LENB");std::remove("/preview.xmf");
    if(!image.ok){error="No supported loading artwork found";return 0;}
    previewWidth=image.width;previewHeight=image.height;result.resize(image.rgba.size()*4);
    for(size_t i=0;i<image.rgba.size();++i){const auto p=image.rgba[i];result[i*4]=p>>16;result[i*4+1]=p>>8;result[i*4+2]=p;result[i*4+3]=p>>24;}
    return 1;
}
unsigned preview_width(){return previewWidth;}
unsigned preview_height(){return previewHeight;}
}
