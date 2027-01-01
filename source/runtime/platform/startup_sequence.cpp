#include "startup_sequence.h"
#include <cstring>

namespace tj::platform {
namespace {
uint16_t U16(const uint8_t* p) { return p[0]|uint16_t(p[1])<<8; }
uint32_t U32(const uint8_t* p) { return U16(p)|uint32_t(U16(p+2))<<16; }
uint32_t BE32(const uint8_t* p) { return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3]; }
}
bool StartupSequence::Open(const uint8_t* data,size_t bytes) {
    data_=nullptr;bytes_=0;decoded_=0;next_=24;image_={};duration_=0;error_="invalid sequence";
    if(!data||bytes<24||std::memcmp(data,"WTCRT01\0",8))return false;
    const uint32_t w=U32(data+8),h=U32(data+12),duration=U32(data+16),count=U32(data+20);
    if(w!=1280||h!=720||duration!=8000||!count||count>1000)return Fail("invalid sequence dimensions/timing");
    size_t p=24;uint32_t previous=0;
    for(uint32_t i=0;i<count;++i){
        if(bytes-p<16)return Fail("truncated frame record");
        const uint32_t ms=U32(data+p),x=U16(data+p+4),y=U16(data+p+6),fw=U16(data+p+8),fh=U16(data+p+10),n=U32(data+p+12);
        if(ms>=duration||(i&&ms<=previous)||(!i&&ms!=0))return Fail("invalid frame order");
        if(x>w||y>h||fw>w-x||fh>h-y||bool(fw)!=bool(fh)||bool(fw)!=bool(n))return Fail("invalid frame rectangle");
        if(!i&&(x||y||fw!=w||fh!=h))return Fail("missing full first frame");
        p+=16;if(n>bytes-p)return Fail("truncated frame pixels");
        if(n&&(n<22||std::memcmp(data+p,"qoif",4)||BE32(data+p+4)!=fw||BE32(data+p+8)!=fh||
            (data[p+12]!=3&&data[p+12]!=4)||data[p+13]>1))return Fail("invalid QOI header");
        previous=ms;p+=n;
    }
    if(p!=bytes)return Fail("unexpected sequence tail");
    data_=data;bytes_=bytes;count_=count;duration_=duration;image_.width=w;image_.height=h;
    image_.rgba.assign(size_t(w)*h,0xFF000000);error_="";return true;
}
bool StartupSequence::Frame(const uint8_t* record){
    const uint32_t x=U16(record+4),y=U16(record+6),w=U16(record+8),h=U16(record+10),n=U32(record+12);
    if(!n)return true;
    const uint8_t* d=record+16;size_t p=14;const size_t end=n-8,total=size_t(w)*h;
    const uint8_t marker[8]={0,0,0,0,0,0,0,1};if(std::memcmp(d+end,marker,8))return Fail("invalid QOI end marker");
    uint32_t index[64]{};uint8_t r=0,g=0,b=0,a=255;size_t run=0;
    for(size_t i=0;i<total;++i){
        if(run)--run;
        else{
            if(p>=end)return Fail("truncated QOI opcode");
            const uint8_t c=d[p++];
            if(c==0xFE){if(end-p<3)return Fail("truncated QOI RGB");r=d[p++];g=d[p++];b=d[p++];}
            else if(c==0xFF){if(end-p<4)return Fail("truncated QOI RGBA");r=d[p++];g=d[p++];b=d[p++];a=d[p++];}
            else if((c>>6)==0){const uint32_t v=index[c];a=v>>24;r=v>>16;g=v>>8;b=v;}
            else if((c>>6)==1){r+=((c>>4)&3)-2;g+=((c>>2)&3)-2;b+=(c&3)-2;}
            else if((c>>6)==2){if(p>=end)return Fail("truncated QOI luma");const uint8_t c2=d[p++];const int dg=(c&63)-32;r+=dg-8+(c2>>4);g+=dg;b+=dg-8+(c2&15);}
            else {run=c&63;if(run>=total-i)return Fail("QOI run exceeds rectangle");}
            index[(r*3+g*5+b*7+a*11)%64]=uint32_t(a)<<24|uint32_t(r)<<16|uint32_t(g)<<8|b;
        }
        image_.rgba[(y+i/w)*image_.width+x+i%w]=uint32_t(a)<<24|uint32_t(r)<<16|uint32_t(g)<<8|b;
    }
    if(p!=end||run)return Fail("QOI pixel count mismatch");
    return true;
}
bool StartupSequence::Advance(uint32_t elapsedMs,bool* changed){
    if(changed)*changed=false;
    if(!data_||*error_)return false;
    while(decoded_<count_&&U32(data_+next_)<=elapsedMs){
        if(!Frame(data_+next_)){image_.ok=false;return false;}
        next_+=16+U32(data_+next_+12);++decoded_;
        image_.ok=true;if(changed)*changed=true;
    }
    return true;
}
} // namespace tj::platform
