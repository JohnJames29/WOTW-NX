// v0.93 SaltyNX overlay support (v0.94.1: sm: lending fixed, see connectOnce). Written for WOTW-NX from SaltyNX's documented service
// interface and shared-block layout (see saltynx_overlay.h); no SaltyNX code is used.
#include "saltynx_overlay.h"
#include <switch.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace tj::platform {
namespace {
// NxFpsSharedBlock, the fields overlays read (174 bytes, packed). Later SaltyNX
// versions keep extra statistics after it, so more room is reserved.
struct ResolutionCalls { uint16_t width, height, calls; } __attribute__((packed));
struct FpsBlock {
    uint32_t magic;                 // 0x465053
    uint8_t fps;
    float fpsAverage;
    bool pluginActive;
    uint8_t fpsLocked, fpsMode, zeroSync, patchApplied;
    uint8_t api;                    // 1 NVN, 2 EGL, 3 Vulkan
    uint32_t frameTicks[10];        // system ticks of the last ten frames
    uint8_t buffers, setBuffers, activeBuffers, setActiveBuffers;
    uint8_t displaySync;
    ResolutionCalls renderCalls[8];
    ResolutionCalls viewportCalls[8];
    bool forceOriginalRefreshRate, dontForce60InDocked, forceSuspend;
    uint8_t currentRefreshRate;
    float readSpeedPerSecond;
    uint8_t fpsLockedDocked;
    uint64_t frameNumber;
    int8_t expectedSetBuffers;
} __attribute__((packed));
static_assert(sizeof(FpsBlock) == 174, "SaltyNX NxFpsSharedBlock prefix");

constexpr uint32_t kMagic = 0x465053;
constexpr size_t kPageSize = 0x1000;
constexpr uint64_t kReserve = 0x200;
enum : uint32_t { CmdEndSession = 0, CmdReserve = 6, CmdPageHandle = 7 };

bool gEnabled = false;
uint8_t gApi = 1;
SharedMemory gPage{};
uint8_t* gBase = nullptr;
volatile FpsBlock* gBlock = nullptr;
uint64_t gLastTick = 0;
unsigned gTickSlot = 0;
uint16_t gCalls = 60;

volatile FpsBlock* findBlock() {
    if (!gBase) return nullptr;
    for (size_t at = 0; at + sizeof(FpsBlock) <= kPageSize; at += 4) {
        uint32_t m; std::memcpy(&m, gBase + at, 4);
        if (m == kMagic) return reinterpret_cast<volatile FpsBlock*>(gBase + at);
    }
    return nullptr;
}

constexpr Result kLimitReached = 0x10801;          // svcConnectToNamedPort: process out of sessions
constexpr uint64_t kSmRestoreBudgetNs = 1000000000ull;   // give SaltyNX up to 1 s to drop its end
constexpr int64_t kSmRestoreStepNs = 1000000;            // retry every 1 ms

bool smActive() { Service* s = smGetServiceSession(); return s && serviceIsActive(s); }

// The process's session count, for the log only. The two resource-limit SVCs are used
// only when hinted (an unhinted SVC ends the process); otherwise the count is unknown.
struct Sessions { bool known = false; s64 used = 0, limit = 0; };
Sessions sessions() {
    Sessions c;
    if (!envIsSyscallHinted(0x30) || !envIsSyscallHinted(0x31)) return c;
    u64 h = 0;
    if (R_FAILED(svcGetInfo(&h, InfoType_ResourceLimit, INVALID_HANDLE, 0)) || !h) return c;
    const Handle limit = (Handle)h;
    c.known = R_SUCCEEDED(svcGetResourceLimitCurrentValue(&c.used, limit, LimitableResource_Sessions)) &&
              R_SUCCEEDED(svcGetResourceLimitLimitValue(&c.limit, limit, LimitableResource_Sessions));
    svcCloseHandle(limit);
    return c;
}
const char* sessionsText(char (&buf)[32]) {
    const Sessions c = sessions();
    if (c.known) std::snprintf(buf, sizeof buf, "%lld/%lld", (long long)c.used, (long long)c.limit);
    else std::snprintf(buf, sizeof buf, "unknown");
    return buf;
}

// sm: is lent to SaltyNX only when this code closed it (libnx counts sm users: smExit
// closes the session only for the last one) and is given back exactly once. A failed
// smInitialize leaves libnx's count at zero, so it can simply be called again: the kernel
// frees the SaltySD session's slot only when SaltyNX has closed its end as well.
struct SmLoan {
    bool lent = false, given = false, restored = false;
    unsigned attempts = 0; uint64_t waitedNs = 0; Result lastResult = 0;
    bool lend() {
        if (!smActive()) { std::printf("[saltynx] sm: not open; nothing to lend\n"); return false; }
        smExit();
        if (smActive()) {                               // another user holds sm: (count > 1)
            smInitialize();                             // count back up; the session is open, no IPC
            std::printf("[saltynx] sm: is shared (libnx count > 1); not released\n");
            return false;
        }
        lent = true; return true;
    }
    void giveBack() {
        if (!lent || given) return;                     // once, whatever the outcome
        given = true;
        const uint64_t start = armGetSystemTick(), freq = armGetSystemTickFreq();
        for (;;) {
            ++attempts; lastResult = smInitialize();
            if (R_SUCCEEDED(lastResult) && smActive()) { restored = true; break; }
            waitedNs = (armGetSystemTick() - start) * 1000000000ull / freq;
            if (waitedNs >= kSmRestoreBudgetNs) break;
            svcSleepThread(kSmRestoreStepNs);
        }
        waitedNs = (armGetSystemTick() - start) * 1000000000ull / freq;
        char buf[32];
        if (restored) std::printf("[saltynx] sm: restored attempts=%u waitedUs=%llu sessions=%s\n", attempts, (unsigned long long)(waitedNs / 1000), sessionsText(buf));
        else std::printf("[saltynx] ERROR sm: not restored rc=%08X attempts=%u waitedUs=%llu sessions=%s\n", lastResult, attempts, (unsigned long long)(waitedNs / 1000), sessionsText(buf));
    }
    ~SmLoan() { giveBack(); }
};

// The SaltySD session: command 0 ends it on SaltyNX's side, then our end is closed
// (serviceClose). Closed on every path, always before sm: is given back.
struct SaltySession {
    Service s{}; bool open = false;
    void close() {
        if (!open) return;
        serviceDispatch(&s, CmdEndSession, .in_send_pid = true);
        serviceClose(&s); open = false;
    }
    ~SaltySession() { close(); }
};

// One session: map the page (once), reuse a block left by an earlier run (the page
// is only reset when SaltyNX loads into a game) or reserve one, end the session.
// Early only (main thread, before any other thread uses sm:): when the process is out of
// sessions, sm:'s own session is lent for the few milliseconds this takes.
SaltyNxStatus connectOnce(bool early) {
    SaltyNxStatus st;
    SmLoan loan;                                        // declared first: given back last
    SaltySession salty;
    Handle port = INVALID_HANDLE;
    Result rc = svcConnectToNamedPort(&port, "SaltySD");
    if (rc == kLimitReached && early) {
        char buf[32];
        std::printf("[saltynx] out of sessions (rc=%08X sessions=%s): lending sm:\n", rc, sessionsText(buf));
        if (loan.lend()) rc = svcConnectToNamedPort(&port, "SaltySD");
    }
    st.lastResult = rc;
    if (R_FAILED(rc)) { loan.giveBack(); return st; }
    st.connected = true;
    serviceCreate(&salty.s, port); salty.open = true;
    if (!gBase) {
        Handle page = INVALID_HANDLE;
        rc = serviceDispatch(&salty.s, CmdPageHandle, .in_send_pid = true, .out_handle_attrs = {SfOutHandleAttr_HipcCopy}, .out_handles = &page);
        if (R_SUCCEEDED(rc)) {
            shmemLoadRemote(&gPage, page, kPageSize, Perm_Rw);
            rc = shmemMap(&gPage);
            if (R_SUCCEEDED(rc)) gBase = static_cast<uint8_t*>(shmemGetAddr(&gPage));
            else shmemClose(&gPage);
        }
        st.lastResult = rc;
    }
    st.page = gBase != nullptr;
    if (gBase) {
        gBlock = findBlock();
        st.reused = gBlock != nullptr;
        if (!gBlock) {
            uint64_t offset = 0;
            rc = serviceDispatchInOut(&salty.s, CmdReserve, kReserve, offset, .in_send_pid = true);
            st.lastResult = rc;
            if (R_SUCCEEDED(rc) && offset + kReserve <= kPageSize) {
                uint8_t* at = gBase + offset; std::memset(at, 0, kReserve);
                auto* b = reinterpret_cast<volatile FpsBlock*>(at);
                b->api = gApi;
                for (unsigned i = 0; i < 10; ++i) b->frameTicks[i] = (uint32_t)(armGetSystemTickFreq() / 60);
                b->magic = kMagic;   // last: the block is complete when overlays find it
                gBlock = b;
            }
        }
    }
    st.block = gBlock != nullptr;
    salty.close();                                      // fully closed on our side first
    loan.giveBack();                                    // then sm: comes back
    return st;
}
}  // namespace

