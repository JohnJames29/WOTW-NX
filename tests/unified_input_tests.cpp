#include "runtime/platform/unified_input.h"
#include <cassert>
#include <cstdio>
int main(){
    using namespace nxci;using tj::platform::UnifiedInput;
    const uint64_t physical[]={kSwA,kSwB,kSwX,kSwY};
    const OrigButton game[]={OrigButton::kFaceRight,OrigButton::kFaceBottom,OrigButton::kFaceTop,OrigButton::kFaceLeft};
    for(unsigned p=0;p<4;++p)for(unsigned i=0;i<4;++i){
        UnifiedInput m;m.Map(p,0,true);assert(m.Map(p,physical[i],true)==Bit(game[i]));
        const auto held=m.Map(p,physical[i],false);assert(held==Bit(game[i]));
        m.Map(p,0,false);
        assert(m.Map(p,kSwA,false)==Bit(OrigButton::kFaceBottom));m.Map(p,0,false);
        assert(m.Map(p,kSwB,false)==Bit(OrigButton::kFaceRight));
    }
    UnifiedInput m;assert(m.Map(4,kSwA,false)==0);
    for(unsigned p=0;p<4;++p)for(unsigned i=0;i<4;++i){UnifiedInput a;uint8_t analog[8]{};
        a.MapGuest(p,0,7,false,false,true);const auto f=a.MapGuest(p,physical[i],7,false,false,true);
        tj::platform::WriteXboxAnalog(f,kSwL|kSwZR,analog);
        for(unsigned j=0;j<4;++j)assert(analog[j]==(j==(unsigned)game[i]?255:0));
        assert(analog[4]==0&&analog[5]==255&&analog[6]==0&&analog[7]==255);
    }
    // Exercise the ACTUAL original dispatcher byte, not a hand-supplied bool.
    for(unsigned mode=0;mode<256;++mode)for(unsigned flags=0;flags<8;++flags)for(unsigned p=0;p<4;++p){
        const bool paused=flags&1,host=flags&2,master=!(flags&4),live=mode==7&&!paused&&!host&&master;
        assert(tj::platform::GuestGameplayInput(mode,paused,host,master)==live);
        for(unsigned i=0;i<4;++i){UnifiedInput a;a.MapGuest(p,0,mode,paused,host,master);
            const auto actual=a.MapGuest(p,physical[i],mode,paused,host,master);
            const OrigButton menu[]={OrigButton::kFaceBottom,OrigButton::kFaceRight,OrigButton::kFaceTop,OrigButton::kFaceLeft};
            assert(actual==Bit(live?game[i]:menu[i]));}
    }
    for(unsigned p=0;p<4;++p){UnifiedInput a;a.MapGuest(p,0,7,false,false,true);
        assert(a.MapGuest(p,kSwB,7,false,false,true)==Bit(OrigButton::kFaceBottom));
        assert(a.MapGuest(p,kSwB,7,true,false,true)==Bit(OrigButton::kFaceBottom)); // held through pause
        a.MapGuest(p,0,7,true,false,true);assert(a.MapGuest(p,kSwA,7,true,false,true)==Bit(OrigButton::kFaceBottom));
        a.MapGuest(p,0,7,false,false,true);assert(a.MapGuest(p,kSwA,7,false,false,true)==Bit(OrigButton::kFaceRight));
    }
    for(unsigned p=0;p<4;++p){m.Map(p,0,true);assert(m.Map(p,kSwPlus|kSwMinus,true)==(Bit(OrigButton::kStart)|Bit(OrigButton::kBack)));}
    std::puts("PASS real-state mapping: 256 guest modes x 8 pause/host/master conditions x four players x four face buttons; live mode 7; pause/resume held transitions; Start/Back");
}
