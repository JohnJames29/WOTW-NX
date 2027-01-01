// WOTW-NX deterministic host harness: the subset of libnx used by the runtime.
// Every service is deterministic: input comes from a frame-indexed script, time
// is virtual and advances one display interval per presentation, audio output
// consumes buffers on virtual time, and system applets complete immediately.
#include <switch.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <string>
#include "linux_sys.h"
#include "harness.h"
#include "engine/guest_memory.h"

int game_main(int argc, char** argv);
namespace tj::snd { void AudioPump(); }
extern "C" void harness_gl_configure(int rasterAll, const char* captureDir, const char* frameLog);
extern "C" void harness_dk_configure(int rasterAll, const char* captureDir, const char* frameLog);

uint32_t harness_frame = 0;
static uint32_t g_frameLimit = 600;
static bool g_quit = false;
static std::string g_capturePrefix;
static std::vector<std::pair<uint32_t, std::string>> g_captures;
static bool g_captureNow = false;
static std::string g_captureName;
static bool g_docked = true;
static FILE* g_noteFile = nullptr;
static FILE* g_jitMap = nullptr;
static std::string g_jitCodePath;
extern "C" void harness_jit_dump_code(const void* code, size_t bytes) {
    if (g_jitCodePath.empty()) return;
    FILE* f = fopen(g_jitCodePath.c_str(), "wb"); if (!f) return;
    uint64_t base = (uint64_t)(uintptr_t)code; fwrite(&base, 8, 1, f); fwrite(code, 1, bytes, f); fclose(f);
}
static FILE* g_jitCats = nullptr;
extern "C" void harness_jit_cats(const void* code, uint32_t words, const uint8_t* cat, const uint8_t* op) {
    if (!g_jitMap) return;
    if (!g_jitCats) g_jitCats = fopen((g_jitCodePath.substr(0, g_jitCodePath.size() - 5) + ".cats").c_str(), "wb");
    if (!g_jitCats) return;
    uint64_t base = (uint64_t)(uintptr_t)code; fwrite(&base, 8, 1, g_jitCats); fwrite(&words, 4, 1, g_jitCats);
    fwrite(cat, 1, words, g_jitCats); fwrite(op, 1, words, g_jitCats);
}
extern "C" void harness_jit_note(uint32_t entry, uint32_t nOps, const void* code, uint32_t bytes) {
    if (!g_jitMap) return;
    if (!code) { fprintf(g_jitMap, "FLUSH %u\n", harness_frame); if (g_jitCats) { uint64_t z = 0; uint32_t w = 0; fwrite(&z, 8, 1, g_jitCats); fwrite(&w, 4, 1, g_jitCats); } }
    else fprintf(g_jitMap, "%08x %u %llx %u %u\n", entry, nOps, (unsigned long long)(uintptr_t)code, bytes, harness_frame);
    if (harness_frame % 64 == 0) { fflush(g_jitMap); if (g_jitCats) fflush(g_jitCats); }
}

extern "C" void harness_mark_region(uint32_t id) { __asm__ __volatile__("" :: "r"(id) : "memory"); }

extern "C" void harness_note(const char* fmt, ...) {
    char buf[1024]; va_list ap; va_start(ap, fmt); int n = vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (n < 0) return;
    if (g_noteFile) { fputs(buf, g_noteFile); fflush(g_noteFile); }
    lsys_write_all(2, buf, (size_t)std::min<int>(n, (int)sizeof buf - 1));
}

// ------------------------------------------------------------------ input script
struct ScriptEvent { uint32_t frame; int player; uint64_t buttons; int lx, ly, rx, ry; int kind; std::string text; };
enum { EV_PAD = 0, EV_CONNECT, EV_CAPTURE, EV_QUIT, EV_DOCK, EV_NAME, EV_POKE, EV_DUMP };
static std::vector<ScriptEvent> g_events;
static size_t g_nextEvent = 0;
struct PlayerInput { uint64_t buttons = 0; int lx = 0, ly = 0, rx = 0, ry = 0; };
static PlayerInput g_input[4];
static uint32_t g_connectedMask = 1;   // player bits
static std::string g_keyboardName = "TESTER";

