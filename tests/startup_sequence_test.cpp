#include "runtime/platform/startup_sequence.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
static void Check(bool ok,const char* why){if(!ok){std::fprintf(stderr,"FAIL %s\n",why);std::exit(1);}}
int main(int argc,char**argv){
    Check(argc>=2,"supply startup.bin");std::ifstream file(argv[1],std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)),{});Check(!bytes.empty(),"read pack");
    tj::platform::StartupSequence seq;Check(seq.Open(bytes.data(),bytes.size()),seq.Error());bool changed=false;
    Check(seq.DurationMs()==8000,"8 second duration");
    if(argc==2){
#ifdef _WIN32
        _setmode(_fileno(stdout),_O_BINARY);
#endif
        for(unsigned i=0;i<240;++i){Check(seq.Advance(i*1000/30,&changed),seq.Error());Check(changed,"expected frame");
            const auto&image=seq.Image();Check(image.ok&&image.width==1280&&image.height==720,"frame dimensions");
            Check(std::fwrite(image.rgba.data(),4,image.rgba.size(),stdout)==image.rgba.size(),"write native pixels");}
        Check(seq.FramesDecoded()==240,"all authored frames decoded");return 0;
    }
    Check(seq.Advance(0,&changed)&&changed,"first frame");Check(seq.Advance(1,&changed)&&!changed,"same frame reused");
    Check(seq.Advance(8000,&changed)&&changed&&seq.FramesDecoded()==240,"catch up skipped frames");
    Check(seq.Advance(9000,&changed)&&!changed,"past end holds last frame");
    for(size_t n=0;n<24;++n)Check(!seq.Open(bytes.data(),n),"short header accepted");
    for(size_t n:{size_t(24),size_t(39),bytes.size()-1})Check(!seq.Open(bytes.data(),n),"truncated sequence accepted");
    const auto flip=[&](size_t pos){bytes[pos]^=0xFF;bool accepted=seq.Open(bytes.data(),bytes.size());bytes[pos]^=0xFF;return accepted;};
    Check(!flip(0),"bad magic");Check(!flip(8),"bad dimensions");Check(!flip(16),"bad duration");
    Check(!flip(24),"first frame must start at zero");Check(!flip(28),"first rectangle must be full");
    const size_t qoi=40;Check(!flip(qoi),"bad QOI magic");Check(!flip(qoi+4),"bad QOI dimensions");
    const auto artificial=[&](std::vector<uint8_t> payload){
        std::vector<uint8_t> one(bytes.begin(),bytes.begin()+40);one[20]=1;one[21]=one[22]=one[23]=0;
        const uint32_t n=(uint32_t)payload.size();for(unsigned j=0;j<4;++j)one[36+j]=(uint8_t)(n>>(j*8));
        one.insert(one.end(),payload.begin(),payload.end());return one;
    };
    for(const std::vector<uint8_t>& opcode:std::vector<std::vector<uint8_t>>{{0xFE,1},{0xFF,1,2},{0x80},{0xC0}}){
        std::vector<uint8_t> payload(bytes.begin()+qoi,bytes.begin()+qoi+14);
        payload.insert(payload.end(),opcode.begin(),opcode.end());payload.insert(payload.end(),7,0);payload.push_back(1);
        auto one=artificial(payload);Check(seq.Open(one.data(),one.size()),"malformed opcode fixture header");
        Check(!seq.Advance(0,&changed),"truncated QOI opcode accepted");
    }
    { // Every alpha/channel is decoded in production, including the RGBA opcode.
        std::vector<uint8_t> payload(bytes.begin()+qoi,bytes.begin()+qoi+14);payload[12]=4;
        payload.insert(payload.end(),{0xFF,1,2,3,127});size_t remaining=1280*720-1;
        while(remaining){const size_t run=remaining<62?remaining:62;payload.push_back(uint8_t(0xC0| (run-1)));remaining-=run;}
        payload.insert(payload.end(),7,0);payload.push_back(1);auto one=artificial(payload);
        Check(seq.Open(one.data(),one.size())&&seq.Advance(0,&changed),"valid RGBA frame");
        for(uint32_t pixel:seq.Image().rgba)Check(pixel==0x7F010203,"RGBA color mismatch");
        // Extra encoded pixels and oversized runs must fail without crossing the frame.
        payload.insert(payload.end()-8,0xC0);one=artificial(payload);
        Check(seq.Open(one.data(),one.size())&&!seq.Advance(0,&changed),"extra QOI pixel accepted");
        payload.erase(payload.end()-9);payload[payload.size()-9]=0xFD;one=artificial(payload);
        Check(seq.Open(one.data(),one.size())&&!seq.Advance(0,&changed),"oversized QOI run accepted");
    }
    uint32_t seed=0x574F5457;unsigned checked=0;
    for(unsigned i=0;i<256;++i){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;const size_t pos=seed%bytes.size();
        const uint8_t old=bytes[pos];bytes[pos]^=uint8_t(seed>>24)|1;
        if(seq.Open(bytes.data(),bytes.size()))seq.Advance(i%32?0:8000,&changed);
        bytes[pos]=old;++checked;
    }
    Check(seq.Open(bytes.data(),bytes.size())&&seq.Advance(8000,&changed),"clean reuse after corruption");
    std::printf("PASS startup timing, frame reuse/catch-up, truncation/header bounds, %u mutated streams, clean reopen\n",checked);
}
