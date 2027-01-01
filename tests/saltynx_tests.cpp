// v0.94.1 host tests: SaltyNX overlay connection and the sm: session lifecycle
// (source/runtime/platform/saltynx_overlay.cpp) against the libnx / kernel model in
// tests/saltynx_mock/switch.h. Each scenario runs in its own process (the overlay keeps
// its mapping in globals, as on the console).
//   g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Itests/saltynx_mock -Isource
//       tests/saltynx_tests.cpp source/runtime/platform/saltynx_overlay.cpp -o saltynx_tests && ./saltynx_tests
// With -DSALTYNX_OLD_SOURCE and the v0.94.0 overlay source instead, only the reproduction
// of the hardware failure runs (it must show sm: lost and audout refused with 0xE401).
#include <switch.h>
#include "runtime/platform/saltynx_overlay.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace model {
struct Config {
    int limit = 1;                  // process session limit (title override / forwarder: 1)
    bool saltyInstalled = true;     // "SaltySD" port registered
    bool saltyPortBusy = false;     // SaltyNX's port refuses (another client holds it)
    bool saltyBusyAfterLend = false;// ... only once sm: has been released
    uint64_t serverLagNs = 0;       // SaltyNX closes its end this long after command 0 / client close
    bool serverNeverCloses = false; // SaltyNX never closes its end (pathological)
    bool pageFails = false, mapFails = false, reserveFails = false;
    unsigned smUsers = 1;           // libnx sm: users before the overlay runs (__appInit: 1)
    bool hinted = true;             // resource-limit SVCs hinted
    bool reuseBlock = false;        // the page already holds this title's block from an earlier run
};
struct Session { std::string port; bool client = true, server = true; uint64_t serverCloseAt = UINT64_MAX; };
Config cfg; uint64_t nowNs = 0; Handle nextHandle = 0x100; int used = 0;
std::map<Handle, Session> sessions;
Service smSrv{}; unsigned smCount = 0; unsigned smExitCalls = 0, smInitCalls = 0, smConnects = 0;
bool restoredWhileSaltyOpen = false;    // the v0.94.0 defect: sm: reconnect tried with our SaltySD end still open
uint64_t reserveOffset = 0x80; unsigned reserveCalls = 0, endCalls = 0;
alignas(8) uint8_t page[0x1000];
constexpr Handle kPageHandle = 0x7000, kLimitHandle = 0x9000;

void process() {
    for (auto it = sessions.begin(); it != sessions.end();) {
        auto& s = it->second;
        if (s.server && s.serverCloseAt <= nowNs) s.server = false;
        if (!s.client && !s.server) { it = sessions.erase(it); --used; } else ++it;
    }
}
bool saltyAlive() { process(); for (auto& [h, s] : sessions) if (s.port == "SaltySD") return true; return false; }
bool saltyClientOpen() { for (auto& [h, s] : sessions) if (s.port == "SaltySD" && s.client) return true; return false; }
void serverWillClose(Session& s) {
    if (s.port == "sm:") { s.server = false; return; }
    if (!cfg.serverNeverCloses) s.serverCloseAt = std::min(s.serverCloseAt, nowNs + cfg.serverLagNs);
}
// a later service request (audout, psm, ...): needs sm:
Result getService() { return serviceIsActive(&smSrv) ? 0 : 0xE401; }
void boot() {   // __appInit: smInitialize once; extra users if configured
    for (unsigned i = 0; i < cfg.smUsers; ++i) smInitialize();
    smInitCalls = 0;
    if (cfg.reuseBlock) { const uint32_t m = 0x465053; std::memcpy(page + 0x200, &m, 4); }
}
}  // namespace model
using namespace model;