SaltyNxStatus SaltyNxInit(bool enabled, bool deko3d) {
    gEnabled = enabled; gApi = deko3d ? 1 : 2;   // deko3d is NVN-class; the GLES renderer is EGL
    SaltyNxStatus st;
    if (!enabled) { std::printf("[saltynx] disabled (wotw.ini saltynx=0)\n"); return st; }
    st = connectOnce(true);
    std::printf("[saltynx] %s page=%u block=%u reused=%u rc=%08X api=%s\n", st.connected ? "connected" : st.lastResult == 0xF201 ? "not installed" : "not reachable",
                st.page, st.block, st.reused, st.lastResult, gApi == 1 ? "NVN" : "EGL");
    return st;
}

void SaltyNxFrame(uint32_t width, uint32_t height) {
    volatile FpsBlock* b = gBlock;
    if (!b) return;
    const uint64_t now = armGetSystemTick();
    if (gLastTick) b->frameTicks[gTickSlot++ % 10] = (uint32_t)std::min<uint64_t>(now - gLastTick, 0xFFFFFFFFu);
    gLastTick = now;
    b->renderCalls[0].width = (uint16_t)width; b->renderCalls[0].height = (uint16_t)height; b->renderCalls[0].calls = gCalls;
    b->viewportCalls[0].width = (uint16_t)width; b->viewportCalls[0].height = (uint16_t)height; b->viewportCalls[0].calls = gCalls;
    b->frameNumber = b->frameNumber + 1;
    b->api = gApi;
    b->pluginActive = true;
}

void SaltyNxSecond(double fps, double fpsAverage) {
    if (!gEnabled) return;
    const bool lost = gBlock && gBlock->magic != kMagic;
    if (!gBlock || lost) {
        static unsigned tries = 0;
        if (lost || ++tries % 5 == 0) {   // SaltyNX may come up late; ask again every 5 s
            gBlock = nullptr;
            const auto st = connectOnce(false);
            if (st.block) std::printf("[saltynx] block %s later rc=%08X\n", st.reused ? "found" : "reserved", st.lastResult);
        }
        if (!gBlock) return;
    }
    gCalls = (uint16_t)std::clamp(fps, 0.0, 65534.0);
    gBlock->fps = (uint8_t)std::clamp(fps + .5, 0.0, 255.0);
    gBlock->fpsAverage = (float)fpsAverage;
}
}
