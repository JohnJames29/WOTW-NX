#pragma once
#include "../../third_party/nxci/input_map.h"
namespace tj::platform {
// Original 0x16ED0 returns true exactly for mode 7. Mode 4 is loading,
// not combat (dispatcher 0x17A10, table 0x18F50). Pause is master+0x1C910.
inline bool GuestGameplayInput(uint8_t mode,bool paused,bool hostMenu,bool masterValid){
    return mode==7&&!paused&&!hostMenu&&masterValid;
}
inline void WriteXboxAnalog(nxci::OrigMask faces,uint64_t buttons,uint8_t* analog){
    for(unsigned i=0;i<4;++i)analog[i]=(faces&(1u<<i))?255:0;
    // Original Xbox ABI is A/B/X/Y/Black/White/LT/RT, not the enum's role order.
    const uint64_t remaining[]={nxci::kSwR,nxci::kSwL,nxci::kSwZL,nxci::kSwZR};
    for(unsigned i=0;i<4;++i)analog[4+i]=(buttons&remaining[i])?255:0;
}
// Only the four face channels are consumed by the bridge. Existing orientation,
// shoulders, analogue axes, packet counters and pairing remain owned by WOTW.
class UnifiedInput {
    nxci::ContextMapper<4> mapper;
public:
    UnifiedInput() {
        mapper.SetTableAll(nxci::Context::kMenu, nxci::BindingTable::ConfirmCancelOnAB(
            nxci::OrigButton::kFaceBottom, nxci::OrigButton::kFaceRight));
        mapper.SetTableAll(nxci::Context::kGameplay, nxci::BindingTable::Positional());
    }
    nxci::OrigMask Map(unsigned port, uint64_t buttons, bool gameplay) {
        if(port>=4)return 0;
        mapper.Request(gameplay?nxci::Context::kGameplay:nxci::Context::kMenu);
        return mapper.Map(port,buttons);
    }
    nxci::OrigMask MapGuest(unsigned port,uint64_t buttons,uint8_t mode,bool paused,bool hostMenu,bool masterValid){
        return Map(port,buttons,GuestGameplayInput(mode,paused,hostMenu,masterValid));
    }
    uint64_t Physical(unsigned port,nxci::OrigButton original) const {
        return port<4?mapper.Table(port,mapper.Applied(port)).PrimarySwitchButton(original):0;
    }
    bool MenuApplied(unsigned port) const { return port<4&&mapper.Applied(port)==nxci::Context::kMenu; }
};
}
