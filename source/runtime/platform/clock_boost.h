#pragma once
#include <switch.h>
#include <cstdio>
#include <algorithm>

namespace tj::platform {
// Requests only firmware-advertised stock boost/docked rates. Clock service
// refusals keep the game's current configuration; requests never imply success.
class ClockBoost {
    struct Domain {ClkrstSession session{};PcvModule module;PcvModuleId id;bool open=false,changed=false;u32 original=0,lastSet=0,actual=0;};
    Domain domain[3]={{ {},PcvModule_CpuBus,PcvModuleId_CpuBus },{ {},PcvModule_GPU,PcvModuleId_GPU },{ {},PcvModule_EMC,PcvModuleId_EMC }};
    bool live=false,modern=false,powerLive=false,enabled=false;
    unsigned profile=0;u64 nextPoll=0;
    Result get(Domain& d,u32* rate){return modern?clkrstGetClockRate(&d.session,rate):pcvGetClockRate(d.module,rate);}
    Result set(Domain& d,u32 rate){return modern?clkrstSetClockRate(&d.session,rate):pcvSetClockRate(d.module,rate);}
    unsigned powerProfile() const {
        if(appletGetPerformanceMode()==ApmPerformanceMode_Boost)return 2;
        PsmChargerType type=PsmChargerType_Unconnected;
        if(powerLive&&R_SUCCEEDED(psmGetChargerType(&type))&&(type==PsmChargerType_EnoughPower||type==PsmChargerType_LowPower))return 1;
        return 0;
    }
    u32 supported(Domain& d,u32 requested){
        u32 rates[128]{};s32 count=0;PcvClockRatesListType type=PcvClockRatesListType_Invalid;
        Result rc=modern?clkrstGetPossibleClockRates(&d.session,rates,128,&type,&count):pcvGetPossibleClockRates(d.module,rates,128,&type,&count);
        if(R_FAILED(rc)||type!=PcvClockRatesListType_Discrete||count<1||count>128)return 0;
        u32 best=0;for(s32 i=0;i<count;++i)if(rates[i]<=requested&&rates[i]>best)best=rates[i];return best;
    }
    void apply(unsigned index,u32 requested,bool lowerOwned=false){
        auto& d=domain[index];if(!d.open)return;
        u32 current=0;Result rc=get(d,&current);if(R_FAILED(rc))return;d.actual=current;
        // A user's higher external clock is retained. A power-state transition
        // may lower a GPU rate that this object itself raised.
        if(current>=requested&&!(lowerOwned&&d.changed&&current==d.lastSet&&current>requested))return;
        const u32 target=supported(d,requested);if(!target||(!lowerOwned&&target<=current))return;
        rc=set(d,target);
        if(R_SUCCEEDED(rc)){d.changed=true;d.lastSet=target;}
        const Result readRc=get(d,&d.actual);if(R_FAILED(readRc))d.actual=0;
        std::printf("[clock-boost] domain=%s requestedMHz=%u selectedMHz=%u actualMHz=%.1f result=%08X readResult=%08X\n",index==0?"cpu":index==1?"gpu":"mem",requested/1000000,target/1000000,d.actual/1000000.0,rc,readRc);
    }
    void applyProfile(bool transition){apply(0,1785000000u);apply(1,profile?768000000u:460800000u,transition);apply(2,1600000000u);}
public:
    ~ClockBoost(){Stop();}
    void Start(bool boost){
        Stop();enabled=boost;modern=hosversionAtLeast(8,0,0);
        const Result rc=modern?clkrstInitialize():pcvInitialize();
        if(R_FAILED(rc)){std::printf("[clock-boost] enabled=%u service refused result=%08X; clocks unavailable\n",boost,rc);return;}
        live=true;powerLive=R_SUCCEEDED(psmInitialize());profile=powerProfile();nextPoll=0;
        for(auto& d:domain){
            d.open=!modern||R_SUCCEEDED(clkrstOpenSession(&d.session,d.id,3));
            if(d.open&&R_SUCCEEDED(get(d,&d.original)))d.actual=d.original;
            else {if(modern&&d.open)clkrstCloseSession(&d.session);d.open=false;}
        }
        Print("before");if(enabled)applyProfile(false);Print("applied");
    }
    void Poll(){
        if(!live||!enabled)return;
        const u64 now=armGetSystemTick();if(now<nextPoll)return;nextPoll=now+armGetSystemTickFreq();
        const unsigned next=powerProfile();const bool transition=next!=profile;profile=next;
        applyProfile(transition);if(transition)Print("power-change");
    }
    void Print(const char* reason){
        if(!live)return;
        unsigned valid=0;
        for(unsigned i=0;i<3;++i){auto& d=domain[i];if(d.open&&R_SUCCEEDED(get(d,&d.actual)))valid|=1u<<i;else d.actual=0;}
        std::printf("[clocks] reason=%s enabled=%u power=%s cpuMHz=%.1f gpuMHz=%.1f memMHz=%.1f validDomains=%u\n",reason,enabled,profile==2?"docked":profile==1?"charging":"handheld",domain[0].actual/1000000.0,domain[1].actual/1000000.0,domain[2].actual/1000000.0,valid);
    }
    void Stop(){
        if(!live)return;
        for(auto& d:domain){
            // Restore only rates still owned by this request. External governor
            // or sys-clk updates must not be overwritten during shutdown.
            if(d.open&&d.changed){u32 current=0;if(R_SUCCEEDED(get(d,&current))&&current==d.lastSet)set(d,d.original);}
            if(modern&&d.open)clkrstCloseSession(&d.session);
            d.open=d.changed=false;d.original=d.lastSet=d.actual=0;
        }
        if(powerLive)psmExit();
        powerLive=false;
        if(modern)clkrstExit();else pcvExit();live=false;
    }
};
}
