#pragma once
#include "controller_mapping.h"
namespace tj::platform {
// Original title update 0x2B69E selects family 5 for its idle demonstration;
// the demonstration then runs in mode 7. It is not a human combat mode.
inline bool IsAttractDemo(uint8_t mode,uint8_t family){return mode==7&&family==5;}
struct AttractInput {
    struct Slot {uint32_t epoch=0;bool active=false,armed=false;} slots[4]{};
    bool Apply(unsigned port,uint64_t buttons,uint8_t mode,uint8_t family,bool hostMenu,uint32_t epoch,uint8_t* packet){
        if(port>=4||!packet)return false;
        auto& s=slots[port];const bool active=IsAttractDemo(mode,family)&&!hostMenu;
        if(s.epoch!=epoch){s={};s.epoch=epoch;}
        if(!active){s.active=s.armed=false;return false;}
        const bool a=(buttons&A)!=0;
        if(!s.active){s.active=true;s.armed=!a;}
        if(!a)s.armed=true;
        if(!a||!s.armed)return false;
        // Use the exact original Xbox START channel, so the game performs its
        // normal demo teardown/return-to-title. No direct scene-state writes.
        packet[4]|=16;for(unsigned i=6;i<10;++i)packet[i]=0;
        return true;
    }
};
}