static uint64_t parseButtons(const char* s) {
    static const struct { const char* n; uint64_t b; } names[] = {
        {"A", HidNpadButton_A}, {"B", HidNpadButton_B}, {"X", HidNpadButton_X}, {"Y", HidNpadButton_Y},
        {"LSTICK", HidNpadButton_StickL}, {"RSTICK", HidNpadButton_StickR}, {"L", HidNpadButton_L}, {"R", HidNpadButton_R},
        {"ZL", HidNpadButton_ZL}, {"ZR", HidNpadButton_ZR}, {"PLUS", HidNpadButton_Plus}, {"MINUS", HidNpadButton_Minus},
        {"LEFT", HidNpadButton_Left}, {"UP", HidNpadButton_Up}, {"RIGHT", HidNpadButton_Right}, {"DOWN", HidNpadButton_Down},
        {"LSL", HidNpadButton_LeftSL}, {"LSR", HidNpadButton_LeftSR}, {"RSL", HidNpadButton_RightSL}, {"RSR", HidNpadButton_RightSR},
    };
    uint64_t b = 0; std::string t(s);
    if (t == "-" || t.empty()) return 0;
    size_t p = 0;
    while (p <= t.size()) {
        size_t q = t.find('+', p); if (q == std::string::npos) q = t.size();
        std::string tok = t.substr(p, q - p);
        bool ok = false;
        for (auto& n : names) if (tok == n.n) { b |= n.b; ok = true; }
        if (!ok) harness_note("[harness] unknown button '%s'\n", tok.c_str());
        p = q + 1;
    }
    return b;
}

static bool loadScript(const char* path) {
    FILE* f = fopen(path, "rb"); if (!f) { harness_note("[harness] cannot open script %s\n", path); return false; }
    char line[512]; uint32_t base = 0;
    while (fgets(line, sizeof line, f)) {
        char* hash = strchr(line, '#'); if (hash) *hash = 0;
        char a[64] = {}, b[64] = {}, c[256] = {}; int lx = 0, ly = 0, rx = 0, ry = 0;
        int n = sscanf(line, "%63s %63s %255s %d %d %d %d", a, b, c, &lx, &ly, &rx, &ry);
        if (n < 2) continue;
        ScriptEvent e{};
        // "+N" frame offsets are relative to the previous event's frame.
        e.frame = a[0] == '+' ? base + (uint32_t)strtoul(a + 1, nullptr, 10) : (uint32_t)strtoul(a, nullptr, 10);
        base = e.frame;
        if (!strcmp(b, "QUIT")) e.kind = EV_QUIT;
        else if (!strcmp(b, "CAPTURE")) { e.kind = EV_CAPTURE; e.text = n >= 3 ? c : "frame"; }
        else if (!strcmp(b, "CONNECT")) { e.kind = EV_CONNECT; e.player = (int)strtoul(c, nullptr, 0); }
        else if (!strcmp(b, "DOCKED")) { e.kind = EV_DOCK; e.player = 1; }
        else if (!strcmp(b, "HANDHELD")) { e.kind = EV_DOCK; e.player = 0; }
        else if (!strcmp(b, "NAME")) { e.kind = EV_NAME; e.text = c; }
        else if (!strcmp(b, "POKE")) { e.kind = EV_POKE; e.text = c; }      // POKE addr:hexbytes
        else if (!strcmp(b, "DUMP")) { e.kind = EV_DUMP; e.text = c; }      // DUMP addr:len
        else if (b[0] == 'P' && b[1] >= '1' && b[1] <= '4') {
            e.kind = EV_PAD; e.player = b[1] - '1'; e.buttons = n >= 3 ? parseButtons(c) : 0;
            e.lx = lx; e.ly = ly; e.rx = rx; e.ry = ry;
        } else { harness_note("[harness] bad script line: %s", line); continue; }
        g_events.push_back(e);
    }
    fclose(f);
    harness_note("[harness] script %s: %zu events\n", path, g_events.size());
    return true;
}