extern "C++" {
Result svcConnectToNamedPort(Handle* out, const char* name) {
    process(); *out = INVALID_HANDLE;
    const std::string n = name;
    if (n == "SaltySD" && !cfg.saltyInstalled) return 0xF201;
    if (n == "SaltySD" && (cfg.saltyPortBusy || (cfg.saltyBusyAfterLend && smCount == 0))) return 0xE01;
    if (n != "SaltySD" && n != "sm:") return 0xF201;
    if (used >= cfg.limit) return 0x10801;
    const Handle h = nextHandle++; sessions[h] = Session{n}; ++used; *out = h; return 0;
}
Result svcCloseHandle(Handle h) {
    if (h == kLimitHandle) return 0;
    auto it = sessions.find(h);
    if (it == sessions.end() || !it->second.client) return 0xE401;
    it->second.client = false; serverWillClose(it->second); process(); return 0;
}
void svcSleepThread(s64 ns) { if (ns > 0) nowNs += (uint64_t)ns; process(); }
Result svcGetInfo(u64* out, u32 id0, Handle, u64) { if (id0 == InfoType_ResourceLimit) { *out = kLimitHandle; return 0; } return 0xF001; }
Result svcGetResourceLimitCurrentValue(s64* out, Handle, LimitableResource) { process(); *out = used; return 0; }
Result svcGetResourceLimitLimitValue(s64* out, Handle, LimitableResource) { *out = cfg.limit; return 0; }
bool envIsSyscallHinted(unsigned) { return cfg.hinted; }
u64 armGetSystemTick(void) { return nowNs * 192 / 10000; }
u64 armGetSystemTickFreq(void) { return 19200000; }

Result smInitialize(void) {
    ++smInitCalls;
    if (smCount++ != 0) return 0;
    if (saltyClientOpen()) restoredWhileSaltyOpen = true;
    Handle h; const Result rc = svcConnectToNamedPort(&h, "sm:");
    if (R_FAILED(rc)) { smSrv = {}; --smCount; return rc; }
    ++smConnects; smSrv = {h, 1, 0, 0}; return 0;
}
void smExit(void) {
    ++smExitCalls;
    if (smCount && --smCount == 0) { if (smSrv.own_handle) svcCloseHandle(smSrv.session); smSrv = {}; }
}
Service* smGetServiceSession(void) { return &smSrv; }
void serviceCreate(Service* s, Handle h) { *s = {h, 1, 0, 0}; }
void serviceClose(Service* s) {
    if (s->own_handle) {
        auto it = sessions.find(s->session);
        if (it != sessions.end() && it->second.server) serverWillClose(it->second);   // close request
        svcCloseHandle(s->session);
    }
    *s = {};
}
Result mockDispatch(Service* s, u32 id, const void* in, size_t inSize, void* out, size_t outSize, const MockDispatch& p) {
    auto it = sessions.find(s->session);
    if (it == sessions.end() || !it->second.client) return 0xE401;
    if (!it->second.server) return 0xF601;
    if (it->second.port != "SaltySD" || !p.in_send_pid) return 0xF601;
    switch (id) {
    case 7: if (cfg.pageFails) return 0xF601; *p.out_handles = kPageHandle; return 0;
    case 6: { ++reserveCalls; if (cfg.reserveFails || inSize != 8 || outSize != 8) return 0xF601;
        uint64_t size; std::memcpy(&size, in, 8); std::memcpy(out, &reserveOffset, 8); reserveOffset += size; return 0; }
    case 0: ++endCalls; serverWillClose(it->second); return 0;
    default: return 0xF601;
    }
}
void shmemLoadRemote(SharedMemory* s, Handle handle, size_t size, Permission perm) { *s = {handle, size, perm, nullptr}; }
Result shmemMap(SharedMemory* s) { if (cfg.mapFails || s->handle != kPageHandle) return 0xCA01; s->map_addr = page; return 0; }
void* shmemGetAddr(SharedMemory* s) { return s->map_addr; }
Result shmemClose(SharedMemory* s) { *s = {}; return 0; }
}

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "  FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

