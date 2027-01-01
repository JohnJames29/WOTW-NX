#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace tj::platform {
// Values follow libnx HidNpadButton. Keep this module independent of Horizon so
// the production mapping is also executable in native and ARM64 test harnesses.
enum Button : uint64_t { A=1,B=2,X=4,Y=8,LS=16,RS=32,L=64,R=128,ZL=256,ZR=512,
    Plus=1024,Minus=2048,Left=4096,Up=8192,Right=16384,Down=32768,
    LeftSL=1ull<<24,LeftSR=1ull<<25,RightSL=1ull<<26,RightSR=1ull<<27 };
struct ControllerSample { uint64_t buttons=0;int32_t lx=0,ly=0,rx=0,ry=0;uint32_t style=0;bool connected=false; };
inline int32_t ClampStick(int64_t value) { return (int32_t)std::max<int64_t>(-32768,std::min<int64_t>(32767,value)); }
inline ControllerSample OrientController(ControllerSample s) {
    const bool left=s.style==8, right=s.style==16;
    if(!left&&!right)return s;
    const uint64_t raw=s.buttons,stick=left?LS:RS;uint64_t out=(raw&stick)?LS:0;
    auto bit=[&](uint64_t before,uint64_t after){if(raw&before)out|=after;};
    if(left){bit(Down,A);bit(Left,B);bit(Right,X);bit(Up,Y);
        const int32_t x=s.lx;s.lx=ClampStick(-(int64_t)s.ly);s.ly=ClampStick(x);}
    else {bit(X,A);bit(A,B);bit(Y,X);bit(B,Y);
        const int32_t x=s.rx;s.lx=ClampStick(s.ry);s.ly=ClampStick(-(int64_t)x);}
    const uint64_t sl=left?LeftSL:RightSL,sr=left?LeftSR:RightSR;
    // SR = original RT/guard, SL = original black/R/taunt. Stick-click is a
    // modifier for the remaining original shoulder channels, never turbo/fire.
    bit(sl,(raw&stick)?ZL:R);bit(sr,(raw&stick)?L:ZR);
    bit(left?Minus:Plus,Plus);s.buttons=out;s.rx=s.ry=0;return s;
}
struct XboxPacket { uint32_t number=0;uint16_t digital=0;uint8_t analog[8]{};int16_t axes[4]{};uint16_t padding=0; };
static_assert(sizeof(XboxPacket)==24,"Xbox input ABI");
inline XboxPacket MapController(ControllerSample raw,bool ps2) {
    auto s=OrientController(raw);XboxPacket p{};const auto b=s.buttons;
    const uint64_t digital[]={Up,Down,Left,Right,Plus,Minus,LS,RS};
    for(unsigned i=0;i<8;++i)if(b&digital[i])p.digital|=1u<<i;
    const uint64_t analog[]={ps2?B:A,ps2?A:B,ps2?Y:X,ps2?X:Y,R,L,ZL,ZR};
    for(unsigned i=0;i<8;++i)p.analog[i]=(b&analog[i])?255:0;
    p.axes[0]=ClampStick(s.lx);p.axes[1]=ClampStick(s.ly);p.axes[2]=ClampStick(s.rx);p.axes[3]=ClampStick(s.ry);return p;
}
struct InputHistory {
    XboxPacket previous[4]{};uint32_t packets[4]{};bool connected[4]{};uint32_t styles[4]{};
    void Reset(){for(auto& c:connected)c=false;}
    bool Read(unsigned slot,ControllerSample sample,bool ps2,XboxPacket& result){
        if(slot>=4)return false;
        if(!sample.connected){connected[slot]=false;return false;}
        result=MapController(sample,ps2);
        if(!connected[slot]||styles[slot]!=sample.style||std::memcmp((char*)&result+4,(char*)&previous[slot]+4,20)){
            if(++packets[slot]==0)++packets[slot];
        }
        result.number=packets[slot];previous[slot]=result;styles[slot]=sample.style;connected[slot]=true;return true;
    }
};
}
