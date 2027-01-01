#pragma once
#include "controller_mapping.h"
namespace tj::platform {
// Operates after orientation, without changing face buttons or the menu mapper.
// The guest owns Tag eligibility, guard animation and all Taunt/Rage rules.
struct GameplayShoulders {
    uint64_t epoch=~0ull,tagFrame=~0ull;uint32_t style=0;
    bool leftPending=false,chord=false;
    void Reset(){leftPending=chord=false;tagFrame=~0ull;}
    uint64_t Apply(uint64_t oriented,uint64_t raw,uint32_t newStyle,uint64_t newEpoch,uint64_t frame){
        if(epoch!=newEpoch||style!=newStyle){Reset();epoch=newEpoch;style=newStyle;}
        uint64_t out=oriented&~uint64_t(L|R|ZL|ZR);
        if(style!=8&&style!=16){
            if(oriented&L)out|=L; // White: original game gates Tag Team switching.
            if(oriented&R)out|=ZR; // RT: immediate original guard.
            if((oriented&(ZL|ZR))==(ZL|ZR))out|=R; // Black: original Taunt/Rage.
            return out;
        }
        const bool left=raw&(style==8?LeftSL:RightSL);
        const bool right=raw&(style==8?LeftSR:RightSR);
        if(left&&right){chord=true;leftPending=false;tagFrame=~0ull;}
        if(chord){
            if(left&&right)out|=R;
            if(!left&&!right)chord=false;
            return out; // Consume partial releases until BOTH are neutral.
        }
        if(left)leftPending=true;
        else if(leftPending){leftPending=false;tagFrame=frame;}
        if(tagFrame==frame)out|=L; // Stable for repeated XInput reads this frame.
        if(right)out|=ZR; // Never wait for a chord window to deliver Block.
        return out;
    }
};
}
