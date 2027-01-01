// v0.92 performance summaries and log checkpoints. Included by main.cpp after
// tournament_guest.inc, inside its anonymous namespace.
//
// [segment-perf] summarizes each stretch of play or menus (swap-to-swap frame times:
// average FPS, 1% / 5% lows, percentiles, long frames) with the console mode, output
// size, CPU/GPU clocks and the arena. The gameplay log stays in RAM during play (no
// SD writes in a match); it is now written at safe points too - when a match ends,
// every 30 s in the menus, when the HOME button is pressed and when the software is
// closed from the HOME menu (exit is locked until the log is saved) - so a session
// that is not ended with ZL+ZR+Plus still leaves a complete log.
enum PerfKind : uint8_t { PerfMenu, PerfMatch, PerfOther };
struct PerfSegment {
    bool open=false;PerfKind kind=PerfOther;uint32_t startSwap=0,swaps=0;uint64_t startTick=0,lastTick=0,ticks=0,maxTicks=0;
    uint32_t bins[2560]{};uint32_t over33=0,over50=0,over100=0;uint8_t arena=0xFF;uint8_t fighters=0; // 0.05 ms bins up to 128 ms
};
static PerfSegment gPerfSegment;static uint32_t gLastCheckpointSwap=0;static bool gExitLocked=false;
static AppletHookCookie gPerfAppletCookie;
static const char* perfModeName(){return appletGetOperationMode()==AppletOperationMode_Console?"docked":"handheld";}
static void perfSegmentPrint(const char* why){
    auto&g=gPerfSegment;if(!g.open||g.swaps<2||!g.ticks)return;
    if(g.swaps<30||(g.kind==PerfOther&&g.swaps<120))return; // short loading / title / transition stretches are not summarized
    const double freq=(double)armGetSystemTickFreq(),seconds=g.ticks/freq,fps=(g.swaps-1)/seconds;
    // percentiles from the 0.05 ms histogram (upper bin edge; frames longer than 128 ms land in the last bin)
    auto pct=[&](double q)->double{const uint64_t total=g.swaps-1;uint64_t need=(uint64_t)(q*total+0.999),acc=0;
        for(unsigned i=0;i<2560;++i){acc+=g.bins[i];if(acc>=need&&need)return (i+1)*0.05;}return 128.0;};
    const double p50=pct(.50),p95=pct(.95),p99=pct(.99);
    std::string arena="-";if(g.kind==PerfMatch&&g.arena<13)arena=tourArenaTitle(g.arena);
    for(auto&ch:arena)if(ch==' ')ch='_';
    std::printf("[segment-perf] kind=%s end=%s swaps=%u seconds=%.1f avgFps=%.2f low1Fps=%.1f low5Fps=%.1f p50Ms=%.2f p95Ms=%.2f p99Ms=%.2f maxMs=%.1f over33ms=%u over50ms=%u over100ms=%u mode=%s arena=%s fighters=%u fromSwap=%u\n",
        g.kind==PerfMenu?"menu":g.kind==PerfMatch?"match":"other",why,g.swaps-1,seconds,fps,p99>0?1000.0/p99:0.0,p95>0?1000.0/p95:0.0,p50,p95,p99,g.maxTicks*1000.0/freq,g.over33,g.over50,g.over100,
        perfModeName(),arena.c_str(),g.fighters,g.startSwap);
}
static void perfSegmentBegin(PerfKind kind){
    auto&g=gPerfSegment;g=PerfSegment{};g.open=true;g.kind=kind;g.startSwap=gSwapCount;
    if(kind==PerfMatch){const uint32_t fe=featureRead<uint32_t>(featureMaster()+0x4D4);if(fe){g.arena=featureRead<uint8_t>(fe+0x501,0xFF);
        unsigned n=0;const unsigned teams=std::min<unsigned>(featureRead<uint8_t>(fe+0x500),4);for(unsigned t=0;t<teams;++t)n+=std::min<unsigned>(featureRead<uint8_t>(fe+0x4A7+t*0x17),3);g.fighters=(uint8_t)n;}}
}
static void logCheckpoint(const char* reason){
    if(!gGameplayLog.Active())return;
    perfSegmentPrint(reason);
    gClockBoost.Print("checkpoint");
    gGameplayLog.Checkpoint(reason);gLastCheckpointSwap=gSwapCount;
}
// Called once per swap (H_Swap), after the frame was presented.
static void perfSessionFrame(){
    auto&g=gPerfSegment;const uint64_t now=armGetSystemTick();
    // menus: the original front-end loop ran this frame; match: a match was built
    // (H_MatchBuilt) and the front end is not running; anything else: loading/title.
    const PerfKind kind=gSwapCount-gLastFeSwap<4?PerfMenu:gMatchReady?PerfMatch:PerfOther;
    if(!g.open)perfSegmentBegin(kind);
    else if(kind!=g.kind){const bool matchEnded=g.kind==PerfMatch&&g.swaps>=300;
        perfSegmentPrint(g.kind==PerfMatch?"match-end":g.kind==PerfMenu?"menu-end":"loading-end");perfSegmentBegin(kind);
        if(matchEnded)logCheckpoint("match-end");}
    if(g.lastTick&&now>g.lastTick){const uint64_t d=now-g.lastTick,freq=armGetSystemTickFreq();g.ticks+=d;g.maxTicks=std::max(g.maxTicks,d);
        const double ms=d*1000.0/freq;g.bins[std::min<unsigned>(2559,(unsigned)(ms*20.0))]++;if(ms>33.4)++g.over33;if(ms>50)++g.over50;if(ms>100)++g.over100;}
    g.lastTick=now;++g.swaps;
    if(kind==PerfMenu&&gSwapCount-gLastCheckpointSwap>=1800)logCheckpoint("menu");
}
static void perfAppletEvent(AppletHookType hook,void*){
    if(hook==AppletHookType_OnFocusState&&appletGetFocusState()!=AppletFocusState_InFocus)logCheckpoint("home-button");
    else if(hook==AppletHookType_OnExitRequest)logCheckpoint("close-requested");
}
static void perfUnlockExit(){if(gExitLocked){gExitLocked=false;appletUnlockExit();}}
static void perfSessionInstall(){
    appletHook(&gPerfAppletCookie,perfAppletEvent,nullptr);
    // Closing from the HOME menu now asks the software to exit (15 s) instead of
    // ending it at once, so the clean-exit path saves the log.
    if(R_SUCCEEDED(appletLockExit())){gExitLocked=true;std::atexit(perfUnlockExit);}
    std::printf("[log] checkpoints: match end, menus every 30 s, HOME button, close request (exitLocked=%u)\n",gExitLocked);
}