// what every scenario must hold after start-up: sm: back with libnx's count unchanged,
// later services (audio, psm, ...) obtainable, no SaltySD session left once SaltyNX closed
static void commonAfterInit(unsigned smUsers) {
    CHECK(serviceIsActive(&smSrv)); CHECK(smCount == smUsers);
    CHECK(getService() == 0);
    CHECK(!restoredWhileSaltyOpen);
    svcSleepThread(10000000);   // 10 ms: SaltyNX's end goes away
    if (!cfg.serverNeverCloses) { CHECK(!saltyAlive()); CHECK(used == (int)(smUsers ? 1 : 0)); }
}
static void fpsWorks() {   // the block receives frames and the FPS (deko3d -> NVN)
    tj::platform::SaltyNxFrame(1280, 720); svcSleepThread(16666667); tj::platform::SaltyNxFrame(1280, 720);
    tj::platform::SaltyNxSecond(60.0, 59.9);
    const uint8_t* b = nullptr;
    for (size_t at = 0; at + 174 <= sizeof page; at += 4) { uint32_t m; std::memcpy(&m, page + at, 4); if (m == 0x465053) { b = page + at; break; } }
    CHECK(b != nullptr); if (!b) return;
    CHECK(b[4] == 60);              // fps
    CHECK(b[14] == 1);              // api NVN (deko3d)
    CHECK(b[9] == 1);               // pluginActive
    uint16_t w; std::memcpy(&w, b + 60, 2); CHECK(w == 1280);   // renderCalls[0].width
}

static void scenario(const char* name) {
    using namespace tj::platform;
    const std::string n = name;
#if defined(SALTYNX_OLD_SOURCE)
    if (n == "v0940_reproduction") {   // the hardware logs: sm reopen rc=00010801, audout 0000E401
        cfg.limit = 1; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(st.connected);
        CHECK(!serviceIsActive(&smSrv));        // sm: lost
        CHECK(getService() == 0xE401);          // audout / psm refused like on the console
        CHECK(restoredWhileSaltyOpen);         // reconnect attempted with SaltySD still open
    }
    return;
#endif
    if (n == "connect_with_free_session") {          // room for one more session: sm: untouched
        cfg.limit = 2; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(st.connected && st.page && st.block && !st.reused && st.lastResult == 0);
        CHECK(smExitCalls == 0 && smInitCalls == 0);
        CHECK(endCalls == 1 && reserveCalls == 1);
        commonAfterInit(1); fpsWorks();
    } else if (n == "not_installed") {               // no SaltyNX: nothing touched
        cfg.saltyInstalled = false; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(!st.connected && st.lastResult == 0xF201);
        CHECK(smExitCalls == 0 && smInitCalls == 0);
        commonAfterInit(1);
        SaltyNxFrame(1280, 720); SaltyNxSecond(60, 60);   // no block: nothing written
        CHECK(model::page[0x80] == 0);
    } else if (n == "disabled_in_ini") {
        boot(); const auto st = SaltyNxInit(false, true);
        CHECK(!st.connected && smExitCalls == 0 && used == 1);
    } else if (n == "exhausted_lend_and_restore") {   // the console case (session limit 1)
        cfg.limit = 1; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(st.connected && st.page && st.block && st.lastResult == 0);
        CHECK(smExitCalls == 1 && smConnects == 2);       // boot + one restore
        CHECK(endCalls == 1);
        commonAfterInit(1); fpsWorks();
    } else if (n == "exhausted_saltynx_closes_late") {   // its end lingers 5 ms: restore retries
        cfg.limit = 1; cfg.serverLagNs = 5000000; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(st.connected && st.block);
        CHECK(smInitCalls > 1);                           // failed attempts while the slot was taken
        commonAfterInit(1); fpsWorks();
    } else if (n == "port_busy_no_lend") {             // SaltyNX's port refuses before any session is charged
        cfg.limit = 1; cfg.saltyPortBusy = true; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(!st.connected && st.lastResult == 0xE01);
        CHECK(smExitCalls == 0);                          // not a session-limit failure: sm: never lent
        commonAfterInit(1);
    } else if (n == "exhausted_connect_fails_after_lend") {   // lent, then SaltyNX's port refuses: sm: back at once
        cfg.limit = 1; cfg.saltyBusyAfterLend = true; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(!st.connected && st.lastResult == 0xE01);
        CHECK(smExitCalls == 1 && smConnects == 2 && endCalls == 0);
        commonAfterInit(1);
    } else if (n == "exhausted_shared_sm") {              // libnx count 2: smExit does not close
        cfg.limit = 1; cfg.smUsers = 2; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(!st.connected && st.lastResult == 0x10801);
        CHECK(smExitCalls == 1 && smConnects == 1);       // count restored without reconnecting
        commonAfterInit(2);
    } else if (n == "exhausted_sm_not_open") {            // nothing to lend
        cfg.limit = 1; cfg.smUsers = 0; boot();
        Handle other; svcConnectToNamedPort(&other, "sm:");   // some other session fills the limit
        const auto st = SaltyNxInit(true, true);
        CHECK(!st.connected && st.lastResult == 0x10801);
        CHECK(smExitCalls == 0 && smInitCalls == 0 && smCount == 0);
    } else if (n == "exhausted_page_handle_fails") {
        cfg.limit = 1; cfg.pageFails = true; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(st.connected && !st.page && !st.block);
        CHECK(endCalls == 1);
        commonAfterInit(1);
    } else if (n == "exhausted_map_fails") {
        cfg.limit = 1; cfg.mapFails = true; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(st.connected && !st.page && st.lastResult == 0xCA01);
        commonAfterInit(1);
    } else if (n == "exhausted_reserve_fails") {
        cfg.limit = 1; cfg.reserveFails = true; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(st.connected && st.page && !st.block);
        commonAfterInit(1);
    } else if (n == "exhausted_reuse_block") {            // earlier run's block: no reserve
        cfg.limit = 1; cfg.reuseBlock = true; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(st.connected && st.block && st.reused && reserveCalls == 0);
        commonAfterInit(1); fpsWorks();
    } else if (n == "unhinted_resource_limit_svcs") {     // session count unknown: still correct
        cfg.limit = 1; cfg.hinted = false; boot();
        const auto st = SaltyNxInit(true, true);
        CHECK(st.connected && st.block);
        commonAfterInit(1);
    } else if (n == "late_retry_never_lends") {           // the once-a-second retry leaves sm: alone
        cfg.limit = 1; cfg.saltyInstalled = false; boot();
        SaltyNxInit(true, true);
        cfg.saltyInstalled = true;                        // SaltyNX comes up later; still no free session
        for (int i = 0; i < 12; ++i) SaltyNxSecond(60, 60);
        CHECK(smExitCalls == 0 && smInitCalls == 0);
        commonAfterInit(1);
        cfg.limit = 2;                                    // room appears: the retry connects
        for (int i = 0; i < 5; ++i) SaltyNxSecond(60, 60);
        commonAfterInit(1); fpsWorks();
    } else if (n == "saltynx_never_closes") {             // pathological server: bounded, logged
        cfg.limit = 1; cfg.serverNeverCloses = true; boot();
        const uint64_t start = nowNs;
        const auto st = SaltyNxInit(true, true);
        CHECK(st.connected);
        CHECK(!serviceIsActive(&smSrv));                  // cannot be restored: the slot stays taken
        CHECK(nowNs - start >= 1000000000ull && nowNs - start < 1100000000ull);   // gave up after ~1 s
        CHECK(smCount == 0);                              // libnx count consistent (a later smInitialize can retry)
    } else {
        std::fprintf(stderr, "unknown scenario %s\n", name); ++failures;
    }
}

