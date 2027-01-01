#pragma once
#include <cstdint>
namespace tj::platform {
struct Config {
    // 0 interpreter, 1 threaded, 2 r2 helper memory, 3 guarded inline memory.
    unsigned cpu = 3; // guarded inline RAM; allocation refusal retains M1
    bool chain = true, audio = true, traceInit = false, fastX87 = true, profile = false, turbo = false;
    bool phaseTiming = true, mathCounters = false; // r24 wall phases; opt-in legacy FP statistics
    bool nativeRegions = false;
    bool optimize = true;
    bool meshReuse = true; // decode/skin unique indexed vertices once per draw
    bool ramLog = true; // defer gameplay diagnostics; clean exit persists the RAM tail
    unsigned assetCacheMiB = 0; // INI opts into bounded read-only game-file retention
    bool clockBoost = false; // INI opts into firmware-advertised boost requests
    bool saltynx = true; // v0.93: publish FPS/resolution to SaltyNX overlays (Status Monitor); no effect without SaltyNX
    unsigned jitSlice = 65536, logEvery = 30;
    unsigned renderScale = 100; // percent of display width/height; 20..100
    bool kernels = true; // v0.90: x87 call kernels (exact host versions of hot geometry routines)
    unsigned renderer = 1; // v0.90: 1 deko3d (default), 0 the v0.81 GLES renderer (rollback)
    unsigned stopAfterSwaps = 0;
    uint64_t maxSteps = 0; // unlimited; host watchdog remains active
};
Config LoadConfig(const char* path);
}