// "*BASE+OFF+OFF..." dereferences the 32-bit guest pointer at BASE, then adds offsets.
static uint32_t scriptAddress(const char* t) {
    if (t[0] != '*') return (uint32_t)strtoul(t, nullptr, 16);
    // "*A+B*+C": deref(A)+B, then '*' dereferences the running address again.
    char* end = nullptr; uint32_t addr = (uint32_t)strtoul(t + 1, &end, 16);
    auto deref = [](uint32_t a) -> uint32_t {
        const uint32_t* p = (const uint32_t*)tj::engine::GuestPtrRawConst(a, 4);
        if (tj::engine::GuestMemoryFaultPending()) return 0u;
        uint32_t v = *p; if (v & 0x80000000u) v &= 0x0FFFFFFFu; return v; }; // GPU-view pointers
    addr = deref(addr);
    while (end && (*end == '+' || *end == '*')) {
        if (*end == '*') { addr = deref(addr); ++end; }
        else addr += (uint32_t)strtoul(end + 1, &end, 16);
    }
    return addr;
}
static void applyEvents() {
    while (g_nextEvent < g_events.size() && g_events[g_nextEvent].frame <= harness_frame) {
        const auto& e = g_events[g_nextEvent++];
        switch (e.kind) {
        case EV_PAD: g_input[e.player] = { e.buttons, e.lx, e.ly, e.rx, e.ry }; break;
        case EV_CONNECT: g_connectedMask = (uint32_t)e.player & 15u; break;
        case EV_CAPTURE: g_captureNow = true; g_captureName = e.text; break;
        case EV_QUIT: g_quit = true; break;
        case EV_DOCK: g_docked = e.player != 0; break;
        case EV_NAME: g_keyboardName = e.text; break;
        case EV_POKE: {
            const char* t = e.text.c_str(); const char* colon = strchr(t, ':'); if (!colon) break;
            uint32_t addr = scriptAddress(t); std::vector<uint8_t> bytes;
            for (const char* q = colon + 1; q[0] && q[1]; q += 2) { char h[3] = { q[0], q[1], 0 }; bytes.push_back((uint8_t)strtoul(h, nullptr, 16)); }
            if (bytes.empty()) break;
            uint8_t* dst = (uint8_t*)tj::engine::GuestPtrRaw(addr, bytes.size());
            if (!tj::engine::GuestMemoryFaultPending()) memcpy(dst, bytes.data(), bytes.size());
            harness_note("[harness] poke %08X len=%zu at frame %u\n", addr, bytes.size(), harness_frame);
            break; }
        case EV_DUMP: {
            const char* t = e.text.c_str(); const char* colon = strchr(t, ':'); if (!colon) break;
            uint32_t addr = scriptAddress(t), len = (uint32_t)strtoul(colon + 1, nullptr, 0);
            const uint8_t* src = (const uint8_t*)tj::engine::GuestPtrRawConst(addr, len);
            if (tj::engine::GuestMemoryFaultPending()) break;
            uint64_t fnv = 1469598103934665603ull; for (uint32_t i = 0; i < len; ++i) { fnv ^= src[i]; fnv *= 1099511628211ull; }
            for (uint32_t at = 0; at < len; at += 256) {   // notes are limited to 1 KiB per line
                std::string hex; char tmp[4];
                for (uint32_t i = at; i < len && i < at + 256; ++i) { snprintf(tmp, sizeof tmp, "%02x", src[i]); hex += tmp; }
                harness_note("[harness] dump %08X frame=%u +%X fnv=%016llx %s\n", addr, harness_frame, at, (unsigned long long)fnv, hex.c_str());
            }
            break; }
        }
    }
}

static bool g_captureNext = false; static std::string g_captureNextName;
// Runtime-requested capture (harness diagnostics): the next presented frame is rasterized.
extern "C" void harness_request_capture(const char* name) { g_captureNext = true; g_captureNextName = name ? name : "req"; }
extern "C" void harness_on_present(void) {
    // One virtual display interval per presentation. The guest and every host
    // timer therefore observe an exact 60 Hz cadence.
    static uint64_t nextVsync = 0;
    const uint64_t period = 19200000ull / 60ull;
    uint64_t now = harness_virtual_ticks;
    if (!nextVsync) nextVsync = (now / period + 1) * period;
    if (now < nextVsync) harness_virtual_ticks = nextVsync;
    nextVsync = ((uint64_t)harness_virtual_ticks / period + 1) * period;
    ++harness_frame;
    g_captureNow = false;
    applyEvents();
    if (g_captureNext && !g_captureNow) { g_captureNow = true; g_captureName = g_captureNextName; g_captureNext = false; }
    if (harness_frame >= g_frameLimit) g_quit = true;
}
extern "C" int harness_capture_requested(void) { return g_captureNow ? 1 : 0; }
extern "C" const char* harness_capture_name(void) { return g_captureName.c_str(); }

