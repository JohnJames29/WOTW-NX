#pragma once
#include <array>
#include <cstdint>
namespace tj::platform {
// Independent physical sources: No1..No4 plus Handheld. Never merge two
// controllers' packets into one fighter; the menu's default pad is separate.
struct ControllerSource {bool connected=false,handheld=false;uint32_t style=0;};
struct ControllerSlots {
    std::array<int8_t,4> source{{-1,-1,-1,-1}};uint32_t mask=0;
    bool attached=false;unsigned limit=4;
};
inline ControllerSlots AssignControllerSlots(const std::array<ControllerSource,5>& sources,bool docked,unsigned limit){
    ControllerSlots out;out.limit=limit>=1&&limit<=4?limit:4;
    out.attached=!docked&&sources[4].connected&&sources[4].handheld;
    if(out.attached){
        out.source[0]=4;unsigned next=1;
        for(unsigned i=0;i<4&&next<out.limit;++i)
            if(sources[i].connected&&!sources[i].handheld)out.source[next++]=i;
    }else for(unsigned i=0;i<out.limit;++i)if(sources[i].connected&&!sources[i].handheld)out.source[i]=i;
    for(unsigned i=0;i<out.limit;++i)if(out.source[i]>=0)out.mask|=1u<<i;
    return out;
}
struct PairingPlan {unsigned minimum=1,maximum=4;bool single=false;};
inline PairingPlan PlanControllerSupport(bool attached,unsigned playableSlots,unsigned humanCount){
    const unsigned cap=playableSlots>=1&&playableSlots<=4?playableSlots:4;
    // SDK single_mode admits Handheld but overrides count limits. Use it only
    // for an unknown/one-human handheld setup, never a known multiplayer setup.
    if(attached&&humanCount<=1)return {1,1,true};
    // Multi-player ControllerSupport excludes Handheld. Attached P1 remains an
    // independent game source; configure up to the remaining wireless slots.
    // Min zero permits keeping attached P1 without requiring an external pad.
    return {attached?0u:1u,attached?(cap>1?cap-1:1):cap,false};
}
}