int main() {
#if defined(SALTYNX_OLD_SOURCE)
    const char* names[] = {"v0940_reproduction"};
#else
    const char* names[] = {"connect_with_free_session", "not_installed", "disabled_in_ini", "exhausted_lend_and_restore",
                           "exhausted_saltynx_closes_late", "port_busy_no_lend", "exhausted_connect_fails_after_lend",
                           "exhausted_shared_sm", "exhausted_sm_not_open", "exhausted_page_handle_fails", "exhausted_map_fails",
                           "exhausted_reserve_fails", "exhausted_reuse_block", "unhinted_resource_limit_svcs",
                           "late_retry_never_lends", "saltynx_never_closes"};
#endif
    int bad = 0;
    for (const char* name : names) {
        std::fflush(stdout);
        const pid_t pid = fork();
        if (pid == 0) {
            std::printf("--- %s\n", name);
            scenario(name);
            std::fflush(stdout);
            _exit(failures ? 1 : 0);
        }
        int status = 0; waitpid(pid, &status, 0);
        const bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
        std::fprintf(stderr, "%s %s\n", ok ? "PASS" : "FAIL", name); bad += !ok;
    }
    std::fprintf(stderr, "%d scenario(s), %d failed\n", (int)(sizeof names / sizeof *names), bad);
    return bad ? 1 : 0;
}