// ------------------------------------------------------------------ process entry
extern "C" int harness_main(int argc, char** argv) {
    const char* script = nullptr; const char* notes = nullptr; const char* captures = "captures"; const char* frameLog = nullptr; int rasterAll = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--sdmc") && i + 1 < argc) snprintf(harness_sdmc_root, sizeof harness_sdmc_root, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--script") && i + 1 < argc) script = argv[++i];
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) g_frameLimit = (uint32_t)strtoul(argv[++i], nullptr, 10);
        else if (!strcmp(argv[i], "--notes") && i + 1 < argc) notes = argv[++i];
        else if (!strcmp(argv[i], "--handheld")) g_docked = false;
        else if (!strcmp(argv[i], "--raster-all")) rasterAll = 1;
        else if (!strcmp(argv[i], "--no-hash")) rasterAll = -1;
        else if (!strcmp(argv[i], "--captures") && i + 1 < argc) captures = argv[++i];
        else if (!strcmp(argv[i], "--frame-log") && i + 1 < argc) frameLog = argv[++i];
        else if (!strcmp(argv[i], "--jit-map") && i + 1 < argc) { g_jitMap = fopen(argv[++i], "wb"); g_jitCodePath = std::string(argv[i]) + ".code"; }
    }
    if (notes) g_noteFile = fopen(notes, "wb");
    if (script && !loadScript(script)) return 2;
    harness_gl_configure(rasterAll, captures, frameLog);
    harness_dk_configure(rasterAll, captures, frameLog);
    applyEvents();
    char arg0[] = "sdmc:/switch/wotw_nx/wotw_nx.nro";
    char* gargv[] = { arg0, nullptr };
    harness_note("[harness] sdmc=%s frames=%u\n", harness_sdmc_root, g_frameLimit);
    const uint64_t start = harness_real_ns();
    int rc = game_main(1, gargv);
    harness_note("[harness] game_main returned %d after %u frames, %.1f s host time\n", rc, harness_frame,
                 (harness_real_ns() - start) / 1e9);
    if (g_noteFile) fclose(g_noteFile);
    return rc;
}

// ------------------------------------------------------------------ kernel / env
extern "C" {
void svcSleepThread(s64 nano) { if (nano > 0) harness_advance_ns((uint64_t)nano); lsys0(LSYS_sched_yield); }
Result svcGetInfo(u64* out, u32 id0, Handle handle, u64 id1) {
    (void)handle; (void)id1;
    if (id0 == InfoType_ThreadTickCount || id0 == InfoType_ThreadTickCountDeprecated) { *out = harness_virtual_ticks; return 0; }
    if (id0 == InfoType_UsedMemorySize) { *out = 512ull << 20; return 0; }
    if (id0 == InfoType_TotalMemorySize) { *out = 3285ull << 20; return 0; }
    *out = 0; return MAKERESULT(1, 2);
}
u32 hosversionGet(void) { return MAKEHOSVERSION(20, 1, 0); }
bool envIsSyscallHinted(unsigned svc) { (void)svc; return true; }
static Thread g_mainThread = { 0, false, nullptr, nullptr, 0x100000, nullptr, nullptr, nullptr };
Thread* threadGetSelf(void) { return &g_mainThread; }

// libnx JIT: a single RWX mapping provides both aliases under qemu-user.
Result jitCreate(Jit* j, size_t size) {
    memset(j, 0, sizeof *j);
    // HARNESS_JIT_MAX_KB=<kb>: refuse larger requests (exercises the smaller-cache retry).
    if (const char* m = getenv("HARNESS_JIT_MAX_KB")) if (size > (size_t)strtoul(m, nullptr, 0) << 10) return 0xD401;
    void* p = lsys_mmap(nullptr, size, L_PROT_READ | L_PROT_WRITE | L_PROT_EXEC, L_MAP_PRIVATE | L_MAP_ANONYMOUS);
    if (!p) return MAKERESULT(1, 3);
    j->type = JitType_CodeMemory; j->size = size; j->src_addr = p; j->rx_addr = p; j->rw_addr = p; j->is_executable = true;
    return 0;
}
Result jitClose(Jit* j) { if (j->src_addr) lsys2(LSYS_munmap, (long)j->src_addr, (long)j->size); memset(j, 0, sizeof *j); return 0; }
Result jitTransitionToWritable(Jit* j) { j->is_executable = false; return 0; }
Result jitTransitionToExecutable(Jit* j) { j->is_executable = true; return 0; }

void armDCacheFlush(void* addr, size_t size) { (void)addr; (void)size; }
void armDCacheClean(void* addr, size_t size) { (void)addr; (void)size; }
void armICacheInvalidate(void* addr, size_t size) { __builtin___clear_cache((char*)addr, (char*)addr + size); }

// ------------------------------------------------------------------ random
// Deterministic stand-in for the kernel entropy (HARNESS_RANDOM_SEED selects a stream).
static u64 g_randomState = 0;
u64 randomGet64(void) {
    if (!g_randomState) { const char* e = getenv("HARNESS_RANDOM_SEED"); g_randomState = e ? strtoull(e, nullptr, 0) | 1 : 0x243F6A8885A308D3ull; }
    u64 z = (g_randomState += 0x9E3779B97F4A7C15ull); z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; return z ^ (z >> 31);
}
void randomGet(void* buf, size_t len) { u8* p = (u8*)buf; while (len) { u64 v = randomGet64(); size_t n = len < 8 ? len : 8; memcpy(p, &v, n); p += n; len -= n; } }

// ------------------------------------------------------------------ applet
bool appletMainLoop(void) { return !g_quit; }
void appletHook(AppletHookCookie* cookie, AppletHookFn callback, void* param) { if (cookie) { cookie->callback = callback; cookie->param = param; } }
Result appletLockExit(void) { return 0; }
Result appletUnlockExit(void) { return 0; }
AppletFocusState appletGetFocusState(void) { return AppletFocusState_InFocus; }
AppletOperationMode appletGetOperationMode(void) { return g_docked ? AppletOperationMode_Console : AppletOperationMode_Handheld; }
AppletType appletGetAppletType(void) { return AppletType_Application; }
ApmPerformanceMode appletGetPerformanceMode(void) { return g_docked ? ApmPerformanceMode_Boost : ApmPerformanceMode_Normal; }

// ------------------------------------------------------------------ input
void padConfigureInput(u32 max_players, u32 style_set) { (void)max_players; (void)style_set; }
void padInitializeWithMask(PadState* pad, u64 mask) {
    memset(pad, 0, sizeof *pad);
    pad->id_mask = (u8)(mask & 0xff); pad->read_handheld = (mask >> HidNpadIdType_Handheld) & 1;
}
void padUpdate(PadState* pad) {
    pad->buttons_old = pad->buttons_cur;
    uint64_t buttons = 0; bool connected = false; HidAnalogStickState l = {}, r = {};
    pad->active_id_mask = 0; pad->active_handheld = false;
    for (unsigned i = 0; i < 4; ++i) {
        if (!(pad->id_mask & (1u << i)) || !(g_connectedMask & (1u << i))) continue;
        if (!connected) { l = { g_input[i].lx, g_input[i].ly }; r = { g_input[i].rx, g_input[i].ry }; }
        connected = true; pad->active_id_mask |= (u8)(1u << i); buttons |= g_input[i].buttons;
    }
    if (pad->read_handheld && !g_docked && !connected) {
        connected = true; pad->active_handheld = true; buttons |= g_input[0].buttons;
        l = { g_input[0].lx, g_input[0].ly }; r = { g_input[0].rx, g_input[0].ry };
    }
    pad->style_set = connected ? (pad->active_handheld ? HidNpadStyleTag_NpadHandheld : HidNpadStyleTag_NpadFullKey) : 0;
    pad->attributes = connected ? HidNpadAttribute_IsConnected : 0;
    pad->buttons_cur = buttons;
    pad->sticks[0] = l; pad->sticks[1] = r;
    if (l.x < -16384) pad->buttons_cur |= HidNpadButton_StickLLeft;
    if (l.x > 16384) pad->buttons_cur |= HidNpadButton_StickLRight;
    if (l.y < -16384) pad->buttons_cur |= HidNpadButton_StickLDown;
    if (l.y > 16384) pad->buttons_cur |= HidNpadButton_StickLUp;
}
Result hidSetNpadJoyHoldType(HidNpadJoyHoldType type) { (void)type; return 0; }
void hidLaCreateControllerSupportArg(HidLaControllerSupportArg* arg) { memset(arg, 0, sizeof *arg); }
static bool harness_keyboard_applet_running();
Result hidLaShowControllerSupportForSystem(HidLaControllerSupportResultInfo* info, const HidLaControllerSupportArg* arg, bool flag) {
    (void)arg; (void)flag;
    if (harness_keyboard_applet_running()) {
        harness_note("[harness] FATAL: controller applet started while the inline keyboard applet is running (hardware: am fatal 2202-1044)\n");
        if (info) memset(info, 0, sizeof *info);
        return 0x828CA;
    }
    if (info) { memset(info, 0, sizeof *info); info->player_count = (s8)__builtin_popcount(g_connectedMask); info->selected_id = HidNpadIdType_No1; }
    harness_note("[harness] controller applet -> %d players\n", __builtin_popcount(g_connectedMask));
    // HARNESS_APPLET_MS: model the real applet, which blocks the game thread for
    // seconds while the Switch audio thread keeps consuming queued audio.
    if (const char* ms = getenv("HARNESS_APPLET_MS")) {
        const uint64_t total = strtoull(ms, nullptr, 0), step = 19200000ull / 200ull; // 5 ms
        for (uint64_t t = 0; t < total; t += 5) { harness_virtual_ticks += step; tj::snd::AudioPump(); }
        harness_note("[harness] controller applet blocked the game thread for %llu ms\n", (unsigned long long)total);
    }
    return 0;
}

// ------------------------------------------------------------------ audio output
// Buffers are consumed at 48 kHz of virtual time. Output is optionally captured.
static std::vector<AudioOutBuffer*> g_audioQueue;
static uint64_t g_audioConsumedTick = 0;
static bool g_audioStarted = false;
static AudioOutBuffer* g_released = nullptr;
static FILE* g_wav = nullptr;
Result audoutInitialize(void) { g_audioQueue.clear(); g_released = nullptr; return 0; }
void audoutExit(void) { g_audioQueue.clear(); g_released = nullptr; }
u32 audoutGetSampleRate(void) { return 48000; }
u32 audoutGetChannelCount(void) { return 2; }
Result audoutStartAudioOut(void) { g_audioStarted = true; g_audioConsumedTick = harness_virtual_ticks; return 0; }
Result audoutStopAudioOut(void) { g_audioStarted = false; return 0; }
Result audoutAppendAudioOutBuffer(AudioOutBuffer* b) { b->next = nullptr; g_audioQueue.push_back(b); return 0; }
static void audioAdvance() {
    if (!g_audioStarted) return;
    for (;;) {
        if (g_audioQueue.empty()) { g_audioConsumedTick = harness_virtual_ticks; return; }
        AudioOutBuffer* b = g_audioQueue.front();
        const uint64_t frames = b->data_size / 4;
        const uint64_t ticks = frames * 19200000ull / 48000ull;
        if (harness_virtual_ticks - g_audioConsumedTick < ticks) return;
        g_audioConsumedTick += ticks;
        g_audioQueue.erase(g_audioQueue.begin());
        if (g_wav) fwrite(b->buffer, 1, b->data_size, g_wav);
        b->next = g_released; g_released = b;
    }
}
Result audoutGetReleasedAudioOutBuffer(AudioOutBuffer** out, u32* count) {
    audioAdvance();
    // Return in submission order (libnx returns a linked list of released buffers).
    AudioOutBuffer* rev = nullptr; u32 n = 0;
    while (g_released) { AudioOutBuffer* x = g_released; g_released = x->next; x->next = rev; rev = x; ++n; }
    *out = rev; *count = n; return 0;
}

// ------------------------------------------------------------------ power / clocks
Result psmInitialize(void) { return 0; }
void psmExit(void) {}
// v0.93 SaltyNX overlay path: there is no SaltyNX in the harness (the named port is
// not found), so only the connection attempt runs.
Result svcConnectToNamedPort(Handle* out, const char* name) { (void)name; *out = INVALID_HANDLE; return 0xF201; }
Result svcCloseHandle(Handle h) { (void)h; return 0; }
Result svcSendSyncRequest(Handle h) { (void)h; return 0xF601; }
void shmemLoadRemote(SharedMemory* s, Handle h, size_t size, Permission perm) { memset(s, 0, sizeof *s); s->handle = h; s->size = size; s->perm = perm; }
Result shmemMap(SharedMemory* s) { (void)s; return 0xCA01; }
Result shmemClose(SharedMemory* s) { memset(s, 0, sizeof *s); return 0; }
void smExit(void) {}
Result smInitialize(void) { return 0; }
// v0.94.1: the overlay checks the sm: session before lending it (never reached here:
// the SaltySD port is not found) and may read the session count for its log.
static Service g_smShim = { 1, 1, 0, 0 };
Service* smGetServiceSession(void) { return &g_smShim; }
Result svcGetResourceLimitCurrentValue(s64* out, Handle h, LimitableResource which) { (void)h; (void)which; *out = 0; return MAKERESULT(1, 2); }
Result svcGetResourceLimitLimitValue(s64* out, Handle h, LimitableResource which) { (void)h; (void)which; *out = 0; return MAKERESULT(1, 2); }
Result psmGetChargerType(PsmChargerType* out) { *out = PsmChargerType_EnoughPower; return 0; }
static u32 g_rates[3] = { 1020000000u, 768000000u, 1600000000u };
Result pcvInitialize(void) { return 0; }
void pcvExit(void) {}
Result pcvSetClockRate(PcvModule module, u32 hz) { (void)module; (void)hz; return 0; }
Result pcvGetClockRate(PcvModule module, u32* out_hz) { (void)module; *out_hz = g_rates[0]; return 0; }
Result pcvGetPossibleClockRates(PcvModule module, u32* rates, s32 max_count, PcvClockRatesListType* type, s32* count) {
    (void)module; if (max_count > 0) rates[0] = g_rates[0]; *type = PcvClockRatesListType_Discrete; *count = 1; return 0;
}
Result clkrstInitialize(void) { return 0; }
void clkrstExit(void) {}
Result clkrstOpenSession(ClkrstSession* s, PcvModuleId id, u32 unk) { (void)unk; memset(s, 0, sizeof *s); (void)id; return 0; }
void clkrstCloseSession(ClkrstSession* s) { (void)s; }
Result clkrstSetClockRate(ClkrstSession* s, u32 hz) { (void)s; (void)hz; return 0; }
Result clkrstGetClockRate(ClkrstSession* s, u32* out) { (void)s; *out = g_rates[0]; return 0; }
Result clkrstGetPossibleClockRates(ClkrstSession* s, u32* rates, s32 max_count, PcvClockRatesListType* type, s32* count) {
    (void)s; if (max_count > 0) rates[0] = g_rates[0]; *type = PcvClockRatesListType_Discrete; *count = 1; return 0;
}

// ------------------------------------------------------------------ inline keyboard
// Library-applet model: the inline keyboard is a running library applet from
// swkbdInlineLaunchForLibraryApplet until swkbdInlineClose. Hardware (v0.92, FW 23)
// fatals in am when the controller applet is started beside it; the harness reports
// that as "[harness] FATAL" and fails the applet call.
static SwkbdDecidedEnterCb g_kbEnter = nullptr; static VoidFn g_kbCancel = nullptr;
static SwkbdChangedStringCb g_kbChanged = nullptr; static SwkbdMovedCursorCb g_kbMoved = nullptr;
static bool g_kbLaunched = false, g_kbShown = false; static unsigned g_kbLaunches = 0, g_kbCloses = 0;
// v0.94 typing model: after Appear the initial text is reported (ChangedString), then the
// script's name is typed one character every 3 updates ('_' = space, '<' = backspace, '{' = cursor to
// the start, '}' = cursor to the end, '!' = cancel at the end), then held 40 updates and
// decided with the resulting text. Every change is reported like the system keyboard.
static std::string g_kbText; static int g_kbCursor = 0; static size_t g_kbStep = 0; static int g_kbTick = 0; static bool g_kbCancelAtEnd = false;
static void kbReport(bool moved) {
    if (moved && g_kbMoved) { SwkbdMovedCursorArg a{}; a.stringLen = (u32)g_kbText.size(); a.cursorPos = g_kbCursor; g_kbMoved(g_kbText.c_str(), &a); return; }
    if (g_kbChanged) { SwkbdChangedStringArg a{}; a.stringLen = (u32)g_kbText.size(); a.dicStartCursorPos = a.dicEndCursorPos = -1; a.cursorPos = g_kbCursor; g_kbChanged(g_kbText.c_str(), &a); }
}
Result swkbdInlineCreate(SwkbdInline* s) { memset(s, 0, sizeof *s); g_kbChanged = nullptr; g_kbMoved = nullptr; return 0; }
Result swkbdInlineClose(SwkbdInline* s) { (void)s; g_kbShown = false; if (g_kbLaunched) ++g_kbCloses; g_kbLaunched = false;
    harness_note("[harness] keyboard applet closed launches=%u closes=%u\n", g_kbLaunches, g_kbCloses); return 0; }
Result swkbdInlineLaunchForLibraryApplet(SwkbdInline* s, u8 mode, u8 unk) { (void)s; (void)mode; (void)unk;
    if (g_kbLaunched) harness_note("[harness] FATAL: inline keyboard launched twice without close\n");
    g_kbLaunched = true; ++g_kbLaunches; harness_note("[harness] keyboard applet launched launches=%u\n", g_kbLaunches); return 0; }
void swkbdInlineSetDecidedEnterCallback(SwkbdInline* s, SwkbdDecidedEnterCb cb) { (void)s; g_kbEnter = cb; }
void swkbdInlineSetDecidedCancelCallback(SwkbdInline* s, VoidFn cb) { (void)s; g_kbCancel = cb; }
void swkbdInlineSetChangedStringCallback(SwkbdInline* s, SwkbdChangedStringCb cb) { (void)s; g_kbChanged = cb; }
void swkbdInlineSetMovedCursorCallback(SwkbdInline* s, SwkbdMovedCursorCb cb) { (void)s; g_kbMoved = cb; }
void swkbdInlineMakeAppearArg(SwkbdAppearArg* arg, SwkbdType type) { memset(arg, 0, sizeof *arg); arg->type = type; }
void swkbdInlineSetInputText(SwkbdInline* s, const char* str) { (void)s; g_kbText = str ? str : ""; g_kbCursor = (int)g_kbText.size(); }
void swkbdInlineSetCursorPos(SwkbdInline* s, s32 pos) { (void)s; g_kbCursor = pos < 0 ? 0 : pos > (s32)g_kbText.size() ? (int)g_kbText.size() : pos; }
void swkbdInlineAppear(SwkbdInline* s, const SwkbdAppearArg* arg) { (void)s; (void)arg; g_kbShown = true; g_kbStep = 0; g_kbTick = 0; g_kbCancelAtEnd = false;
    if (!g_kbLaunched) harness_note("[harness] FATAL: keyboard appear without a launched applet\n"); }
static bool harness_keyboard_applet_running() { return g_kbLaunched; }
Result swkbdInlineUpdate(SwkbdInline* s, SwkbdState* out) {
    (void)s;
    if (g_kbShown) {
        if (g_kbTick++ == 0) kbReport(false);   // the initial text, as the system keyboard reports it
        else if (g_kbTick % 3 == 0 && g_kbStep < g_keyboardName.size()) {
            char c = g_keyboardName[g_kbStep++]; bool moved = false; if (c == '_') c = ' ';   // script names have no spaces
            if (c == '<') { if (g_kbCursor > 0) { g_kbText.erase((size_t)g_kbCursor - 1, 1); --g_kbCursor; } }
            else if (c == '{') { g_kbCursor = 0; moved = true; }
            else if (c == '}') { g_kbCursor = (int)g_kbText.size(); moved = true; }
            else if (c == '!') g_kbCancelAtEnd = true;
            else { g_kbText.insert((size_t)g_kbCursor, 1, c); ++g_kbCursor; }
            harness_note("[harness] keyboard typed '%c' text='%s' cursor=%d\n", c, g_kbText.c_str(), g_kbCursor); kbReport(moved);
        } else if (g_kbStep >= g_keyboardName.size() && g_kbTick >= (int)g_keyboardName.size() * 3 + 40) {
            g_kbShown = false;
            if (g_kbCancelAtEnd) { harness_note("[harness] keyboard canceled\n"); if (g_kbCancel) g_kbCancel(); }
            else { harness_note("[harness] keyboard -> '%s'\n", g_kbText.c_str()); if (g_kbEnter) g_kbEnter(g_kbText.c_str(), nullptr); }
        }
    }
    if (out) *out = g_kbShown ? SwkbdState_Shown : SwkbdState_Initialized;
    return 0;
}

// ------------------------------------------------------------------ display
static NWindow g_window;
NWindow* nwindowGetDefault(void) { return &g_window; }
} // extern "C"
