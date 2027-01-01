// THE BLOCK JIT, MILESTONE M2 — aarch64 EMISSION (M2a) + DIRECT-BRANCH LINKING (M2b).
// port/JIT_PLAN.md §2, §5 M2.  aarch64 ONLY.
//
// ⚠ This file is #included into jit_blocks.cpp (which x86_interp.cpp includes inside
// `#if defined(__aarch64__)`), INSIDE `namespace jit { namespace { ... } }` and AFTER
// JitOp/Block/the block-cache globals exist. That placement is the same correctness
// argument M1 made: the emitted code's operands come from the SAME decoder
// (TryCacheSite), and everything it does not express in-line is a CALL to the SAME
// helper the interpreter's switch calls (X87Exec; st8/st16/st32 through JitStoreSlow),
// in the same translation unit, not a copy of it.
//
// WHAT M2 REMOVES that M1 could not:
//   * the guest register file — the 8 GPRs live in w19..w26 for a whole chain, so an
//     operand read is a register, not `ldrb form; ldrsb idx; ldr [x27, idx lsl 2]`;
//   * per-instruction threaded dispatch (`goto *g_lbl[o->form]`) and the 20-byte JitOp
//     record loads behind it — the work becomes straight-line native code;
//   * (M2b) the DISPATCHER ROUND-TRIP every 4.45 instructions, which M1 measured as the
//     substrate's dominant remaining tax. A direct branch to a known in-window VA
//     patches itself, on first take, into a `b` to the successor block's PROLOGUE.
//     Prologue — never past it — is what keeps SMC self-healing (§1.3.1): a stale
//     successor still re-checks its own generation list and exits.
//
// WHAT IS DELIBERATELY *NOT* INLINED (JIT_PLAN D3/D4 — one owner of truth per fact):
//   * x87: every x87 instruction is a `blr` to X87Exec with (op, modrm, ea) exactly as
//     the interpreter passes them. Inlining is M3 and will be GENERATED FROM
//     x87_fast.cpp when it happens. Calling keeps blocks LONG (an x87 op does not end a
//     block), which is what M2 needs from it.
//   * the guest→host boundary: any transfer leaving the exec window stores eip and
//     returns to the dispatcher, so HostEscape/DispatchTryInvoke and every A/B switch
//     (TJ_ENG_NODISPATCH / GATECALL / RAWHOOKS) keep working untouched.
//   * store SEMANTICS: the emitted barrier only decides "can this store possibly matter
//     to the SMC bookkeeping?" — when it can, the store itself is performed by the
//     shared st8/st16/st32 inside JitStoreSlow.
//
// TWO PREMISES BORROWED FROM x86_interp.cpp, stated so a future edit trips over them:
//   (P1) ParseHotModRM leaves scale==0 when idx==-1, and base/idx are -1 or 0..7
//        (identical to the premise jit_blocks.cpp's EA() documents);
//   (P2) JitArmed() is false whenever the taint audit is armed (g_auditN != 0), so
//        emitted loads and stores may skip Audit() — the plan states this as the rule
//        (§2.4 "the JIT refuses to engage"), JitArmed() enforces it, and this is the
//        only place that spends it.
//
// REGISTER PINNING (§2.2, with ONE deliberate deviation — see g_jitRetOut):
//   w19..w26  guest EAX ECX EDX EBX ESP EBP ESI EDI  (32-bit writes zero-extend, which
//             IS the gptr rule: x19..x26 are directly usable as host addresses)
//   x27       CpuState*        x28  chain accumulator (retired - budget)
//   x14       &g_jitGuard, hoisted per block (any call invalidates it)
//   x16/x17   literal + call scratch     w0..w13, w15  scratch
//   AAPCS64 guarantees every helper preserves x19..x28, so a call needs no state sync.

#if defined(TJ_SWITCH_TRANSLATED)
#include <switch.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif
#include <cerrno>
#include <cstddef>

// (already inside jit_blocks.cpp's anonymous namespace — see the header comment)
using namespace a64;

// ------------------------------------------------------------------ pinned-register map
constexpr uint32_t X_CPU   = 27;   // CpuState*
constexpr uint32_t W_FLAGS = 30;   // EFLAGS while chaining; caller LR saved by enter thunk.
constexpr uint32_t X_ACC   = 28;   // chain accumulator: retired - budget (negative = budget left)
constexpr uint32_t X_GUARD = 14;   // &g_jitGuard, block-hoisted
constexpr uint32_t X_P0    = 16;   // literal/pointer scratch
constexpr uint32_t X_P1    = 17;   // call target / second pointer scratch
constexpr uint32_t W_EA    = 9;    // computed effective address
constexpr uint32_t W_MEM   = 10;   // loaded memory operand / materialized immediate
constexpr uint32_t W_RES   = 11;   // ALU result with no guest-register destination
constexpr uint32_t W_AB    = 12;   // a^b — the AF input, live across the ALU op
constexpr uint32_t W_F0    = 13;   // flag accumulator / barrier temp / eip temp
constexpr uint32_t W_F1    = 15;   // flag temp / barrier temp
constexpr uint32_t W_F2    = 8;    // flag temp (the merge mask)
// Two more caller-saved temps, used only inside a single stencil with no call in between.
// Deliberately NOT w0/w1: EmitStore's slow-path tail marshals its arguments there, and its
// own comment records that the ea/val registers must stay clear of them.
constexpr uint32_t W_T0    = 2;    // byte ALU: the 32-bit wide sum/difference
constexpr uint32_t W_T1    = 3;    // byte ALU: the left operand, live to the end for OF/AF

inline uint32_t GReg(int i) { return 19u + (uint32_t)(i & 7); }

constexpr uint32_t OFF_R = 0, OFF_EIP = 32, OFF_EFL = 36;
static_assert(offsetof(CpuState, r) == OFF_R, "CpuState::r moved");
static_assert(offsetof(CpuState, eip) == OFF_EIP, "CpuState::eip moved");
static_assert(offsetof(CpuState, eflags) == OFF_EFL, "CpuState::eflags moved");

// Exit codes handed back in w0 by every exit stub.
constexpr uint32_t EX_OK  = 0;     // s.eip is set; the dispatcher just continues
constexpr uint32_t EX_X87 = 1;     // X87Exec refused at s.eip (BadDecode or #MF)
constexpr uint32_t EX_DIV = 2;     // exact x86 #DE from DIV/IDIV

// ------------------------------------------------------------------ JIT-side globals
// Everything emitted code touches lives here, at addresses baked into block literal
// pools. None of it is guest-visible; none of it is allocated below 4 GB.

// THE STORE GUARD: one byte per 64-byte code line on Switch, per page on
// direct-memory hosts. It mirrors the shared invalidator conservatively.
// guard[page] != 0 means "a store here might matter to the SMC bookkeeping", sending the
// store to JitStoreSlow — which performs it through the SHARED st8/st16/st32.
//
// ⚠ THE ONE INVARIANT: guard[] must be a SUPERSET of "SmcBar would bump this page",
// including the code-line mask on translated builds. A superset only costs speed;
// a subset is a silent stale-code bug. TrackCodeRange adds watched bytes and calls
// JitNoteCodePage immediately, and can only
// run OUTSIDE emitted code (the interpreter's cache-miss path, and Compile), so there is
// no race. RebuildGuard() re-derives the whole array from g_smcBits whenever the tier is
// (re)armed, and TJ_ENG_JIT_GUARDCHK=1 re-proves the superset property at every
// dispatcher entry instead of asserting it.
uint8_t* g_jitGuard = nullptr;
#if defined(TJ_SWITCH_TRANSLATED)
// Switch fastmem reaches the guard only after proving the EA is canonical low
// guest RAM (below 0x10000000). A 64-byte line guard covers that window in 4 MiB.
// Aliases/invalid addresses branch to JitStoreSlow before this table is indexed.
constexpr uint32_t kGuardShift = 6;
constexpr uint32_t kGuardPages = 1u << (28-kGuardShift);
#else
constexpr uint32_t kGuardShift = 12;
constexpr uint32_t kGuardPages = 1u << 20;
#endif
bool     g_guardCheck = false;

uint32_t g_jitFsBase = 0;          // Run()'s fsBase, republished per JitStep

// EFLAGS stays fully computed in w30 between helper boundaries. The thunk has
// saved the caller LR, and generated guest calls use guest stack/branch links,
// so x30 is free until a host BLR. Call publishes/reloads around every helper;
// the common epilogue publishes on every fault, slice, stale and normal exit.
// Diagnostic leaf callbacks explicitly save/restore x30. x28 remains the exact
// chain retirement accumulator. No guest arithmetic flag bit is deferred.
int64_t  g_jitRetOut = 0;          // x28 at chain exit  (retired = g_jitRetOut + budget)

// M2b's link request: an unlinked exit stub writes {patch site, target VA} here and
// returns to the dispatcher, which patches the site once it has the successor's
// prologue. Compilation therefore NEVER runs while a block is executing — the M1
// review's ExecGuard FATAL stays true under chaining, which is exactly why the request
// is a note rather than a callback.
struct LinkReq { uint32_t* site; uint64_t target; const uint32_t* sourceGen; };
static_assert(offsetof(LinkReq,sourceGen)==16,"link request source-proof ABI");
constexpr uint64_t kLinkHasSourceProof=1ull<<32; // guest target remains low32
LinkReq g_jitLinkReq = { nullptr, 0, nullptr };
uint64_t g_linkSharedProofs=0,g_linkProofRefusals=0; // cold patch decisions only

uint64_t g_jitBlockEnters = 0;     // emitted only under TJ_ENG_JIT_STATS (perturbs timing)

// ------------------------------------------------------------------ the code cache
// JIT_PLAN risk #4: plain mmap(NULL,...), FATAL below 4 GB — everything host_compat
// allocates is deliberately below 4 GB and would collide with the guest window.
// The 32 MB cap the plan specifies. Runtime-settable ONLY so a det leg can shrink it and
// actually exercise flush-all-and-recompile (TJ_ENG_JIT_CODECAP=<KB>) — a path that
// otherwise almost never runs, and the one that must never leave a link dangling.
size_t   g_codeCap = 32u << 20;
uint8_t* g_code = nullptr;          // executable alias (RX)
size_t   g_codeUsed = 0;
bool     g_codeRwx = false;        // POSIX hosts only
#if defined(TJ_SWITCH_TRANSLATED)
Jit      g_switchJit{};
bool     g_switchJitLive = false;
bool     g_switchJitCloseFailed = false;
uint8_t* g_codeRw = nullptr;        // writable alias of the same libnx JIT buffer
#endif
bool     g_emitOn = false;         // M2 emission armed (TJ_ENG_JIT_NOEMIT=1 turns it off)
bool     g_fastMemOn = false;
bool     g_r10Optimize = true;
// v0.90 masked fast memory. x18 holds host(guest VA 0); every translated access uses
// host = x18 + (ea & 0x0FFFFFFF), which always lands inside the 256 MiB backing (the
// 64 KiB below kGuestBase is an inert pad). 0x8xxxxxxx RAM aliases fold exactly as the
// shared translator folds them. Stores outside [g_codeLo,g_codeHi) cannot touch
// translated code and skip the SMC guard; stores inside it keep the original guard.
// A block discovered outside that range disables the mode and flushes (never silent).
bool     g_maskedMem = false;
bool     g_maskedDisabled = false;
uint32_t g_codeLo = 0, g_codeHi = 0;
// v0.90: register-addressed store checks start one page below the code range, so a
// store that begins below g_codeLo and straddles into it (unaligned, or 8 bytes)
// still takes the guarded path. Constant addresses are checked exactly.
uint32_t g_storeChkLo = 0;
uint64_t g_maskedStores = 0, g_maskedGuardedStores = 0;
bool     g_maskedPendingDisable = false;
void FlushAll();
// Translatable code outside [g_codeLo,g_codeHi) would make unguarded stores unsafe:
// switch the whole tier back to guarded stores and drop every emitted block.
inline void MaskedNoteCode(uint32_t lo, uint32_t hi) {
    if (g_maskedMem && (lo < g_codeLo || hi > g_codeHi) && !GuestHostCodeContains(lo, hi)) {
        printf("[jit] code %08X..%08X outside masked store range %08X..%08X; guarded stores restored\n",
               lo, hi, g_codeLo, g_codeHi);
        g_maskedPendingDisable = true;
    }
}
inline void MaskedApplyPending() {
    if (!g_maskedPendingDisable) return;
    g_maskedPendingDisable = false; g_maskedDisabled = true; g_maskedMem = false;
    FlushAll();
}
constexpr uint32_t X_MEM = 18;
void UpdateMaskedMode() {
#if defined(TJ_SWITCH_TRANSLATED)
    g_codeLo = GuestCodeLo(); g_codeHi = GuestCodeHi();
    g_storeChkLo = g_codeLo >= 4096 ? g_codeLo - 4096 : 0;
    g_maskedMem = !g_maskedDisabled && g_fastMemOn && g_r10Optimize && GuestHostBase() &&
                  GuestLowPad() >= GuestBase() && (uint64_t)GuestBase() + GuestSize() == 0x10000000ull &&
                  g_codeHi > g_codeLo && (g_codeLo & 0xFFF) == 0 && (g_codeHi & 0xFFF) == 0 &&
                  (g_codeLo >> 12) < 4096 && ((g_codeHi - g_storeChkLo) >> 12) < 4096;
    printf("[jit] masked fast memory %s code=%08X..%08X\n", g_maskedMem ? "ON" : "off", g_codeLo, g_codeHi);
#endif
}
bool     g_linkOn = true;          // M2b linking (TJ_ENG_JIT_NOLINK=1 turns it off)
uint64_t g_codeBytes = 0, g_codeFlushes = 0, g_linksMade = 0, g_linkReqs = 0;
uint64_t g_linkNoNative = 0, g_linkTargetMismatch = 0, g_linkPatchFail = 0;

// r3j: dynamic-target chaining for RET/JMP r/m/CALL r/m. Direct branches already
// self-patch, but C++-style guest code returns through an indirect target constantly.
// A tiny direct-mapped guest-VA -> native-prologue cache lets those hot returns stay
// inside the generated-code chain. The target prologue revalidates SMC generations and
// the chain budget, so a stale entry is safe; a code-cache reset clears every pointer.
constexpr uint32_t kDynBits = 16; // r10: 64K byte-PC return/indirect cache (1 MiB)
constexpr uint32_t kDynCount = 1u << kDynBits;
constexpr uint32_t kDynMask = kDynCount - 1;
struct alignas(16) DynTarget { uint32_t tag, pad; uint64_t code; };
static_assert(sizeof(DynTarget) == 16, "dynamic target cache entry ABI");
alignas(64) DynTarget g_dynTarget[kDynCount] = {};
uint64_t g_dynPublishes = 0;

inline uint32_t DynIndex(uint32_t va) {
    // r5: mix higher guest-PC bits instead of indexing only bits 2..N. The old
    // direct map made every target 32 KiB apart collide systematically, which is
    // particularly hostile to C++ return sites spread across a ~1 MiB .text image.
    if(g_r10Optimize) return (va ^ (va >> 13) ^ (va >> 21)) & kDynMask;
    return ((va >> 2) ^ (va >> 15) ^ (va >> 23)) & 8191u;
}
void DynamicTargetPublish(uint32_t va, void* code) {
    if (!code || !va) return;
    DynTarget& d = g_dynTarget[DynIndex(va)];
    d.code = (uint64_t)(uintptr_t)code;
    d.tag = va;
    ++g_dynPublishes;
}
uint64_t g_nEmitted = 0, g_nEmitFail = 0, g_emitFailLogs = 0;

void*     g_enterThunk = nullptr;  // int (*)(CpuState*, void* body, int64_t negBudget)
uint32_t* g_epilogue   = nullptr;  // every exit stub branches here with w0 = exit code
using EnterFn = int (*)(CpuState*, void*, int64_t);

inline void ClearCache(void* lo, size_t len) {
    __builtin___clear_cache((char*)lo, (char*)lo + len);
}

#if defined(TJ_SWITCH_TRANSLATED)
inline uint32_t* CodeExecAlias(uint32_t* rw) {
    if (!rw || !g_codeRw || !g_code) return nullptr;
    const uintptr_t off = (uintptr_t)rw - (uintptr_t)g_codeRw;
    if (g_codeCap < 4 || off > g_codeCap - 4 || (off & 3)) return nullptr;
    return (uint32_t*)(g_code + off);
}
inline uint32_t* CodeWriteAlias(uint32_t* rx) {
    if (!rx || !g_codeRw || !g_code) return nullptr;
    const uintptr_t off = (uintptr_t)rx - (uintptr_t)g_code;
    if (g_codeCap < 4 || off > g_codeCap - 4 || (off & 3)) return nullptr;
    return (uint32_t*)(g_codeRw + off);
}
#else
inline uint32_t* CodeExecAlias(uint32_t* p) { return p; }
inline uint32_t* CodeWriteAlias(uint32_t* p) { return p; }
#endif

// On POSIX the upstream emitter used a per-image mprotect window.  On Horizon we
// write through libnx's RW alias and execute through its RX alias.  CodeMemory type
// keeps both aliases mapped simultaneously, so only range cache maintenance is needed;
// the older SetProcessMemoryPermission fallback genuinely transitions the mapping.
bool CodeProtect(void* p, size_t len, int prot) {
#if defined(TJ_SWITCH_TRANSLATED)
    (void)p; (void)len; (void)prot;
    return true;
#else
    uintptr_t a = (uintptr_t)p & ~(uintptr_t)4095;
    uintptr_t e = ((uintptr_t)p + len + 4095) & ~(uintptr_t)4095;
    return mprotect((void*)a, e - a, prot) == 0;
#endif
}
struct CodeWriteWindow {
    void* p; size_t len; bool need;
    CodeWriteWindow(void* p_, size_t len_) : p(p_), len(len_),
#if defined(TJ_SWITCH_TRANSLATED)
        need(false)
#else
        need(!g_codeRwx)
#endif
    {
#if !defined(TJ_SWITCH_TRANSLATED)
        if (need && !CodeProtect(p, len, PROT_READ | PROT_WRITE)) {
            printf("[jit] FATAL: mprotect(RW) on the code cache failed (%d)\n", errno);
            fflush(stdout); _Exit(0xE9);
        }
#endif
    }
    ~CodeWriteWindow() {
#if !defined(TJ_SWITCH_TRANSLATED)
        if (need && !CodeProtect(p, len, PROT_READ | PROT_EXEC)) {
            printf("[jit] FATAL: mprotect(RX) on the code cache failed (%d)\n", errno);
            fflush(stdout); _Exit(0xE9);
        }
        ClearCache(p, len);
#endif
    }
};

bool CodeCacheAlloc() {
#if defined(TJ_SWITCH_TRANSLATED)
    if (g_switchJitCloseFailed) return false;
    if (g_switchJitLive) return true;
    // Direct floating-point islands add code. Retain their warmed translations
    // in a 32 MiB cache rather than forcing the game back through recompilation.
    printf("[jit-boot] -> libnx jitCreate %zu KB\n",g_codeCap >> 10);
    Result rc = jitCreate(&g_switchJit, g_codeCap);
    printf("[jit-boot] libnx jitCreate returned rc=0x%08X\n",(unsigned)rc);
    // v0.90: one v0.81 hardware log shows a refused 32 MiB request (0xD401). A smaller
    // cache only costs occasional full flushes; the M1 fallback costs several times more.
    while (R_FAILED(rc) && g_codeCap > (8u << 20)) {
        g_switchJit = {};
        g_codeCap >>= 1;
        rc = jitCreate(&g_switchJit, g_codeCap);
        printf("[jit-boot] retry libnx jitCreate %zu KB rc=0x%08X\n", g_codeCap >> 10, (unsigned)rc);
    }
    if (R_FAILED(rc)) {
        printf("[jit] M2a REFUSED: jitCreate(%zu KB) rc=0x%08X; M1 fallback remains active\n",
               g_codeCap >> 10, (unsigned)rc);
        g_switchJit = {};
        g_codeRw = g_code = nullptr;
        return false;
    }
    g_codeRw = (uint8_t*)jitGetRwAddr(&g_switchJit);
    g_code   = (uint8_t*)jitGetRxAddr(&g_switchJit);
    if (!g_codeRw || !g_code) {
        printf("[jit] M2a REFUSED: libnx JIT aliases missing (rw=%p rx=%p)\n",
               (void*)g_codeRw, (void*)g_code);
        jitClose(&g_switchJit);
        g_switchJit = {};
        g_codeRw = g_code = nullptr;
        return false;
    }
    g_switchJitLive = true;
    g_codeUsed = 0;
    printf("[jit] M2a libnx code cache %zu KB rw=%p rx=%p type=%u\n",
           g_codeCap >> 10, (void*)g_codeRw, (void*)g_code, (unsigned)g_switchJit.type);
    return true;
#else
    if (g_code) return true;
    void* p = mmap(nullptr, g_codeCap, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p != MAP_FAILED) {
        g_codeRwx = true;
    } else {
        int e1 = errno;
        p = mmap(nullptr, g_codeCap, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) {
            printf("[jit] REFUSED: no code cache (RWX errno=%d, RW errno=%d) — staying "
                   "on the M1 threaded tier\n", e1, errno);
            return false;
        }
        g_codeRwx = false;
        printf("[jit] W^X: RWX refused (errno=%d) — RW-emit + mprotect(RX) per write\n", e1);
        if (mprotect(p, g_codeCap, PROT_READ | PROT_EXEC) != 0) {
            printf("[jit] REFUSED: mprotect(RX) unavailable (%d) — staying on M1\n", errno);
            munmap(p, g_codeCap);
            return false;
        }
    }
    if ((uintptr_t)p < 0x100000000ull) {
        printf("[jit] FATAL: code cache landed BELOW 4 GB at %p — that is guest address "
               "space (JIT_PLAN risk #4)\n", p);
        fflush(stdout); _Exit(0xEA);
    }
    g_code = (uint8_t*)p;
    g_codeUsed = 0;
    printf("[jit] code cache %zu KB at %p (%s)\n", g_codeCap >> 10, p,
           g_codeRwx ? "RWX" : "RW+mprotect");
    return true;
#endif
}

// Reserve and copy one finished image.  Horizon returns the RW alias here so the caller
// can finish self-relative literals/branches before CodeCommit publishes the RX alias.
uint32_t* CodePlace(const uint32_t* words, uint32_t n) {
    size_t need = (size_t)n * 4;
    size_t off = (g_codeUsed + 15) & ~(size_t)15;
    if (off + need > g_codeCap) return nullptr;
#if defined(TJ_SWITCH_TRANSLATED)
    if (!g_switchJitLive) return nullptr;
    if (g_switchJit.type == JitType_SetProcessMemoryPermission && g_switchJit.is_executable) {
        Result rc = jitTransitionToWritable(&g_switchJit);
        if (R_FAILED(rc)) {
            printf("[jit] M2a: transition RW failed rc=0x%08X\n", (unsigned)rc);
            return nullptr;
        }
    }
    uint32_t* dst = (uint32_t*)(g_codeRw + off);
    memcpy(dst, words, need);
#else
    uint32_t* dst = (uint32_t*)(g_code + off);
    { CodeWriteWindow ww(dst, need); memcpy(dst, words, need); }
#endif
    g_codeUsed = off + need;
    g_codeBytes += need;
    return dst;
}

bool CodeCommit(uint32_t* rw, size_t len) {
#if defined(TJ_SWITCH_TRANSLATED)
    uint32_t* rx = CodeExecAlias(rw);
    if (!rx) return false;
    if (len > g_codeCap - ((uintptr_t)rw - (uintptr_t)g_codeRw)) return false;
    // CodeMemory has permanent RW/RX aliases; maintain only the touched range instead
    // of asking libnx to flush the entire 16 MiB buffer after every tiny block.
    armDCacheFlush(rw, len);
    if (g_switchJit.type == JitType_SetProcessMemoryPermission) {
        Result rc = jitTransitionToExecutable(&g_switchJit);
        if (R_FAILED(rc)) {
            printf("[jit] M2a: transition RX failed rc=0x%08X\n", (unsigned)rc);
            return false;
        }
    }
    armICacheInvalidate(rx, len);
    return true;
#else
    (void)rw; (void)len;
    return true;
#endif
}

// v0.90 link registry: per guest code page, the direct-link sites that currently
// branch into a block reading that page. A generation bump unpatches exactly those
// sites (back to their request stubs) and clears the dynamic target cache, so a
// patched link or cached target always names a block whose pages are unchanged
// since it was validated. The code cache flush clears everything at once.
struct LinkRec { uint32_t* site; uint32_t next; };
static LinkRec* g_linkRecs = nullptr;
static uint32_t g_linkRecCap = 0, g_linkRecUsed = 1;   // index 0 = list end
static uint32_t g_linkHead[65536];
uint64_t g_codeInvalidations = 0, g_linksUnpatched = 0, g_linkRegistryFull = 0;
static void LinkRegistryReset() {
    g_linkRecUsed = 1;
    memset(g_linkHead, 0, sizeof(g_linkHead));
}
static bool LinkRegistryAdd(uint32_t page, uint32_t* site) {
    if (page >= 65536) return false;
    if (g_linkRecUsed >= g_linkRecCap) {
        const uint32_t cap = g_linkRecCap ? g_linkRecCap * 2 : 16384;
        if (cap > (1u << 22)) { ++g_linkRegistryFull; return false; }
        LinkRec* n = (LinkRec*)realloc(g_linkRecs, (size_t)cap * sizeof(LinkRec));
        if (!n) { ++g_linkRegistryFull; return false; }
        g_linkRecs = n; g_linkRecCap = cap;
    }
    g_linkRecs[g_linkRecUsed] = { site, g_linkHead[page] };
    g_linkHead[page] = g_linkRecUsed++;
    return true;
}
bool CodePatchWord(uint32_t* siteRx, uint32_t insn) {
#if defined(TJ_SWITCH_TRANSLATED)
    uint32_t* siteRw = CodeWriteAlias(siteRx);
    if (!siteRw) return false;
    if (g_switchJit.type == JitType_SetProcessMemoryPermission && g_switchJit.is_executable)
        if (R_FAILED(jitTransitionToWritable(&g_switchJit))) return false;
    *siteRw = insn;
    return CodeCommit(siteRw, 4);
#else
    CodeWriteWindow ww(siteRx, 4);
    *siteRx = insn;
    return true;
#endif
}
// ---- v0.90 call kernels -------------------------------------------------------------
struct KernelRec { uint32_t va; KernelFn fn; const char* name; };
KernelRec g_kernels[8]; unsigned g_kernelCount = 0; bool g_kernelsOn = true;
uint64_t g_kernelSites = 0;
KernelFn KernelFor(uint32_t va) {
    if (!g_kernelsOn) return nullptr;
    for (unsigned i = 0; i < g_kernelCount; ++i) if (g_kernels[i].va == va) return g_kernels[i].fn;
    return nullptr;
}
void JitPageInvalidatedImpl(uint32_t page) {
    ++g_codeInvalidations;
    if (page < 65536) {
        for (uint32_t r = g_linkHead[page]; r; r = g_linkRecs[r].next) {
            uint32_t* site = g_linkRecs[r].site;
            if (*site != B(1)) { CodePatchWord(site, B(1)); ++g_linksUnpatched; }
        }
        g_linkHead[page] = 0;
    }
    memset(g_dynTarget, 0, sizeof(g_dynTarget));
}

void CodeCacheReset() {
#if defined(TJ_HARNESS)
    if (g_code && g_codeUsed > 65536) harness_jit_dump_code(g_code, g_codeUsed);
    harness_jit_note(0, 0, nullptr, 0);
#endif
    g_codeUsed = 0;
    g_jitLinkReq.site = nullptr;
    g_jitLinkReq.target = 0;
    g_jitLinkReq.sourceGen = nullptr;
    memset(g_dynTarget, 0, sizeof(g_dynTarget));
    LinkRegistryReset();
    g_enterThunk = nullptr;
    g_epilogue = nullptr;
    ++g_codeFlushes;
}
bool CodeCacheRelease() {
    // NRO return can leave the process alive in hbloader. The CodeMemory handle
    // and both aliases must be released before that loader reuses our heap.
#if defined(TJ_SWITCH_TRANSLATED)
    if(g_switchJitCloseFailed)return false;
    if(g_switchJitLive){
        const Result rc=jitClose(&g_switchJit);
        printf("[jit-lifecycle] close rc=%08X bytes=%zu\n",(unsigned)rc,g_codeCap);
        g_switchJitLive=false;
        if(R_FAILED(rc)){g_switchJitCloseFailed=true;g_code=g_codeRw=nullptr;return false;}
    }
    g_switchJit={};g_codeRw=nullptr;
#else
    if(g_code&&munmap(g_code,g_codeCap)!=0)return false;
#endif
    g_code=nullptr;g_codeUsed=0;return true;
}

// Bind to the checked successor prologue, or body with a complete carried proof.
bool PatchLink(uint32_t* site, void* target) {
    if (!site || !target || (((uintptr_t)site | (uintptr_t)target) & 3)) return false;
    const intptr_t bytes = (intptr_t)target - (intptr_t)site;
    if (bytes < -(1ll << 27) || bytes >= (1ll << 27)) return false;
#if defined(TJ_SWITCH_TRANSLATED)
    if (!CodeWriteAlias((uint32_t*)target)) return false;
#endif
    if (!CodePatchWord(site, B((int32_t)(bytes / 4)))) return false;
    ++g_linksMade;
    return true;
}

// ------------------------------------------------------------------ helpers called from
// emitted code. Besides X87Exec these are the ONLY C entry points a block body reaches,
// and each exists to keep a semantic in exactly one place.

// The store slow path (§1.3.2 + §2.4). The guard said this address might matter, so do
// the store through the SHARED helper (Audit + SmcBar on both ends + the store itself),
// then answer the question only this block can answer: did it dirty one of MY OWN code
// pages? `gen` is {nPages, page0, gen0, ...} baked into the block's own image, so an
// evicted-but-still-linked block still answers correctly.
int JitStoreSlow(uint32_t ea, uint32_t val, uint32_t size, const uint32_t* gen) {
    if (size == 4)      st32(ea, val);
    else if (size == 2) st16(ea, (uint16_t)val);
    else                st8 (ea, (uint8_t)val);
#if defined(TJ_SWITCH_TRANSLATED)
    // A translated-memory fault must return control to Run before another guest block.
    if (GuestMemoryFaultPending()) { ++g_nSideExits; return 1; }
#endif
    if (g_stress) { ++g_nSideExits; return 1; }
    const uint32_t n = gen[0];
    for (uint32_t i = 0; i < n; ++i)
        if (g_pageGen[gen[1 + i * 2]] != gen[2 + i * 2]) { ++g_nSideExits; return 1; }
    return 0;
}

uint32_t JitImul32(CpuState* s, uint32_t a, uint32_t b) { return Imul32Op(*s, a, b); }
uint32_t JitCond(CpuState* s, uint32_t c) { return Cond(*s, (int)c) ? 1u : 0u; }
uint32_t JitIncDec32(CpuState* s, uint32_t v, uint32_t dec) {
    const uint32_t cf = s->eflags & F_CF;
    uint32_t r = dec ? FlagsSub(*s, v, 1, 0, 32) : FlagsAdd(*s, v, 1, 0, 32);
    s->eflags = (s->eflags & ~F_CF) | cf;
    return r;
}
uint32_t JitGrp3Fast32(CpuState* s,uint32_t sub,uint32_t v){return Grp3Fast32(*s,sub,v);}
uint32_t JitGrp3Fast8(CpuState* s,uint32_t sub,uint32_t v){return Grp3Fast8(*s,sub,v);}
uint32_t JitGrp3Div32(CpuState* s,uint32_t sub,uint32_t v){return Grp3Div32(*s,sub,v)?1u:0u;}
uint32_t JitGrp3Div8(CpuState* s,uint32_t sub,uint32_t v){return Grp3Div8(*s,sub,v)?1u:0u;}
uint32_t JitMovsOnce(CpuState* s,uint32_t op,uint32_t op16){return MovsOnceFast(*s,(uint8_t)op,op16!=0)?1u:0u;}
uint32_t JitCdq(uint32_t eax,uint32_t edx,uint32_t op16){return CdqFast(eax,edx,op16!=0);}
uint32_t JitShrd32(CpuState* s,uint32_t dst,uint32_t src,uint32_t count,bool* wrote){return Shrd32Fast(*s,dst,src,count,wrote);}
void JitBt32(CpuState* s,uint32_t baseOrValue,uint32_t idx,uint32_t mem){Bt32Fast(*s,baseOrValue,idx,mem!=0);}
uint32_t JitIncDec8(CpuState* s, uint32_t v, uint32_t dec) {
    return IncDec8Fast(*s, v, dec != 0);
}
uint32_t JitRepString(CpuState* s, uint32_t op, uint32_t op16) {
    return RepStringFast(*s, (uint8_t)op, op16 != 0) ? 1u : 0u;
}
void JitRdtsc(CpuState* s) { RdtscFast(*s); }

// r5: keep platform hooks inside the native chain. The generated code spills the
// pinned guest GPRs to CpuState before calling this callback, so the existing host
// bridge sees exactly the same state it would see after a dispatcher exit. The
// callback performs the normal stdcall/cdecl return and writes the successor EIP;
// generated code then reloads the guest GPRs and resumes through the dynamic target
// cache instead of paying a Run() loop + enter-thunk round trip for every D3D/audio
// hook. A false result falls back to the original dispatcher path.
// Full CpuState bridge for native game regions. Unlike platform hooks, game code
// may write all volatile GPRs, flags and x87 state. Budget is the chain's negative
// remaining counter. Bit 31 requests a dispatcher exit after a fault/SMC write.
uint32_t JitNativeRegion(CpuState* s, int64_t negativeLeft) {
    const uint64_t left=negativeLeft<0?(uint64_t)(-(negativeLeft+1))+1u:0;
    const uint32_t n=EngineNativeRun(*s,(uint32_t)(left<4096?left:4096));
    return (n+1u) | ((g_nativeDirty || GuestMemoryFaultPending() || !n)?0x80000000u:0u);
}

uint64_t g_fastHostEscapeCalls = 0, g_fastHostEscapeContinues = 0;
uint64_t g_inlineRepSites = 0, g_pushRunOps = 0;
uint64_t g_inlineX87Compiled=0,g_inlineX87Calls=0,g_inlineX87Insns=0,g_inlineX87Bridges=0;
// v0.90 x87 regions: compile-time counts, plus runtime cold-path counters.
bool g_x87Regions=true;
bool g_x87Resident=true;   // v0.90 cross-block x87 register residency (TJ_ENG_X87RESIDENT=0 disables)
uint64_t g_regionCompiled=0,g_regionOps=0,g_regionX87=0,g_regionRetries=0,g_regionStoreTails=0;
uint64_t g_regionExitsRun=0,g_regionAltsRun=0;
void JitX87InlineCommit(CpuState* s,const double* values,uint32_t dirty,uint32_t status){
    X87FastInlineCommitState(*s,values,dirty,(uint16_t)status);
    if(tj::timing::mathCounters){++g_inlineX87Calls;g_inlineX87Insns+=status>>16;}
}
uint64_t g_x87FallbackCalls=0,g_x87FallbackInsns=0;
int JitX87FallbackRunN(CpuState& s,const X87Desc* d,int count,const uint32_t* ea,uint32_t* faultEip){
    tj::timing::SampleScope sample(tj::timing::x87Fallback);
    if(tj::timing::mathCounters)++g_x87FallbackCalls;
    const int n=X87RunN(s,d,count,ea,faultEip);
    if(tj::timing::mathCounters&&n>0)g_x87FallbackInsns+=(uint32_t)n;
    return n;
}
// v0.90 validation aid (TJ_ENG_INVAL_STRESS=N): every Nth dispatcher entry and
// in-chain host hook bumps the code generation of a recently executed page, which
// must unpatch its incoming links and clear the dynamic target cache. Results must
// be bit-identical to a normal run; only speed changes.
uint32_t g_invalStress = 0, g_invalStressCount = 0;
uint64_t g_invalStressDone = 0;
void JitPageInvalidatedImpl(uint32_t page);
void StressInvalidate(uint32_t eip) {
    if (!g_invalStress || ++g_invalStressCount < g_invalStress) return;
    g_invalStressCount = 0;
    const uint32_t off = GuestCanonicalAddress(eip) - g_smcLo;
    if (off >= g_smcSpan) return;
    const uint32_t pg = off >> 12;
    ++g_pageGen[pg];
    JitPageInvalidatedImpl(pg);
    ++g_invalStressDone;
}
uint32_t JitHostEscape(CpuState* s) {
    ++g_fastHostEscapeCalls;
    if (!g_hostEscape || !g_hostEscape(*s)) return 0;
    ++g_fastHostEscapeContinues;
    if (__builtin_expect(g_invalStress != 0, 0)) StressInvalidate(s->eip);
    return 1;
}

#if defined(TJ_SWITCH_TRANSLATED)
// First native Switch milestone: generated arithmetic/control flow is real ARM64, while
// guest memory accesses call the already-proven translated-memory helpers.  This is
// deliberately less clever than baking a second address translator into machine code,
// and therefore much easier to compare against M1.  A later M2c can inline the fast
// guestBase/hostBase arithmetic once M2a is stable.
uint32_t JitLoad8T (uint32_t ea) { return ld8(ea); }
uint32_t JitLoad16T(uint32_t ea) { return ld16(ea); }
uint32_t JitLoad32T(uint32_t ea) { return ld32(ea); }
uint32_t JitLoadS8T(uint32_t ea) { return (uint32_t)(int32_t)(int8_t)ld8(ea); }
uint32_t JitLoadS16T(uint32_t ea){ return (uint32_t)(int32_t)(int16_t)ld16(ea); }
#endif

void RebuildGuard();

// TryCacheSite just marked a page as holding cached code — mirror it into the guard.
// ⚠ Called from x86_interp.cpp on the line after the g_smcBits update. See g_jitGuard.
void JitNoteCodePageImpl(uint32_t relPage) {
    MaskedNoteCode(g_smcLo + (relPage << 12), g_smcLo + (relPage << 12) + 4096);
    if (!g_jitGuard) return;
#if defined(TJ_SWITCH_TRANSLATED)
    uint64_t lines=g_smcLines[relPage];
    while(lines) {
        const uint32_t line=(uint32_t)__builtin_ctzll(lines);
        const uint64_t va=(uint64_t)g_smcLo+((uint64_t)relPage<<12)+(line<<6);
        // Mark both ends, retaining a superset even for an unaligned window.
        const uint64_t first=va>>kGuardShift,last=(va+63)>>kGuardShift;
        if(first<kGuardPages) g_jitGuard[first]=1;
        if(last<kGuardPages) g_jitGuard[last]=1;
        lines&=lines-1;
    }
#else
    uint32_t abs = (g_smcLo >> 12) + relPage;
    if (abs < kGuardPages) g_jitGuard[abs] = 1;
#endif
}
void RebuildGuard() {
    if (!g_jitGuard) return;
    memset(g_jitGuard, g_stress ? 1 : 0, kGuardPages);
    if (g_stress) return;                       // stress: EVERY store takes the slow path
    const uint32_t pages = (g_smcSpan+4095) >> 12;
    for (uint32_t pg = 0; pg < pages; ++pg)
        if (g_smcBits[pg >> 3] & (1u << (pg & 7))) JitNoteCodePageImpl(pg);
}
// TJ_ENG_JIT_GUARDCHK=1 — prove the superset property rather than assert it.
void GuardVerify() {
    const uint32_t pages = (g_smcSpan+4095) >> 12;
    for (uint32_t pg = 0; pg < pages; ++pg) {
        if (!(g_smcBits[pg >> 3] & (1u << (pg & 7)))) continue;
#if defined(TJ_SWITCH_TRANSLATED)
        uint64_t lines=g_smcLines[pg];
        while(lines) {
            const uint32_t line=(uint32_t)__builtin_ctzll(lines);
            const uint64_t va=(uint64_t)g_smcLo+((uint64_t)pg<<12)+(line<<6);
            const uint64_t first=va>>kGuardShift,last=(va+63)>>kGuardShift;
            if((first<kGuardPages && !g_jitGuard[first]) ||
               (last<kGuardPages && !g_jitGuard[last])) {
                printf("[jit] FATAL: store guard missed code line at %08X\n",(uint32_t)va);
                fflush(stdout); _Exit(0xEB);
            }
            lines&=lines-1;
        }
#else
        uint32_t abs = (g_smcLo >> 12) + pg;
        if (abs < kGuardPages && !g_jitGuard[abs]) {
            printf("[jit] FATAL: store guard MISSED code page %u (va %08X) — the "
                   "TryCacheSite mirror is broken\n", pg, g_smcLo + pg * 4096);
            fflush(stdout); _Exit(0xEB);
        }
#endif
    }
}

// ------------------------------------------------------------------ the enter thunk
// One prologue per DISPATCHER entry: save the callee-saved set, load the guest register
// file into the pinned registers, jump to the block BODY (the dispatcher has already
// revalidated the generation list, so it skips the prologue's re-check), and provide the
// shared epilogue every exit stub in the cache branches to. A chain runs entirely
// between these two halves — that is M2b's whole win.
bool EnsureThunk() {
    if (g_enterThunk) return true;
    static Asm A;
    A.Reset();
    const uint32_t lEpi = A.NewLabel();
    A.Put(STPxPre(29, 30, SP_REG, -112));
    A.Put(MOVZ(29,0)); // r13: callee-saved FP-context validity; restored on exit.
    A.Put(STPx(19, 20, SP_REG, 16));
    A.Put(STPx(21, 22, SP_REG, 32));
    A.Put(STPx(23, 24, SP_REG, 48));
    A.Put(STPx(25, 26, SP_REG, 64));
    A.Put(STPx(27, 28, SP_REG, 80));
    A.Put(STRd(8,SP_REG,96));
#if defined(TJ_SWITCH_TRANSLATED)
    // d8's lower 64 bits are callee-saved by AAPCS64. A raw integer move pins
    // the RAM bias without consuming another GPR or replacing the frame pointer.
    A.LdLitX(X_P0,(uint64_t)(uintptr_t)GuestHostBase()-GuestBase());
    A.Put(FMOVdx(8,X_P0));
    A.LdLitX(X_MEM,(uint64_t)(uintptr_t)GuestHostBase()-GuestBase());
#endif
    A.Put(MOVX(X_CPU, 0));                     // x0 = CpuState*
    A.Put(MOVX(X_ACC, 2));                     // x2 = -budget
    A.Put(LDPw(19, 20, X_CPU, 0));
    A.Put(LDPw(21, 22, X_CPU, 8));
    A.Put(LDPw(23, 24, X_CPU, 16));
    A.Put(LDPw(25, 26, X_CPU, 24));
    A.Put(LDRw(W_FLAGS,X_CPU,OFF_EFL));
    A.Put(BR(1));                              // x1 = block body; exits branch to lEpi
    A.Bind(lEpi);
    A.Put(STPw(19, 20, X_CPU, 0));             // the guest file is written back HERE,
    A.Put(STPw(21, 22, X_CPU, 8));             // once, for every exit stub in the cache
    A.Put(STPw(23, 24, X_CPU, 16));
    A.Put(STPw(25, 26, X_CPU, 24));
    A.Put(STRw(W_FLAGS,X_CPU,OFF_EFL));
    A.LdLitX(X_P0, (uint64_t)(uintptr_t)&g_jitRetOut);
    A.Put(STRx(X_ACC, X_P0, 0));
    if(g_blockSamples.enabled){
        // Compile this only for the optional diagnostic. Cancel before unrelated
        // dispatcher/compiler work, preserving the native exception exit code.
        A.Put(STPxPre(0,30,SP_REG,-16));
        A.LdLitX(X_P1,(uint64_t)(uintptr_t)(void*)&JitProfileCancelChain);
        A.Put(BLR(X_P1));A.Put(LDPxPost(0,30,SP_REG,16));
    }
    A.Put(LDPx(27, 28, SP_REG, 80));
    A.Put(LDPx(25, 26, SP_REG, 64));
    A.Put(LDPx(23, 24, SP_REG, 48));
    A.Put(LDPx(21, 22, SP_REG, 32));
    A.Put(LDPx(19, 20, SP_REG, 16));
    A.Put(LDRd(8,SP_REG,96));
    A.Put(LDPxPost(29, 30, SP_REG, 112));
    A.Put(RET());
    if (!A.Finish()) {
        printf("[jit] FATAL: the enter thunk failed to assemble\n"); fflush(stdout); _Exit(0xEC);
    }
    uint32_t* imgRw = CodePlace(A.w, A.n);
    if (!imgRw) return false;
    uint32_t* img = CodeExecAlias(imgRw);
    A.PatchSelf(imgRw, img);
    if (!CodeCommit(imgRw, (size_t)A.n * 4)) return false;
    g_enterThunk = img;
    g_epilogue = img + A.lblPos[lEpi];
    return true;
}

// ------------------------------------------------------------------ the block emitter
// WHERE THE EMITTED WORDS ACTUALLY GO. The emitter's own comment says the EFLAGS-in-memory
// choice should be revisited "with a measurement, not with a preference", and every estimate
// of the emitted-code split so far has been a static derivation. These counters are the
// measurement: compile-time only (no runtime cost whatsoever), attributing every word Put()
// into the block image to the thing that asked for it. Printed by TJ_ENG_JIT_STATS.
enum EmitCat { EC_FLAGS = 0, EC_EA, EC_MEM, EC_WORK, EC_FRAME, EC_X87, EC_OTHER,
               EC_PROLOG, EC_TAIL, EC_X87IN, EC_X87OUT, EC_N };
static const char* const kEmitCatName[EC_N] = { "flags", "ea", "mem", "work", "frame",
                                                "x87", "other", "prolog", "tail", "x87in", "x87out" };
uint64_t g_emitWords[EC_N] = { 0 };

struct BlockEmit {
    void ReloadMemBase(){
#if defined(TJ_SWITCH_TRANSLATED)
        A.LdLitX(X_MEM,(uint64_t)(uintptr_t)GuestHostBase()-GuestBase()); // x18 is caller-saved
#endif
    }
    void Call(uint32_t reg){
        if(regionNoCall){ A.Fail(Asm::BAD_TAILS); regionFailed=true; } // v0.90: never inside an x87 region
        shareGenerationSafe=false; // no helper may intervene in a carried proof
        // BLR consumes x30. Publish before every helper (including cold faults),
        // then reload any helper-produced guest flags. x0/results/NZCV survive.
        A.Put(STRw(W_FLAGS,X_CPU,OFF_EFL));
        A.Put(MOVZ(29,0));A.Put(BLR(reg));
        A.Put(LDRw(W_FLAGS,X_CPU,OFF_EFL));
        if(g_maskedMem) ReloadMemBase();
        if(checkedRange) A.Put(MOVZ(7,0)); // helper may clobber the volatile proof
        guardLive=false;
#if defined(TJ_SWITCH_TRANSLATED)
        // v0.90: a helper is the only code that can latch a translated-memory
        // fault. Leave the chain now (Run reports the latched fault before any
        // further guest instruction). x0 and NZCV are preserved.
        if(!hostSpill && lFaultExit!=~0u){
            A.LdLitX(X_P0,(uint64_t)(uintptr_t)GuestMemoryFaultFlag());
            A.Put(LDRB(X_P0,X_P0,0));A.Cbnz(X_P0,lFaultExit);
        }
#endif
    }
    uint32_t lFaultExit = ~0u;   // per block: eip = block entry, nothing retired

    Asm A;
    // Current attribution bucket; Cat scopes it and bills the words emitted while it is set.
    int cat = EC_OTHER;
    // Watermark billing: the flag helpers call each other, so a naive "words since entry"
    // would charge the inner words twice. Every word is billed exactly once, to the
    // innermost scope that was open when it was emitted.
    uint32_t billed = 0;
    struct Cat {
        BlockEmit& e; int prev; 
        Cat(BlockEmit& b, int c) : e(b), prev(b.cat) { b.Bill(); b.cat = c; }
        ~Cat() { e.Bill(); e.cat = prev; }
    };
    void Bill() {
        if (A.n > billed) {
            g_emitWords[cat] += A.n - billed;
#if defined(TJ_HARNESS)
            for (uint32_t w = billed; w < A.n && w < Asm::kMaxWords; ++w) { wordCat[w] = (uint8_t)cat; wordOp[w] = curOp; }
#endif
            billed = A.n;
        }
    }
#if defined(TJ_HARNESS)
    uint8_t wordCat[Asm::kMaxWords], wordOp[Asm::kMaxWords];
#endif
    uint8_t curOp = 255;
    const JitOp* ops = nullptr;
    uint32_t nOps = 0, entry = 0, currentInsn = 0;
    uint32_t lExit = 0;              // the single `b <epilogue>`, patched after placement
    uint32_t exitWord = 0;           // its word index in the image
    uint32_t genDataOff = 0;         // byte offset of the gen list inside the DATA area
    uint32_t sourceProofOff = ~0u;  // separate immutable record; zero count disables
    bool shareGenerationSafe=false;
    uint32_t hostSpill = 0;
    bool guardLive = false;          // x14 currently holds &g_jitGuard
    bool omitFlags = false;
    uint32_t needFlags = 0x8D5u;           // v0.90: flags the current op must materialize
    const uint32_t* needArr = nullptr;     // per-op liveness result for this block
    const bool* fuseArr = nullptr;         // v0.90: flag producer / JCC pairs that branch natively
    bool fuseNZ = false;                   // the op being emitted feeds a fused JCC
    bool constantEA = false;
    uint32_t constantVA = 0;
    bool checkedRange = false;       // w7: common complete canonical range proof
    bool carryOnlyFlags = false;     // adjacent nonfaulting INC/DEC overwrites the other five flags

    // Deferred out-of-line tails (store slow paths, x87 refusals) keep the hot path
    // contiguous. A tail is reached by exactly one branch, so the registers it reads are
    // live by construction at that point.
    // v0.90: `region` >= 0 marks a tail created by an integer op inside an x87
    // region; it publishes regionSnaps[region] (entry-empty set regionEmpty)
    // before its helper and then leaves the block at the next op.
    struct Tail { uint8_t kind; bool sideExit, rangeProof; uint32_t lIn, lBack, a, b, c, d, spill, preserve; int32_t region; uint32_t regionEmpty; };
    enum { TK_STORE = 0, TK_X87 = 1, TK_SSE = 2, TK_LOAD = 3, TK_LOAD_RUN = 4, TK_X87_BATCH = 5, TK_MSTORE = 6,
           TK_REGION_EXIT = 7, TK_REGION_ALT = 8 };
    static constexpr uint32_t kMaxTails = 384;
    Tail tail[kMaxTails];
    uint32_t nTail = 0;
    uint32_t regionEntryEmpty = 0;

    void AddTail(uint8_t k, bool sx, uint32_t lIn, uint32_t lBack,
                 uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t preserve=WZR) {
        if (nTail >= kMaxTails) { A.Fail(Asm::BAD_TAILS); return; }
        if (regionCtx >= 0) {
            // Region publication uses w2..w6/w15..w17; the store operands must survive it.
            auto clash=[](uint32_t r){return r<=8 || (r>=13 && r<=17);};
            if ((k != TK_STORE && k != TK_MSTORE) || clash(a) || clash(b) || (preserve!=WZR && clash(preserve))) {
                A.Fail(Asm::BAD_TAILS); regionFailed = true;
            }
        }
        tail[nTail++] = { k, sx, checkedRange, lIn, lBack, a, b, c, d, hostSpill, preserve, regionCtx, regionEntryEmpty };
    }
    void AddRegionTail(uint8_t k, uint32_t lIn, uint32_t lBack, uint32_t a, uint32_t b, uint32_t c) {
        if (nTail >= kMaxTails) { A.Fail(Asm::BAD_TAILS); regionFailed = true; return; }
        tail[nTail++] = { k, false, false, lIn, lBack, a, b, c, 0, hostSpill, WZR, -1, c };
    }
    void EnsureGuard() {
        if (guardLive) return;
        A.LdLitX(X_GUARD, (uint64_t)(uintptr_t)g_jitGuard);
        guardLive = true;
    }

    // Share a non-faulting range predicate across interleaved integer work.
    // A false predicate retains EVERY original per-access check and cold tail.
    // No arithmetic/store is duplicated or moved ahead of another guest op.
    uint32_t EmitIntegerRangeRun(uint32_t first,const bool* deadFlags) {
#if defined(TJ_SWITCH_TRANSLATED)
        if(!g_fastMemOn || !g_r10Optimize || g_maskedMem) return 0;
        auto shape=[](const JitOp& o,bool& memory,int& dest)->bool {
            if(o.flags&(HF_OP16|HF_BYTE|HF_SEGFS)) return false;
            const bool reg=(o.flags&HF_ISREG)!=0;
            memory=false;dest=-1;
            switch(o.form){
            case F_MOV_R_IMM32:case F_LEA:dest=o.a;break;
            case F_MOV_R_RM32:dest=o.a;memory=!reg;break;
            case F_MOV_RM32_R:case F_MOV_RM32_IMM:dest=reg?o.rm:-1;memory=!reg;break;
            case F_ALU_R_RM32:dest=o.b==7?-1:o.a;memory=!reg;break;
            case F_ALU_RM32_R:case F_ALU_RM32_IMM:dest=o.b==7||!reg?-1:o.rm;memory=!reg;break;
            case F_ALU_EAX_IMM:dest=o.b==7?-1:EAX;break;
            case F_INC_R:case F_DEC_R:dest=o.a;break;
            case F_TEST_RM32_R:case F_TEST_RM32_IMM:memory=!reg;break;
            default:return false;
            }
            return true;
        };
        const auto& start=ops[first];bool memory=false;int dest=-1;
        if(!shape(start,memory,dest)||!memory||(start.base<0&&start.idx<0))return 0;
        int32_t low=start.disp,high=low;uint32_t n=0,accesses=0;bool mixed=false;
        while(first+n<nOps && n<32){
            const auto&o=ops[first+n];
            if(!shape(o,memory,dest) || (dest>=0 && (dest==start.base || dest==start.idx)))break;
            if(memory){
                if(o.base!=start.base||o.idx!=start.idx||o.scale!=start.scale)break;
                const int32_t lo=o.disp<low?o.disp:low,hi=o.disp>high?o.disp:high;
                if((int64_t)hi-lo>4092)break;
                low=lo;high=hi;++accesses;
            }
            mixed|=o.form!=F_MOV_R_RM32;++n;
        }
        if(accesses<3 || !mixed)return 0; // pure MOV runs have a tighter stencil
        const uint32_t bytes=(uint32_t)((int64_t)high-low)+4;
        if(bytes>GuestSize())return 0;
        JitOp address=start;address.disp=low;
        const uint32_t ea=EmitEA(address);
        A.AddImm32(X_P0,ea,-(int32_t)GuestBase(),X_P1);
        A.MovImm32(X_P1,GuestSize()-bytes);A.Put(CMPr(X_P0,X_P1));A.Put(CSET(7,C_LS));
        checkedRange=true;
        for(uint32_t k=0;k<n;++k)if(!EmitOp(first+k,deadFlags[first+k])){checkedRange=false;A.Fail(Asm::BAD_TAILS);return 0;}
        checkedRange=false;return n;
#else
        return 0;
#endif
    }

    // A sequence of ordinary MOV loads can share one range proof when every
    // address uses the same unchanged guest base/index. No memory/FP/flag write
    // or observer intervenes. Only the proven canonical path is combined; the
    // out-of-line path emits each original load in order, retaining partial
    // register updates, alias translation, exact fault EIP and retirement.
    uint32_t EmitCheckedLoadRun(uint32_t first) {
#if defined(TJ_SWITCH_TRANSLATED)
        if(!g_fastMemOn || !g_r10Optimize) return 0;
        const JitOp& start=ops[first];
        if(start.form!=F_MOV_R_RM32 || (start.flags&(HF_ISREG|HF_OP16|HF_SEGFS)) ||
           (start.base<0 && start.idx<0)) return 0;
        int32_t low=start.disp,high=start.disp;
        uint32_t n=0;
        while(first+n<nOps && n<8) {
            const JitOp& o=ops[first+n];
            if(o.form!=F_MOV_R_RM32 || (o.flags&(HF_ISREG|HF_OP16|HF_SEGFS)) ||
               o.base!=start.base || o.idx!=start.idx || o.scale!=start.scale ||
               (int)o.a==o.base || (int)o.a==o.idx ||
               ((uint32_t)o.disp-(uint32_t)start.disp)%4) break;
            const int32_t nextLow=o.disp<low?o.disp:low;
            const int32_t nextHigh=o.disp>high?o.disp:high;
            if((int64_t)nextHigh-nextLow>4092) break;
            low=nextLow;high=nextHigh;++n;
        }
        if(n<2) return 0;
        const uint32_t bytes=(uint32_t)((int64_t)high-low)+4;
        if(bytes>GuestSize()) return 0;
        if(g_maskedMem){
            JitOp address=start;address.disp=low;
            const uint32_t ea=EmitEA(address);
            A.Put(ANDmask28(X_P0,ea));A.Put(ADDXr(X_P1,X_MEM,X_P0));
            for(uint32_t k=0;k<n;++k)
                A.Put(LDRw(GReg(ops[first+k].a),X_P1,(uint32_t)((int64_t)ops[first+k].disp-low)));
            return n;
        }
        const uint32_t slow=A.NewLabel(),back=A.NewLabel();
        JitOp address=start;address.disp=low;
        const uint32_t ea=EmitEA(address);
        A.AddImm32(X_P0,ea,-(int32_t)GuestBase(),X_P1);
        A.MovImm32(X_P1,GuestSize()-bytes);A.Put(CMPr(X_P0,X_P1));A.Bc(C_HI,slow);
        A.Put(FMOVxd(X_P1,8));A.Put(ADDXr(X_P1,X_P1,ea));
        for(uint32_t k=0;k<n;++k)
            A.Put(LDRw(GReg(ops[first+k].a),X_P1,(uint32_t)((int64_t)ops[first+k].disp-low)));
        A.Bind(back);
        AddTail(TK_LOAD_RUN,false,slow,back,first,n,0,0);
        return n;
#else
        return 0;
#endif
    }

    // v0.90 (masked fast memory): a run of PUSH reg/imm adjusts ESP once, proves the
    // whole destination interval outside the translated-code range (and below the
    // 256 MiB window top) once, and stores with STP pairs. A refused proof restores
    // ESP and runs an out-of-line copy of the original per-push stores.
    uint32_t EmitPushRun(uint32_t first) {
#if defined(TJ_SWITCH_TRANSLATED)
        if(!g_maskedMem || !g_r10Optimize) return 0;
        static const uint32_t kTemps[]={10,11,12,13,15,8,2,3,0,1,4,5};
        uint32_t n=0,imms=0;
        while(first+n<nOps && n<12){
            const auto& o=ops[first+n];
            if(o.flags&HF_OP16)break;
            if(o.form==F_PUSH_R){ if(o.a==ESP)break; }
            else if(o.form==F_PUSH_IMM){ if(imms>=sizeof(kTemps)/4)break; ++imms; }
            else break;
            ++n;
        }
        if(n<2) return 0;
        Cat _c(*this, EC_MEM);
        const uint32_t cold=A.NewLabel(),done=A.NewLabel();
        uint32_t val[12];uint32_t t=0;
        for(uint32_t k=0;k<n;++k){
            const auto& o=ops[first+k];
            if(o.form==F_PUSH_R)val[k]=GReg(o.a);
            else{val[k]=kTemps[t++];A.MovImm32(val[k],o.aux);}
        }
        A.Put(SUBi(GReg(ESP),GReg(ESP),4*n));
        A.Put(ANDmask28(X_P0,GReg(ESP)));
        A.Put(SUBi(X_P1,X_P0,g_storeChkLo>>12,true));
        A.Put(CMPi(X_P1,(g_codeHi-g_storeChkLo)>>12,true));
        A.Bc(C_CC,cold);
        A.Put(ADDi(X_P1,X_P0,4*n));A.Tb(X_P1,28,cold,true);   // stays inside the window
        A.Put(ADDXr(X_P1,X_MEM,X_P0));
        // push k lands at offset 4*(n-1-k): pair (k+1, k) is one STP at 4*(n-2-k).
        uint32_t k=0;
        while(k<n){
            const uint32_t off=4*(n-1-k);
            if(k+1<n){A.Put(STPw(val[k+1],val[k],X_P1,(int32_t)(off-4)));k+=2;}
            else{A.Put(STRw(val[k],X_P1,off));++k;}
        }
        A.Br(done);
        A.Bind(cold);
        A.Put(ADDi(GReg(ESP),GReg(ESP),4*n));
        for(uint32_t q=0;q<n;++q)if(!EmitOp(first+q,true)){A.Fail(Asm::BAD_TAILS);return 0;}
        A.Bind(done);
        g_pushRunOps+=n;
        return n;
#else
        (void)first;return 0;
#endif
    }

    uint32_t EmitCheckedPopRun(uint32_t first) {
#if defined(TJ_SWITCH_TRANSLATED)
        if(!g_fastMemOn || !g_r10Optimize) return 0;
        uint32_t n=0;
        while(first+n<nOps && n<8 && ops[first+n].form==F_POP_R &&
              !(ops[first+n].flags&HF_OP16) && ops[first+n].a!=ESP) ++n;
        if(n<2 || n*4>GuestSize()) return 0;
        if(g_maskedMem){
            A.Put(ANDmask28(X_P0,GReg(ESP)));A.Put(ADDXr(X_P1,X_MEM,X_P0));
            for(uint32_t k=0;k<n;){
                if(k+1<n && ops[first+k].a!=ops[first+k+1].a){
                    A.Put(LDPw(GReg(ops[first+k].a),GReg(ops[first+k+1].a),X_P1,k*4));k+=2;
                }else{A.Put(LDRw(GReg(ops[first+k].a),X_P1,k*4));++k;}
            }
            A.Put(ADDi(GReg(ESP),GReg(ESP),n*4));
            return n;
        }
        const uint32_t slow=A.NewLabel(),back=A.NewLabel();
        A.AddImm32(X_P0,GReg(ESP),-(int32_t)GuestBase(),X_P1);
        A.MovImm32(X_P1,GuestSize()-n*4);A.Put(CMPr(X_P0,X_P1));A.Bc(C_HI,slow);
        A.Put(FMOVxd(X_P1,8));A.Put(ADDXr(X_P1,X_P1,GReg(ESP)));
        for(uint32_t k=0;k<n;){
            if(k+1<n && ops[first+k].a!=ops[first+k+1].a){
                A.Put(LDPw(GReg(ops[first+k].a),GReg(ops[first+k+1].a),X_P1,k*4));k+=2;
            }else{A.Put(LDRw(GReg(ops[first+k].a),X_P1,k*4));++k;}
        }
        A.Put(ADDi(GReg(ESP),GReg(ESP),n*4));A.Bind(back);
        AddTail(TK_LOAD_RUN,false,slow,back,first,n,0,0);
        return n;
#else
        return 0;
#endif
    }

    // ---- effective address (§2.4): base + idx<<scale + disp (+ fs), all 32-bit so it
    // wraps identically to the interpreter's uint32 arithmetic, and the W-form result
    // zero-extends — which IS the host address. No translation, no bounds check. (P1)
    uint32_t EmitEA(const JitOp& o, uint32_t dst = W_EA) {
        Cat _c(*this, EC_EA);
        const bool hasB = o.base >= 0, hasI = o.idx >= 0;
        const bool fs = (o.flags & HF_SEGFS) != 0;
        constantEA = !hasB && !hasI && !fs;
        constantVA = (uint32_t)o.disp;
        if (hasB && !hasI && !fs && o.disp == 0) return GReg(o.base);  // the register IS the EA
        const uint32_t d = dst;
        if (hasB && hasI)  { A.Put(ADD(d, GReg(o.base), GReg(o.idx), o.scale));
                             if (o.disp) A.AddImm32(d, d, o.disp, W_F1); }
        else if (hasB)     A.AddImm32(d, GReg(o.base), o.disp, W_F1);   // v0.90: one ADD/SUB
        else if (hasI)     { if (o.scale) A.Put(LSLi(d, GReg(o.idx), o.scale));
                             else         A.Put(MOV(d, GReg(o.idx)));
                             if (o.disp) A.AddImm32(d, d, o.disp, W_F1); }
        else               A.MovImm32(d, (uint32_t)o.disp);
        if (fs) {
            A.LdLitX(X_P0, (uint64_t)(uintptr_t)&g_jitFsBase);
            A.Put(LDRw(W_F1, X_P0, 0));
            A.Put(ADD(d, d, W_F1));
        }
        return d;
    }

    // ---- guest store + SMC barrier (§2.4). Fast path: the guard bytes for the store's
    // FIRST and LAST byte (so a page-straddling store is covered exactly) and the store.
    // A guard hit goes to JitStoreSlow. `sideExit` mirrors M1's STORE_CHK placement
    // exactly — present on ordinary stores and pushes, absent on a call's return-address
    // push (whose successor's own prologue check covers the target).
    void EmitStore(uint32_t eaReg, uint32_t valReg, uint32_t size, uint32_t insnIdx,
                   bool sideExit, uint32_t preserve=WZR) {
        Cat _c(*this, EC_MEM);
#if defined(TJ_SWITCH_TRANSLATED)
        if (g_fastMemOn) {
            // An absolute guest address and the backing allocation are fixed
            // for the code cache's lifetime. Prove its translation once while
            // compiling, but keep the live SMC guard check on EVERY store.
            // Alias addresses retain the same canonicalization as guestWrite.
            if (g_r10Optimize && constantEA && eaReg == W_EA &&
                GuestHostBase() && size <= GuestSize()) {
                const uint32_t va=GuestCanonicalAddress(constantVA), off=va-GuestBase();
                const uint32_t first=va>>kGuardShift, last=(va+size-1u)>>kGuardShift;
                if (g_maskedMem && off<=GuestSize()-size && (va+size<=g_codeLo || va>=g_codeHi)) {
                    A.LdLitX(X_P1,(uint64_t)(uintptr_t)GuestHostBase()+off);
                    A.Put(size==4?STRw(valReg,X_P1,0):size==2?STRH(valReg,X_P1,0):STRB(valReg,X_P1,0));
                    ++g_maskedStores;
                    return;
                }
                if (off<=GuestSize()-size && first<kGuardPages && last>=first && last<kGuardPages) {
                    const uint32_t slow=A.NewLabel(), back=A.NewLabel();
                    A.LdLitX(X_P0,(uint64_t)(uintptr_t)(g_jitGuard+first));
                    A.Put(LDRB(W_F0,X_P0,0));
                    if (last!=first) {
                        A.Put(LDRB(W_F1,X_P0,last-first));
                        A.Put(ORR(W_F0,W_F0,W_F1));
                    }
                    A.Cbnz(W_F0,slow);
                    A.LdLitX(X_P1,(uint64_t)(uintptr_t)GuestHostBase()+off);
                    A.Put(size==4?STRw(valReg,X_P1,0):size==2?STRH(valReg,X_P1,0):STRB(valReg,X_P1,0));
                    A.Bind(back);
                    AddTail(TK_STORE,sideExit,slow,back,eaReg,valReg,size,insnIdx,preserve);
                    return;
                }
            }
            if (g_maskedMem) {
                // v0.90: canonical address in w16; only the translated-code range needs
                // the SMC guard (out of line). Everything else is one plain store.
                const uint32_t cold=A.NewLabel(), back=A.NewLabel();
                A.Put(ANDmask28(X_P0,eaReg));
                A.Put(SUBi(X_P1,X_P0,g_storeChkLo>>12,true));
                A.Put(CMPi(X_P1,(g_codeHi-g_storeChkLo)>>12,true));
                A.Bc(C_CC,cold);
                A.Put(LdStReg(size==4?2:size==2?1:0,0,valReg,X_MEM,X_P0,2,false));
                A.Bind(back);
                AddTail(TK_MSTORE,sideExit,cold,back,eaReg,valReg,size,insnIdx,preserve);
                ++g_maskedGuardedStores;
                return;
            }
            // Only canonical low RAM reaches this path. Aliases and invalid ranges
            // use the shared translator. Subtract-and-compare rejects both underflow
            // and an access that crosses the end of the backing window.
            const uint32_t slow=A.NewLabel(), back=A.NewLabel();
            const uint32_t proven=checkedRange?A.NewLabel():0;
            if(checkedRange)A.Cbnz(7,proven);
            A.AddImm32(X_P0,eaReg,-(int32_t)GuestBase(),X_P1);
            A.MovImm32(X_P1, GuestSize()-size);
            A.Put(CMPr(X_P0, X_P1)); A.Bc(C_HI, slow);
            if(checkedRange)A.Bind(proven);
            EnsureGuard();
            A.Put(LSRi(W_F0, eaReg, kGuardShift));
            A.Put(LDRBreg(W_F0, X_GUARD, W_F0));
            if(size>1){
                A.Put(ADDi(W_F1, eaReg, size-1)); A.Put(LSRi(W_F1,W_F1,kGuardShift));
                A.Put(LDRBreg(W_F1,X_GUARD,W_F1)); A.Put(ORR(W_F0,W_F0,W_F1));
            }
            A.Cbnz(W_F0, slow);
            A.Put(FMOVxd(X_P1,8));
            // Fold guest address addition into the native store. Bounds and
            // BOTH live SMC guard checks above are unchanged, including unaligned
            // accesses crossing a guard line. UXTW matches the guest's 32-bit EA.
            A.Put(LdStReg(size==4?2:size==2?1:0,0,valReg,X_P1,eaReg,2,false));
            A.Bind(back);
            AddTail(TK_STORE,sideExit,slow,back,eaReg,valReg,size,insnIdx,preserve);
            return;
        }
        // The first Horizon M2 milestone keeps stores on the shared translated-memory
        // semantic path.  It preserves Xbox RAM aliases, the diagnostic fault latch and
        // SMC invalidation exactly; only the surrounding x86 block is native ARM64.
        A.Put(MOV(0, eaReg));
        A.Put(MOV(1, valReg));
        A.Put(MOVZ(2, size));
        A.LdLitX(3, genDataOff, /*self=*/true);
        A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitStoreSlow);
        Call(X_P1);
        guardLive = false;
        if (!sideExit) EmitMemoryFaultExit();
        if (sideExit) {
            const uint32_t lNo = A.NewLabel();
            A.Cbz(0, lNo);
            EmitSetEip(ops[insnIdx + 1].eip, W_F0);
            EmitRetireBack(nOps - (insnIdx + 1));
            EmitExit(EX_OK);
            A.Bind(lNo);
        }
#else
        EnsureGuard();
        const uint32_t lSlow = A.NewLabel(), lBack = A.NewLabel();
        A.Put(LSRi(W_F0, eaReg, 12));
        A.Put(LDRBreg(W_F0, X_GUARD, W_F0));
        if (size > 1) {
            A.Put(ADDi(W_F1, eaReg, size - 1));
            A.Put(LSRi(W_F1, W_F1, 12));
            A.Put(LDRBreg(W_F1, X_GUARD, W_F1));
            A.Put(ORR(W_F0, W_F0, W_F1));
        }
        A.Cbnz(W_F0, lSlow);
        A.Put(size == 4 ? STRw(valReg, eaReg, 0)
                        : size == 2 ? STRH(valReg, eaReg, 0) : STRB(valReg, eaReg, 0));
        A.Bind(lBack);
        AddTail(TK_STORE, sideExit, lSlow, lBack, eaReg, valReg, size, insnIdx);
#endif
    }

#if defined(TJ_SWITCH_TRANSLATED)
    void EmitMemoryFaultExit() {
        const uint32_t ok=A.NewLabel();
        A.LdLitX(X_P0,(uint64_t)(uintptr_t)GuestMemoryFaultFlag());
        A.Put(LDRB(X_P0,X_P0,0)); A.Cbz(X_P0,ok);
        EmitSetEip(ops[currentInsn].eip,W_F0);
        EmitRetireBack(nOps-currentInsn);
        if(hostSpill) A.Put(ADDXi(SP_REG,SP_REG,hostSpill));
        EmitExit(EX_OK);
        A.Bind(ok);
    }
    void EmitLoadCall(uint32_t dst, uint32_t ea, void* fn, unsigned size, bool sign=false) {
        if(g_fastMemOn && g_r10Optimize){
            // Absolute globals have a compile-time address. Prove the complete
            // access once, then embed its stable host pointer. Register/FS EAs
            // and invalid ranges retain their existing checked runtime path.
            if(constantEA && ea==W_EA && GuestHostBase() && size<=GuestSize()) {
                const uint32_t va=GuestCanonicalAddress(constantVA),off=va-GuestBase();
                if(off<=GuestSize()-size) {
                    A.LdLitX(X_P1,(uint64_t)(uintptr_t)GuestHostBase()+off);
                    A.Put(size==4?LDRw(dst,X_P1,0):size==2?(sign?LDRSHw(dst,X_P1,0):LDRH(dst,X_P1,0)):(sign?LDRSBw(dst,X_P1,0):LDRB(dst,X_P1,0)));
                    return;
                }
            }
            if(g_maskedMem){
                // v0.90: canonical 28-bit address, no bounds check, no slow tail.
                A.Put(ANDmask28(X_P0,ea));
                A.Put(LdStReg(size==4?2:size==2?1:0,sign&&size<4?3:1,dst,X_MEM,X_P0,2,false));
                return;
            }
            const uint32_t slow=A.NewLabel(), back=A.NewLabel();
            const uint32_t proven=checkedRange?A.NewLabel():0;
            if(checkedRange)A.Cbnz(7,proven);
            A.AddImm32(X_P0,ea,-(int32_t)GuestBase(),X_P1);
            A.MovImm32(X_P1,GuestSize()-size); A.Put(CMPr(X_P0,X_P1)); A.Bc(C_HI,slow);
            if(checkedRange)A.Bind(proven);
            A.Put(FMOVxd(X_P1,8));
            A.Put(LdStReg(size==4?2:size==2?1:0,sign&&size<4?3:1,dst,X_P1,ea,2,false));
            A.Bind(back);
            AddTail(TK_LOAD,false,slow,back,dst,ea,size|(sign?0x100u:0u),currentInsn);
            return;
        }
        uint32_t done=0;
        if(g_fastMemOn){
            const uint32_t slow=A.NewLabel(); done=A.NewLabel();
            A.AddImm32(X_P0,ea,-(int32_t)GuestBase(),X_P1);
            A.MovImm32(X_P1,GuestSize()-size); A.Put(CMPr(X_P0,X_P1)); A.Bc(C_HI,slow);
            A.Put(FMOVxd(X_P1,8));A.Put(ADDXr(X_P1,X_P1,ea));
            A.Put(size==4?LDRw(dst,X_P1,0):size==2?(sign?LDRSHw(dst,X_P1,0):LDRH(dst,X_P1,0)):(sign?LDRSBw(dst,X_P1,0):LDRB(dst,X_P1,0)));
            A.Br(done); A.Bind(slow);
        }
        const bool preserveEa = ea < 19 && ea != dst;
        if(preserveEa) SaveCallerEA(ea);
        A.Put(MOV(0, ea));
        A.LdLitX(X_P1, (uint64_t)(uintptr_t)fn); Call(X_P1);
        guardLive = false;
        if (dst != 0) A.Put(MOV(dst, 0));
        if(preserveEa) RestoreCallerEA(ea);
        EmitMemoryFaultExit();
        if(g_fastMemOn) A.Bind(done);
    }
    void EmitLoad8 (uint32_t dst, uint32_t ea) { EmitLoadCall(dst,ea,(void*)&JitLoad8T,1); }
    void EmitLoad16(uint32_t dst, uint32_t ea) { EmitLoadCall(dst,ea,(void*)&JitLoad16T,2); }
    void EmitLoad32(uint32_t dst, uint32_t ea) { EmitLoadCall(dst,ea,(void*)&JitLoad32T,4); }
    void EmitLoadS8(uint32_t dst, uint32_t ea) { EmitLoadCall(dst,ea,(void*)&JitLoadS8T,1,true); }
    void EmitLoadS16(uint32_t dst, uint32_t ea){ EmitLoadCall(dst,ea,(void*)&JitLoadS16T,2,true); }
    void SaveCallerEA(uint32_t ea) {
        A.Put(SUBXi(SP_REG, SP_REG, 16)); hostSpill += 16;
        A.Put(STRw(ea, SP_REG, 0));
    }
    void RestoreCallerEA(uint32_t ea) {
        A.Put(LDRw(ea, SP_REG, 0));
        A.Put(ADDXi(SP_REG, SP_REG, 16)); hostSpill -= 16;
    }
#else
    void EmitLoad8 (uint32_t dst, uint32_t ea) { A.Put(LDRB(dst, ea, 0)); }
    void EmitLoad16(uint32_t dst, uint32_t ea) { A.Put(LDRH(dst, ea, 0)); }
    void EmitLoad32(uint32_t dst, uint32_t ea) { A.Put(LDRw(dst, ea, 0)); }
    void EmitLoadS8(uint32_t dst, uint32_t ea) { A.Put(LDRSBw(dst, ea, 0)); }
    void EmitLoadS16(uint32_t dst, uint32_t ea){ A.Put(LDRSHw(dst, ea, 0)); }
    void SaveCallerEA(uint32_t ea) {
        A.Put(SUBXi(SP_REG, SP_REG, 16)); hostSpill += 16;
        A.Put(STRw(ea, SP_REG, 0));
    }
    void RestoreCallerEA(uint32_t ea) {
        A.Put(LDRw(ea, SP_REG, 0));
        A.Put(ADDXi(SP_REG, SP_REG, 16)); hostSpill -= 16;
    }
#endif

    // Common register shifts never need the C++ shift helper. Keep the original
    // helper for carry rotates, memory operands and narrow operands. This stencil
    // deliberately follows ShiftOp's defined handling of otherwise undefined OF
    // and AF: counts greater than one clear OF, and shifts clear AF.
    bool EmitShift32Immediate(const JitOp& o) {
        if (!g_r10Optimize || !(o.flags & HF_ISREG) ||
            (o.flags & (HF_BYTE | HF_OP16)) || o.form != F_SHIFT32_IMM ||
            o.b == 2 || o.b == 3) return false;
        const uint32_t n = o.aux & 31u;
        if (!n) return true; // A zero count preserves the value AND every flag.
        const uint32_t src = GReg(o.rm);
        if (o.b == 0 || o.b == 1) {
            // ROL n == ROR (32-n). The two source operands precede writeback,
            // including ECX as a destination; no guest register is scratch.
            const uint32_t right = o.b == 0 ? 32u-n : n;
            A.Put(LSRi(W_MEM, src, right));
            A.Put(ORR(W_MEM, W_MEM, src, 32u-right));
            if (!omitFlags) {
                A.Put(UBFX(W_F0, W_MEM, o.b == 0 ? 0 : 31, 1));
                if (n == 1) {
                    A.Put(UBFX(W_F1, W_MEM, 31, 1));
                    if (o.b == 0) A.Put(EOR(W_F1, W_F1, W_F0));
                    else {
                        A.Put(UBFX(W_F2, W_MEM, 30, 1));
                        A.Put(EOR(W_F1, W_F1, W_F2));
                    }
                    A.Put(ORR(W_F0, W_F0, W_F1, 11));
                }
                EmitMerge(0x801); // Rotates preserve ZF, SF, PF and AF.
            }
        } else {
            const bool left = o.b == 4 || o.b == 6;
            A.Put(left ? LSLi(W_MEM, src, n) : o.b == 5 ? LSRi(W_MEM, src, n) :
                  Bitfield(0, false, W_MEM, src, n, 31)); // ASR immediate
            if (!omitFlags) {
                A.Put(UBFX(W_F0, src, left ? 32u-n : n-1u, 1)); // CF
                if (n == 1 && o.b != 7) {
                    A.Put(UBFX(W_F1, left ? W_MEM : src, 31, 1));
                    if (left) A.Put(EOR(W_F1, W_F1, W_F0));
                    A.Put(ORR(W_F0, W_F0, W_F1, 11));
                }
                A.Put(CMPi(W_MEM, 0));
                A.Put(CSET(W_F1, C_EQ)); A.Put(ORR(W_F0, W_F0, W_F1, 6));
                A.Put(UBFX(W_F1, W_MEM, 31, 1)); A.Put(ORR(W_F0, W_F0, W_F1, 7));
                EmitParity(W_MEM);
                EmitMerge(0x8D5);
            }
        }
        A.Put(MOV(src, W_MEM));
        return true;
    }

    bool EmitShift32Variable(const JitOp& o) {
        if(!g_r10Optimize || !(o.flags&HF_ISREG) || (o.flags&(HF_BYTE|HF_OP16)) ||
           o.form!=F_SHIFT32_CL || o.b==2 || o.b==3) return false;
        const uint32_t done=A.NewLabel(),src=GReg(o.rm),count=W_T0;
        A.Put(UBFX(count,GReg(ECX),0,5));A.Cbz(count,done);
        if(o.b==0 || o.b==1){
            if(o.b==0){A.Put(SUB(W_F1,WZR,count));A.Put(RORVw(W_MEM,src,W_F1));}
            else A.Put(RORVw(W_MEM,src,count));
            if(!omitFlags){
                A.Put(UBFX(W_F0,W_MEM,o.b==0?0:31,1));
                const uint32_t noOverflow=A.NewLabel();
                A.Put(CMPi(count,1));A.Bc(C_NE,noOverflow);
                A.Put(UBFX(W_F1,W_MEM,31,1));
                if(o.b==0) A.Put(EOR(W_F1,W_F1,W_F0));
                else{A.Put(UBFX(W_F2,W_MEM,30,1));A.Put(EOR(W_F1,W_F1,W_F2));}
                A.Put(ORR(W_F0,W_F0,W_F1,11));A.Bind(noOverflow);
                EmitMerge(0x801);
            }
        }else{
            const bool left=o.b==4 || o.b==6;
            A.Put(left?LSLVw(W_MEM,src,count):o.b==5?LSRVw(W_MEM,src,count):ASRVw(W_MEM,src,count));
            if(!omitFlags){
                A.Put(left?SUB(W_F1,WZR,count):SUBi(W_F1,count,1));
                A.Put(LSRVw(W_F0,src,W_F1));A.Put(UBFX(W_F0,W_F0,0,1));
                if(o.b!=7){
                    const uint32_t noOverflow=A.NewLabel();
                    A.Put(CMPi(count,1));A.Bc(C_NE,noOverflow);
                    A.Put(UBFX(W_F1,left?W_MEM:src,31,1));
                    if(left)A.Put(EOR(W_F1,W_F1,W_F0));
                    A.Put(ORR(W_F0,W_F0,W_F1,11));A.Bind(noOverflow);
                }
                A.Put(CMPi(W_MEM,0));A.Put(CSET(W_F1,C_EQ));A.Put(ORR(W_F0,W_F0,W_F1,6));
                A.Put(UBFX(W_F1,W_MEM,31,1));A.Put(ORR(W_F0,W_F0,W_F1,7));
                EmitParity(W_MEM);EmitMerge(0x8D5);
            }
        }
        A.Put(MOV(src,W_MEM));A.Bind(done);return true;
    }

    // ---- flags (§2.3), materialized EAGERLY AND COMPLETELY in w30 at every
    // instruction, exactly like the interpreter: PF from the interpreter's OWN g_parity
    // table, AF from (a^b^res)&0x10, CF/ZF/SF/OF from NZCV — x86 CF is the INVERSE of
    // ARM C after a subtract, and that inversion is the one piece of per-form knowledge
    // encoded here. The enter thunk publishes on every chain exit; Call publishes
    // before and reloads after every helper. Direct links retain w30 unchanged.
    // No individual flag computation is deferred and cold fault exits are coherent.
    void EmitParity(uint32_t res) {
        Cat _c(*this, EC_FLAGS);
        A.LdLitX(X_P0, (uint64_t)(uintptr_t)g_parity);
        A.Put(UXTB(W_F1, res));
        A.Put(LDRBreg(W_F1, X_P0, W_F1));
        A.Put(ORR(W_F0, W_F0, W_F1, 2));
    }
    void EmitMerge(uint32_t clearMask) {
        Cat _c(*this, EC_FLAGS);
        A.Put(MOVN(W_F2, clearMask));                 // ~clearMask in a single word
        A.Put(AND(W_FLAGS, W_FLAGS, W_F2));
        A.Put(ORR(W_FLAGS, W_FLAGS, W_F0));
    }
    void FlagsFromNZCV(uint32_t res, bool subLike, bool keepCF) {
        Cat _c(*this, EC_FLAGS);
        if (needFlags != 0x8D5u) {
            // v0.90: materialize only the flags a later reader observes.
            const uint32_t nd = needFlags;
            if (nd & 64u)   { A.Put(CSET(W_F1, C_EQ)); A.Put(BFI(W_FLAGS, W_F1, 6, 1)); }
            if (nd & 128u)  { A.Put(CSET(W_F1, C_MI)); A.Put(BFI(W_FLAGS, W_F1, 7, 1)); }
            if (nd & 2048u) { A.Put(CSET(W_F1, C_VS)); A.Put(BFI(W_FLAGS, W_F1, 11, 1)); }
            if (!keepCF && (nd & 1u)) { A.Put(CSET(W_F1, subLike ? C_CC : C_CS)); A.Put(BFI(W_FLAGS, W_F1, 0, 1)); }
            if (nd & 16u) { A.Put(EOR(W_F1, W_AB, res)); A.Put(UBFX(W_F1, W_F1, 4, 1)); A.Put(BFI(W_FLAGS, W_F1, 4, 1)); }
            if (nd & 4u) {
                A.LdLitX(X_P0, (uint64_t)(uintptr_t)g_parity);
                A.Put(UXTB(W_F1, res)); A.Put(LDRBreg(W_F1, X_P0, W_F1)); A.Put(BFI(W_FLAGS, W_F1, 2, 1));
            }
            return;
        }
        if(carryOnlyFlags && !keepCF){
            A.Put(CSET(W_F0,subLike?C_CC:C_CS));EmitMerge(1);return;
        }
        // Each arithmetic flag is fully published without a final clear/merge.
        // BFI and these value operations preserve the producer's NZCV for the
        // immediately adjacent native conditional branch; unrelated x86 bits
        // and INC/DEC's incoming carry remain unchanged throughout.
        A.Put(CSET(W_F1, C_EQ)); A.Put(BFI(W_FLAGS, W_F1, 6, 1));      // ZF
        A.Put(CSET(W_F1, C_MI)); A.Put(BFI(W_FLAGS, W_F1, 7, 1));      // SF
        A.Put(CSET(W_F1, C_VS)); A.Put(BFI(W_FLAGS, W_F1, 11, 1));     // OF
        if (!keepCF) {
            A.Put(CSET(W_F1, subLike ? C_CC : C_CS));                 // CF (inverted for sub)
            A.Put(BFI(W_FLAGS, W_F1, 0, 1));
        }
        A.Put(EOR(W_F1, W_AB, res));                                  // AF
        A.Put(UBFX(W_F1, W_F1, 4, 1));
        A.Put(BFI(W_FLAGS, W_F1, 4, 1));
        A.LdLitX(X_P0, (uint64_t)(uintptr_t)g_parity);
        A.Put(UXTB(W_F1, res));
        A.Put(LDRBreg(W_F1, X_P0, W_F1));
        A.Put(BFI(W_FLAGS, W_F1, 2, 1));                               // PF
    }
    // Byte-width logical flags: CF=OF=AF=0, ZF/SF/PF from the BYTE result. Not a width
    // parameter on FlagsLogical because none of the three bits can come from NZCV here --
    // a 32-bit ANDS on a zero-extended byte always reports N=0, and Z would be right only by
    // accident. res8 must already be zero-extended.
    void FlagsLogical8(uint32_t res8) {
        Cat _c(*this, EC_FLAGS);
        if (needFlags != 0x8D5u) { FlagsLogicalNeed(res8, false, 7); return; }
        A.Put(CMPi(res8, 0));
        A.Put(CSET(W_F1, C_EQ)); A.Put(ORR(W_F0, WZR, W_F1, 6));      // ZF
        A.Put(UBFX(W_F1, res8, 7, 1)); A.Put(ORR(W_F0, W_F0, W_F1, 7)); // SF = bit 7
        EmitParity(res8);
        EmitMerge(0x8D5);                                             // CF/OF/AF cleared too
    }

    // FlagsLogic: CF=OF=AF=0, ZF/SF/PF from the result. `nzSet` when the producing op was
    // ANDS and already left N/Z correct for the value.
    // v0.90: logical-result flags restricted to `nd` (CF/OF/AF become 0 when needed).
    void FlagsLogicalNeed(uint32_t res, bool nzSet, uint32_t signBit) {
        const uint32_t nd = needFlags & 0x8D5u;
        // v0.90: a producer fused with the adjacent JCC leaves N/Z for the branch.
        if (fuseNZ && !nzSet && !(nd & (64u|128u))) A.Put(CMPi(res, 0));
        if (!nd) return;
        if ((nd & (64u|128u)) && !nzSet) A.Put(CMPi(res, 0));
        bool any = false;
        if (nd & 64u) { A.Put(CSET(W_F1, C_EQ)); A.Put(ORR(W_F0, WZR, W_F1, 6)); any = true; }
        if (nd & 128u) {
            if (signBit == 31) A.Put(CSET(W_F1, C_MI)); else A.Put(UBFX(W_F1, res, signBit, 1));
            A.Put(ORR(W_F0, any ? W_F0 : WZR, W_F1, 7)); any = true;
        }
        if (nd & 4u) {
            A.LdLitX(X_P0, (uint64_t)(uintptr_t)g_parity);
            A.Put(UXTB(W_F1, res)); A.Put(LDRBreg(W_F1, X_P0, W_F1));
            A.Put(ORR(W_F0, any ? W_F0 : WZR, W_F1, 2)); any = true;
        }
        if (!any) A.Put(MOVZ(W_F0, 0));
        EmitMerge(nd);
    }
    void FlagsLogical(uint32_t res, bool nzSet) {
        Cat _c(*this, EC_FLAGS);
        if (needFlags != 0x8D5u) { FlagsLogicalNeed(res, nzSet, 31); return; }
        if(carryOnlyFlags){A.Put(MOVZ(W_F0,0));EmitMerge(1);return;}
        if (!nzSet) A.Put(CMPi(res, 0));
        A.Put(CSET(W_F1, C_EQ)); A.Put(ORR(W_F0, WZR, W_F1, 6));
        A.Put(CSET(W_F1, C_MI)); A.Put(ORR(W_F0, W_F0, W_F1, 7));
        EmitParity(res);
        EmitMerge(0x8D5);
    }

    // TEST with a constant mask cannot set bits outside that mask. Preserve
    // all guest flags, but avoid deriving a proven-zero sign bit or a known
    // low-byte parity. The actual memory read and fault path still execute.
    void FlagsLogicalMask(uint32_t res,uint32_t mask,unsigned bits,bool nzSet){
        Cat _c(*this,EC_FLAGS);
        if (needFlags != 0x8D5u) { FlagsLogicalNeed(res, nzSet && bits==32, bits-1); return; }
        if(!mask){A.Put(MOVZ(W_F0,0x44));EmitMerge(0x8D5);return;}
        if(!nzSet)A.Put(CMPi(res,0));
        A.Put(CSET(W_F1,C_EQ));A.Put(ORR(W_F0,WZR,W_F1,6));
        if(mask<=0x80 && !(mask&(mask-1))){
            // Zero and a single set low-byte bit are the only possibilities.
            A.Put(ORR(W_F0,W_F0,W_F1,2));
        }else if(!(mask&0xff)){
            A.Put(MOVZ(W_F1,1));A.Put(ORR(W_F0,W_F0,W_F1,2));
        }else EmitParity(res);
        if(mask&(1u<<(bits-1))){
            A.Put(UBFX(W_F1,res,bits-1,1));A.Put(ORR(W_F0,W_F0,W_F1,7));
        }
        EmitMerge(0x8D5);
    }

    // ---- byte ALU. Not a width parameter on the 32-bit path: at eight bits every flag
    // comes from a different place (CF is bit 8 of a 32-bit sum, SF is bit 7, OF is a
    // sign-agreement test on bit 7), and adc/sbb rule out the usual trick of shifting the
    // operands into the top byte, because the carry-in would land at bit 0 instead of bit 24.
    // So this mirrors the interpreter's OWN formulas -- FlagsAdd/FlagsSub with bits=8 --
    // term for term, which is also what makes the self-test's comparison meaningful.
    //   a8, b8: zero-extended byte operands.  Result byte is left in W_RES.
    void EmitAlu8(int op, uint32_t a8, uint32_t b8) {
        if (op == 1 || op == 4 || op == 6) {                 // or / and / xor
            A.Put(op == 1 ? ORR(W_RES, a8, b8)
                : op == 4 ? AND(W_RES, a8, b8) : EOR(W_RES, a8, b8));
            FlagsLogical8(W_RES);
            return;
        }
        Cat _c(*this, EC_WORK);
        const bool sub = (op == 5 || op == 3 || op == 7);     // sub / sbb / cmp
        // carry-in: 0 for add/sub/cmp, x86 CF for adc/sbb
        uint32_t cin = WZR;
        if (op == 2 || op == 3) {
            A.Put(UBFX(W_F2, W_FLAGS, 0, 1));
            cin = W_F2;
        }
        // wide = a +/- b -/+ cin, kept in 32 bits: for BOTH directions bit 8 is exactly the
        // x86 carry/borrow (a-b-c goes negative iff a < b+c, and then bits 8.. are all set).
        if (sub) { A.Put(SUB(W_T0, a8, b8)); if (cin != WZR) A.Put(SUB(W_T0, W_T0, cin)); }
        else     { A.Put(ADD(W_T0, a8, b8)); if (cin != WZR) A.Put(ADD(W_T0, W_T0, cin)); }
        A.Put(UXTB(W_RES, W_T0));                             // res = wide & 0xFF
        {
            Cat _cf(*this, EC_FLAGS);
            A.Put(UBFX(W_F1, W_T0, 8, 1));                    // CF = bit 8 of the wide value
            A.Put(ORR(W_F0, WZR, W_F1));
            A.Put(EOR(W_F1, a8, b8));                         // AF = (a^b^res) bit 4
            A.Put(EOR(W_F1, W_F1, W_RES));
            A.Put(UBFX(W_F1, W_F1, 4, 1));
            A.Put(ORR(W_F0, W_F0, W_F1, 4));
            if (sub) {                                        // OF = (a^b) & (a^res) bit 7
                A.Put(EOR(W_F1, a8, b8));
                A.Put(EOR(W_F2, a8, W_RES));
            } else {                                          // OF = (a^res) & (b^res) bit 7
                A.Put(EOR(W_F1, a8, W_RES));
                A.Put(EOR(W_F2, b8, W_RES));
            }
            A.Put(AND(W_F1, W_F1, W_F2));
            A.Put(UBFX(W_F1, W_F1, 7, 1));
            A.Put(ORR(W_F0, W_F0, W_F1, 11));
            A.Put(CMPi(W_RES, 0));                            // ZF
            A.Put(CSET(W_F1, C_EQ)); A.Put(ORR(W_F0, W_F0, W_F1, 6));
            A.Put(UBFX(W_F1, W_RES, 7, 1));                   // SF = bit 7
            A.Put(ORR(W_F0, W_F0, W_F1, 7));
            EmitParity(W_RES);
            EmitMerge(0x8D5);
        }
    }

    // ---- the grouped ALU (AluOp's eight indices), operands already in registers.
    // `dst` is the writeback register, or W_RES for cmp (index 7), which has none.
    void EmitAlu(int op, uint32_t dst, uint32_t a, uint32_t b) {
        if (omitFlags && op != 2 && op != 3) {
            // Only selected when a later non-faulting register operation replaces
            // all six flags before any observer, helper, store or block exit.
            A.Put(op==1?ORR(dst,a,b):op==4?AND(dst,a,b):op==6?EOR(dst,a,b):
                  (op==5||op==7)?SUB(dst,a,b):ADD(dst,a,b));
            return;
        }
        switch (op) {
        case 1: A.Put(ORR(dst, a, b));  FlagsLogical(dst, false); return;   // or
        case 4: A.Put(ANDS(dst, a, b)); FlagsLogical(dst, true);  return;   // and
        case 6: A.Put(EOR(dst, a, b));  FlagsLogical(dst, false); return;   // xor
        default: break;
        }
        A.Put(EOR(W_AB, a, b));                        // AF input, before NZCV is touched
        switch (op) {
        case 0: A.Put(ADDS(dst, a, b)); FlagsFromNZCV(dst, false, false); return;
        case 2:                                        // adc: ARM C := x86 CF
            A.Put(UBFX(W_F1, W_FLAGS, 0, 1));
            A.Put(CMPi(W_F1, 1));                      // C = (cf >= 1) = cf
            A.Put(ADCS(dst, a, b)); FlagsFromNZCV(dst, false, false); return;
        case 3:                                        // sbb: ARM C := NOT x86 CF
            A.Put(UBFX(W_F1, W_FLAGS, 0, 1));
            A.Put(CMPr(WZR, W_F1));                    // C = (0 >= cf) = !cf
            A.Put(SBCS(dst, a, b)); FlagsFromNZCV(dst, true, false); return;
        case 5: A.Put(SUBS(dst, a, b)); FlagsFromNZCV(dst, true, false); return;
        default: A.Put(SUBS(W_RES, a, b)); FlagsFromNZCV(W_RES, true, false); return;  // cmp
        }
    }

    // ---- 8-bit register views (Reg8: 0-3 = AL CL DL BL, 4-7 = AH CH DH BH)
    void Reg8Read (uint32_t dst, int i) { A.Put(UBFX(dst, GReg(i & 3), ((i >> 2) & 1) * 8, 8)); }
    void Reg8ReadS(uint32_t dst, int i) { A.Put(SBFX(dst, GReg(i & 3), ((i >> 2) & 1) * 8, 8)); }
    void Reg8Write(int i, uint32_t src) { A.Put(BFI(GReg(i & 3), src, ((i >> 2) & 1) * 8, 8)); }

    // ---- operand-size override helpers.  The common 0x66 forms keep their existing
    // F_* identity and carry HF_OP16, so block shape/linking stays unchanged.  Moves are
    // cheap A64 bitfield operations; arithmetic calls the interpreter's exact 16-bit flag
    // helpers but stays inside the native block instead of paying a dispatcher+decode trip.
    void Reg16Read(uint32_t dst, int i) { A.Put(UXTH(dst, GReg(i))); }
    void Reg16Write(int i, uint32_t src) { A.Put(BFI(GReg(i), src, 0, 16)); }
    void FlagsLogical16(uint32_t res) {
        A.Put(CMPi(res,0));A.Put(CSET(W_F1,C_EQ));A.Put(ORR(W_F0,WZR,W_F1,6));
        A.Put(UBFX(W_F1,res,15,1));A.Put(ORR(W_F0,W_F0,W_F1,7));
        EmitParity(res);EmitMerge(0x8D5);
    }
    // Exact word arithmetic on zero-extended w2/w3. The wide result retains
    // carry/borrow at bit16, including ADC/SBB; all flags follow AluOp's rules.
    // Reg16Write still preserves the upper half of the guest register.
    void EmitAlu16Native(uint32_t op,bool keepCF=false) {
        if(op==1 || op==4 || op==6){
            A.Put(op==1?ORR(W_RES,W_T0,W_T1):op==4?AND(W_RES,W_T0,W_T1):EOR(W_RES,W_T0,W_T1));
            FlagsLogical16(W_RES);return;
        }
        const bool sub=op==3 || op==5 || op==7;
        if(op==2 || op==3){A.Put(UBFX(W_F2,W_FLAGS,0,1));}
        A.Put(sub?SUB(W_MEM,W_T0,W_T1):ADD(W_MEM,W_T0,W_T1));
        if(op==2 || op==3) A.Put(sub?SUB(W_MEM,W_MEM,W_F2):ADD(W_MEM,W_MEM,W_F2));
        A.Put(UXTH(W_RES,W_MEM));
        if(keepCF) A.Put(MOVZ(W_F0,0));else A.Put(UBFX(W_F0,W_MEM,16,1));
        A.Put(EOR(W_F1,W_T0,W_T1));A.Put(EOR(W_F1,W_F1,W_RES));
        A.Put(UBFX(W_F1,W_F1,4,1));A.Put(ORR(W_F0,W_F0,W_F1,4));
        A.Put(EOR(W_F1,W_T0,sub?W_T1:W_RES));
        A.Put(EOR(W_F2,sub?W_T0:W_T1,W_RES));A.Put(AND(W_F1,W_F1,W_F2));
        A.Put(UBFX(W_F1,W_F1,15,1));A.Put(ORR(W_F0,W_F0,W_F1,11));
        A.Put(CMPi(W_RES,0));A.Put(CSET(W_F1,C_EQ));A.Put(ORR(W_F0,W_F0,W_F1,6));
        A.Put(UBFX(W_F1,W_RES,15,1));A.Put(ORR(W_F0,W_F0,W_F1,7));
        EmitParity(W_RES);EmitMerge(keepCF?0x8D4:0x8D5);
    }
    void CallAlu16(uint32_t op) {
        if(g_r10Optimize){EmitAlu16Native(op);return;}
        // w2/w3 already hold zero-extended operands.
        A.Put(MOVX(0, X_CPU)); A.Put(MOVZ(1, op));
        A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitAlu16); Call(X_P1);
        guardLive = false;
        if (W_RES != 0) A.Put(MOV(W_RES, 0));
    }
    void CallLogic16() {
        if(g_r10Optimize){FlagsLogical16(W_T0);return;}
        // w2 holds the logical result. Move it before x0 setup; x0 is unrelated.
        A.Put(MOV(1, W_T0)); A.Put(MOVX(0, X_CPU));
        A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitLogic16); Call(X_P1);
        guardLive = false;
    }
    void CallIncDec16(bool dec) {
        if(g_r10Optimize){A.Put(MOVZ(W_T1,1));EmitAlu16Native(dec?5:0,true);return;}
        // w2 carries the old low word. Preserve it into arg1 before arg2 is written.
        A.Put(MOV(1, W_T0)); A.Put(MOVX(0, X_CPU)); A.Put(MOVZ(2, dec ? 1 : 0));
        A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitIncDec16); Call(X_P1);
        guardLive = false;
        if (W_RES != 0) A.Put(MOV(W_RES, 0));
    }

    // r6 lean native host-hook bridge. The enter thunk normally writes the pinned guest
    // register file back only when a chain exits. PlatformEscape must see the live
    // values, so spill/reload around the callback exactly like that boundary would.
    void SpillGuestGprs(bool full=false) {
        // Mid-function game feature hooks inspect the live x86 register file,
        // unlike the original stack/fastcall D3D shims. Do not pass stale state.
        if(full){for(uint32_t r=0;r<8;++r)A.Put(STRw(GReg(r),X_CPU,OFF_R+r*4));return;}
        // r6: platform hooks only consume ESP plus ECX/EDX for the fastcall shader-
        // constant shims. x19..x26 are AAPCS64 callee-saved, so publishing all eight
        // guest GPRs on every one of the ~800 hook calls/frame was pure memory traffic.
        A.Put(STRw(GReg(ESP), X_CPU, OFF_R + ESP * 4));
        A.Put(STRw(GReg(ECX), X_CPU, OFF_R + ECX * 4));
        A.Put(STRw(GReg(EDX), X_CPU, OFF_R + EDX * 4));
    }
    void ReloadGuestGprs(bool full=false) {
        if(full){for(uint32_t r=0;r<8;++r)A.Put(LDRw(GReg(r),X_CPU,OFF_R+r*4));return;}
        // Host hook shims intentionally only change EAX and ESP (plus CpuState::eip).
        // All other guest registers remain live in their callee-saved ARM64 registers.
        A.Put(LDRw(GReg(EAX), X_CPU, OFF_R + EAX * 4));
        A.Put(LDRw(GReg(ESP), X_CPU, OFF_R + ESP * 4));
    }
    void EmitNativeRegionConst(uint32_t va) {
        // x19..x26 carry the LIVE register file; the lean D3D path is insufficient.
        for(uint32_t r=0;r<8;++r) A.Put(STRw(GReg(r),X_CPU,OFF_R+r*4));
        EmitSetEip(va,W_F0);
        A.Put(MOVX(0,X_CPU)); A.Put(MOVX(1,X_ACC));
        A.LdLitX(X_P1,(uint64_t)(uintptr_t)(void*)&JitNativeRegion); Call(X_P1);
        guardLive=false;
        A.Put(UBFX(W_F0,0,31,1));  // exit requested by memory fault or code mutation
        A.Put(UBFX(0,0,0,31)); A.Put(SUBi(0,0,1));
        A.Put(ADDXr(X_ACC,X_ACC,0)); // count original native instructions exactly
        for(uint32_t r=0;r<8;++r) A.Put(LDRw(GReg(r),X_CPU,OFF_R+r*4));
        const uint32_t lExitNative=A.NewLabel();
        A.Cbnz(W_F0,lExitNative);
        A.Put(LDRw(W_RES,X_CPU,OFF_EIP)); EmitDynamicGotoRaw(W_RES);
        A.Bind(lExitNative); EmitExit(EX_OK);
    }

    void EmitHostEscapeConst(uint32_t hookVa) {
        const uint32_t lFail = A.NewLabel();
        // Every game feature hook (80..127, platformEscape -> featureEscape) gets the full
        // register file: they read and write mid-function x86 state. The range used to end
        // at 111 (the last feature hook when it was written); hooks 112+ then saw stale
        // EBX/EBP/ESI/EDI in linked code (v0.94: FlaskDevolve reads EBP, FastFinish ESI).
        const bool full=(hookVa&0xFFFFu)>=80&&(hookVa&0xFFFFu)<128;
        SpillGuestGprs(full);
        EmitSetEip(hookVa, W_F0);
        A.Put(MOVX(0, X_CPU));
        A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitHostEscape); Call(X_P1);
        guardLive = false;
        ReloadGuestGprs(full);
        A.Cbz(0, lFail);
        A.Put(LDRw(W_RES, X_CPU, OFF_EIP));
        EmitDynamicGotoRaw(W_RES);              // host hook supplied the guest return EIP
        A.Bind(lFail);
        EmitExit(EX_OK);                        // preserve the old dispatcher fallback
    }

    // ---- exits ------------------------------------------------------------------
    void EmitSetEip(uint32_t va, uint32_t scratch) {
        A.MovImm32(scratch, va);
        A.Put(STRw(scratch, X_CPU, OFF_EIP));
    }
    // The prologue charged the whole block; an exit taken before the end gives back the
    // instructions that did not run.
    void EmitRetireBack(uint32_t notRun) { if (notRun) A.Put(SUBXi(X_ACC, X_ACC, notRun)); }
    void EmitExit(uint32_t code) { A.Put(MOVZ(0, code)); A.Br(lExit); }

    // A control transfer to a KNOWN VA. r5 first recognizes our patched platform-hook
    // entries and executes the host callback inside the native chain. This avoids a full
    // generated-code epilogue -> Run loop -> hostEscape -> JitStep -> enter-thunk cycle for
    // each of the hundreds of D3D/audio calls made by a heavy frame.
    uint32_t PatchedHookTarget(uint32_t va) {
        if (!g_linkOn || va < g_execLo || va + 5u > g_execHi) return 0;
        const uint8_t* p = GuestPtrConst<uint8_t>(va, 5);
        if (!p || GuestMemoryFaultPending() || p[0] != 0xE9) return 0;
        int32_t rel = 0; memcpy(&rel, p + 1, 4);
        uint32_t dst = va + 5u + (uint32_t)rel;
        return (dst & 0xFFFF0000u) == 0xF1000000u ? dst : 0u;
    }
    void EmitGoto(uint32_t va) {
        if(EngineNativeHasEntry(va)){EmitNativeRegionConst(va);return;}
        if (g_linkOn) {
            if ((va & 0xFFFF0000u) == 0xF1000000u) { EmitHostEscapeConst(va); return; }
            if (uint32_t hook = PatchedHookTarget(va)) { EmitHostEscapeConst(hook); return; }
        }
        const bool linkable = g_linkOn && va >= g_execLo && va < g_execHi &&
                              (uint32_t)(va - g_smcLo) < g_smcSpan;
        if (!linkable) { EmitSetEip(va, W_F0); EmitExit(EX_OK); return; }
        const uint32_t lSite = A.NewLabel();
        A.Bind(lSite);
        A.Put(B(1));                     // patch site: checked entry or proved body
        A.Adr(X_P1, lSite);              // ...until then, request the link and exit
        A.LdLitX(X_P0, (uint64_t)(uintptr_t)&g_jitLinkReq);
        A.MovImm32(W_F0, va);            // w13 -> x13 zero-extended: the 64-bit target
        if(sourceProofOff!=~0u)A.Put(MOVK(W_F0,1,2,true));
        A.Put(STPx(X_P1, W_F0, X_P0, 0));
        // Only tagged requests may consume sourceGen. An ineligible source has
        // the original zero-extended target and pays no extra emitted stores.
        // Finalize eligible records after all main/tail helpers are emitted.
        if(sourceProofOff!=~0u){
            A.LdLitX(X_P1,sourceProofOff,/*self=*/true);
            A.Put(STRx(X_P1,X_P0,offsetof(LinkReq,sourceGen)));
        }
        A.Put(STRw(W_F0, X_CPU, OFF_EIP));
        EmitExit(EX_OK);
    }

    // Raw dynamic-target lookup. r5 mixes high PC bits: the old `(target>>2)&4095`
    // made return sites separated by 16 KiB evict each other deterministically.
    void EmitDynamicGotoRaw(uint32_t targetReg) {
        if (!g_linkOn) { A.Put(STRw(targetReg, X_CPU, OFF_EIP)); EmitExit(EX_OK); return; }
        const uint32_t lMiss = A.NewLabel();
        if(g_r10Optimize){
            // Guest instructions are byte-aligned. Keeping the low two PC bits
            // prevents adjacent x86 return targets from evicting one another.
            A.Put(MOV(W_F0,targetReg));
            A.Put(EORlsr(W_F0,W_F0,targetReg,13));
            A.Put(EORlsr(W_F0,W_F0,targetReg,21));
        }else{
            A.Put(LSRi(W_F0,targetReg,2));
            A.Put(EORlsr(W_F0,W_F0,targetReg,15));
            A.Put(EORlsr(W_F0,W_F0,targetReg,23));
        }
        A.MovImm32(W_F1,g_r10Optimize?kDynMask:8191u);
        A.Put(AND(W_F0, W_F0, W_F1));
        A.Put(LSLi(W_F0, W_F0, 4));                    // sizeof(DynTarget) == 16
        A.LdLitX(X_P0, (uint64_t)(uintptr_t)&g_dynTarget[0]);
        A.Put(ADDXr(X_P0, X_P0, W_F0));                // W write zero-extends X_F0
        A.Put(LDRw(W_F1, X_P0, 0));
        A.Put(CMPr(W_F1, targetReg));
        A.Bc(C_NE, lMiss);
        A.Put(LDRx(X_P1, X_P0, 8));
        A.Put(BR(X_P1));
        A.Bind(lMiss);
        A.Put(STRw(targetReg, X_CPU, OFF_EIP));
        EmitExit(EX_OK);
    }

    // Dynamic counterpart used by RET/JMP r/m/CALL r/m. Runtime platform-hook targets
    // (notably audio vtables) get the same in-chain callback path as static hook stubs.
    void EmitDynamicGoto(uint32_t targetReg) {
        if (!g_linkOn) { EmitDynamicGotoRaw(targetReg); return; }
        const uint32_t lNormal = A.NewLabel(), lFail = A.NewLabel(), lFeature=A.NewLabel();
        A.Put(LSRi(W_F0, targetReg, 16));
        A.MovImm32(W_F1, 0xF100u);
        A.Put(CMPr(W_F0, W_F1));
        A.Bc(C_NE, lNormal);
        A.Put(STRw(targetReg, X_CPU, OFF_EIP));
        A.Put(UBFX(W_F0,targetReg,0,16));A.Put(SUBi(W_F0,W_F0,80));
        A.Put(CMPi(W_F0,31));A.Bc(C_LS,lFeature);
        SpillGuestGprs();
        A.Put(MOVX(0, X_CPU));
        A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitHostEscape); Call(X_P1);
        guardLive = false;
        ReloadGuestGprs();
        A.Cbz(0, lFail);
        A.Put(LDRw(W_RES, X_CPU, OFF_EIP));
        EmitDynamicGotoRaw(W_RES);
        A.Bind(lFeature);
        SpillGuestGprs(true);
        A.Put(MOVX(0,X_CPU));
        A.LdLitX(X_P1,(uint64_t)(uintptr_t)(void*)&JitHostEscape);Call(X_P1);
        guardLive=false;ReloadGuestGprs(true);A.Cbz(0,lFail);
        A.Put(LDRw(W_RES,X_CPU,OFF_EIP));EmitDynamicGotoRaw(W_RES);
        A.Bind(lFail);
        EmitExit(EX_OK);
        A.Bind(lNormal);
        EmitDynamicGotoRaw(targetReg);
    }

    // For adjacent native flag producers, NZCV still contains the exact N/Z/V
    // already published to guest EFLAGS. No flags are deferred. Only listed
    // no-store stencils are admitted; an incoming block never borrows NZCV.
    bool AdjacentNativeCondition(uint32_t index,uint8_t cc,CC& condition)const{
        if(!g_r10Optimize || !index)return false;
        const auto& p=ops[index-1];
        bool wide=false,zeroOnly=false;
        if(!(p.flags&(HF_OP16|HF_BYTE))){
            switch(p.form){
            case F_ALU_EAX_IMM:case F_INC_R:case F_DEC_R:wide=true;break;
            case F_ALU_R_RM32:case F_ALU_RM32_R:case F_ALU_RM32_IMM:
            case F_TEST_RM32_R:case F_TEST_RM32_IMM:
                wide=(p.flags&HF_ISREG)!=0;break;
            default:break;
            }
        }
        // Byte TEST ends with CMP of its zero-extended result, so only Z agrees.
        // The zero-immediate specialization has no CMP and is excluded here.
        if(p.form==F_TEST_RM8_R)zeroOnly=(p.flags&HF_ISREG)!=0;
        if(p.form==F_TEST_RM8_IMM)zeroOnly=(p.flags&HF_ISREG) && (p.aux&0xff);
        if(p.form==F_TEST8_AL_IMM)zeroOnly=(p.aux&0xff)!=0;
        if(zeroOnly){if(cc==4 || cc==5){condition=cc==4?C_EQ:C_NE;return true;}return false;}
        if(!wide)return false;
        switch(cc){
        case 0:condition=C_VS;break;case 1:condition=C_VC;break;
        case 4:condition=C_EQ;break;case 5:condition=C_NE;break;
        case 8:condition=C_MI;break;case 9:condition=C_PL;break;
        case 12:condition=C_LT;break;case 13:condition=C_GE;break;
        case 14:condition=C_LE;break;case 15:condition=C_GT;break;
        default:return false; // guest carry/parity have separate representations
        }
        return true;
    }

    // ---- one instruction --------------------------------------------------------
    // Every body below mirrors jit_blocks.cpp's label of the same name, which mirrors the
    // interpreter's switch case. Nothing here decides anything about x86 that those two
    // do not already decide.
    bool EmitOp(uint32_t i, bool skipFlags = false) {
        const bool previousFlagsOmitted=omitFlags;
        currentInsn = i;
        constantEA = false;
        needFlags = needArr ? needArr[i] : 0x8D5u;
        fuseNZ = fuseArr && i+1<nOps && fuseArr[i] && ops[i+1].form==F_JCC;
        omitFlags = !fuseNZ && (skipFlags || needFlags == 0);
        const JitOp& o = ops[i];
        carryOnlyFlags=false;
        // Only an adjacent register INC/DEC can observe this producer's carry.
        // It cannot fault or invoke a helper and replaces every other arithmetic
        // flag before a block exit. Short budgets execute the original tier.
        if(g_r10Optimize && !needArr && !skipFlags && i+1<nOps &&
           (ops[i+1].form==F_INC_R || ops[i+1].form==F_DEC_R) &&
           !(o.flags&(HF_OP16|HF_BYTE)) &&
           !(ops[i+1].flags&(HF_OP16|HF_BYTE))){
            carryOnlyFlags=o.form==F_ALU_EAX_IMM ||
                ((o.flags&HF_ISREG) && (o.form==F_ALU_R_RM32 || o.form==F_ALU_RM32_R || o.form==F_ALU_RM32_IMM));
        }
        const uint32_t next = ops[i + 1].eip;
        const bool isReg = (o.flags & HF_ISREG) != 0;

        switch (o.form) {
        case F_MOV_R_RM32:
            if (o.flags & HF_OP16) {
                if (isReg) { if (o.a != o.rm) { Reg16Read(W_MEM, o.rm); Reg16Write(o.a, W_MEM); } }
                else { uint32_t ea = EmitEA(o); EmitLoad16(W_MEM, ea); Reg16Write(o.a, W_MEM); }
            } else if (isReg) { if (o.a != o.rm) A.Put(MOV(GReg(o.a), GReg(o.rm))); }
            else { uint32_t ea = EmitEA(o); EmitLoad32(GReg(o.a), ea); }
            return true;
        case F_MOV_RM32_R:
            if (o.flags & HF_OP16) {
                Reg16Read(W_MEM, o.a);
                if (isReg) Reg16Write(o.rm, W_MEM);
                else { uint32_t ea = EmitEA(o); EmitStore(ea, W_MEM, 2, i, true); }
            } else if (isReg) { if (o.a != o.rm) A.Put(MOV(GReg(o.rm), GReg(o.a))); }
            else { uint32_t ea = EmitEA(o); EmitStore(ea, GReg(o.a), 4, i, true); }
            return true;
        case F_MOV_R8_RM8:
            if (isReg) { Reg8Read(W_MEM, o.rm); Reg8Write(o.a, W_MEM); }
            else { uint32_t ea = EmitEA(o); EmitLoad8(W_MEM, ea); Reg8Write(o.a, W_MEM); }
            return true;
        case F_MOV_RM8_R8:
            Reg8Read(W_MEM, o.a);
            if (isReg) Reg8Write(o.rm, W_MEM);
            else { uint32_t ea = EmitEA(o); EmitStore(ea, W_MEM, 1, i, true); }
            return true;
        case F_MOV_R_IMM32:
            if (o.flags & HF_OP16) { A.MovImm32(W_MEM, o.aux & 0xFFFFu); Reg16Write(o.a, W_MEM); }
            else A.MovImm32(GReg(o.a), o.aux);
            return true;
        case F_MOV_RM32_IMM:
            if (o.flags & HF_OP16) {
                A.MovImm32(W_MEM, o.aux & 0xFFFFu);
                if (isReg) Reg16Write(o.rm, W_MEM);
                else { uint32_t ea = EmitEA(o); EmitStore(ea, W_MEM, 2, i, true); }
            } else if (isReg) A.MovImm32(GReg(o.rm), o.aux);
            else { uint32_t ea = EmitEA(o); A.MovImm32(W_MEM, o.aux);
                   EmitStore(ea, W_MEM, 4, i, true); }
            return true;
        case F_ALU_R_RM32: {
            if (o.flags & HF_OP16) {
                if (isReg) { Reg16Read(W_T0, o.a); Reg16Read(W_T1, o.rm); }
                else { uint32_t ea = EmitEA(o); EmitLoad16(W_T1, ea); Reg16Read(W_T0, o.a); }
                CallAlu16(o.b);
                if (o.b != 7) Reg16Write(o.a, W_RES);
                return true;
            }
            uint32_t v;
            if (isReg) v = GReg(o.rm);
            else { uint32_t ea = EmitEA(o); EmitLoad32(W_MEM, ea); v = W_MEM; }
            EmitAlu(o.b, o.b != 7 ? GReg(o.a) : W_RES, GReg(o.a), v);
            return true;
        }
        case F_ALU_RM32_R:
            if (o.flags & HF_OP16) {
                if (isReg) {
                    Reg16Read(W_T0, o.rm); Reg16Read(W_T1, o.a);
                    CallAlu16(o.b); if (o.b != 7) Reg16Write(o.rm, W_RES);
                } else {
                    uint32_t ea = EmitEA(o);
                    if (ea != W_EA) { A.Put(MOV(W_EA, ea)); ea = W_EA; }
#if defined(TJ_SWITCH_TRANSLATED)
                    EmitLoad16(W_T0, ea);
#else
                    EmitLoad16(W_T0, ea);
#endif
                    Reg16Read(W_T1, o.a);
                    if(!g_r10Optimize) SaveCallerEA(ea);
                    CallAlu16(o.b);
                    if(!g_r10Optimize) RestoreCallerEA(ea);
                    if (o.b != 7) EmitStore(ea, W_RES, 2, i, true);
                }
                return true;
            }
            if (isReg) EmitAlu(o.b, o.b != 7 ? GReg(o.rm) : W_RES, GReg(o.rm), GReg(o.a));
            else {
                uint32_t ea = EmitEA(o);
#if defined(TJ_SWITCH_TRANSLATED)
                if (ea != W_EA) { A.Put(MOV(W_EA, ea)); ea = W_EA; }
                EmitLoad32(W_MEM, ea);
#else
                EmitLoad32(W_MEM, ea);
#endif
                EmitAlu(o.b, W_RES, W_MEM, GReg(o.a));
                if (o.b != 7) EmitStore(ea, W_RES, 4, i, true);
            }
            return true;
        case F_ALU_RM32_IMM:
            if (o.flags & HF_OP16) {
                if (isReg) {
                    Reg16Read(W_T0, o.rm); A.MovImm32(W_T1, o.aux & 0xFFFFu);
                    CallAlu16(o.b); if (o.b != 7) Reg16Write(o.rm, W_RES);
                } else {
                    uint32_t ea = EmitEA(o);
                    if (ea != W_EA) { A.Put(MOV(W_EA, ea)); ea = W_EA; }
#if defined(TJ_SWITCH_TRANSLATED)
                    EmitLoad16(W_T0, ea);
#else
                    EmitLoad16(W_T0, ea);
#endif
                    A.MovImm32(W_T1, o.aux & 0xFFFFu);
                    if(!g_r10Optimize) SaveCallerEA(ea);
                    CallAlu16(o.b);
                    if(!g_r10Optimize) RestoreCallerEA(ea);
                    if (o.b != 7) EmitStore(ea, W_RES, 2, i, true);
                }
                return true;
            }
            if (isReg) { A.MovImm32(W_MEM, o.aux);
                         EmitAlu(o.b, o.b != 7 ? GReg(o.rm) : W_RES, GReg(o.rm), W_MEM); }
            else {
                uint32_t ea = EmitEA(o);
#if defined(TJ_SWITCH_TRANSLATED)
                if (ea != W_EA) { A.Put(MOV(W_EA, ea)); ea = W_EA; }
                EmitLoad32(W_MEM, ea);
#else
                EmitLoad32(W_MEM, ea);
#endif
                A.MovImm32(W_RES, o.aux);
                EmitAlu(o.b, W_RES, W_MEM, W_RES);
                if (o.b != 7) EmitStore(ea, W_RES, 4, i, true);
            }
            return true;
        case F_ALU_EAX_IMM:
            if (o.flags & HF_OP16) {
                Reg16Read(W_T0, EAX); A.MovImm32(W_T1, o.aux & 0xFFFFu);
                CallAlu16(o.b); if (o.b != 7) Reg16Write(EAX, W_RES);
            } else {
                A.MovImm32(W_MEM, o.aux);
                EmitAlu(o.b, o.b != 7 ? GReg(EAX) : W_RES, GReg(EAX), W_MEM);
            }
            return true;
        // ---- byte TEST (84 / F6 /0 / A8). Flags only, and the byte semantics are what make
        // them their own stencils rather than a width parameter on the 32-bit path: ZF and PF
        // come from the low BYTE of the result, and SF is bit 7, not bit 31. CF, OF and AF are
        // cleared, exactly as the interpreter's FlagsLogic(res, 8) does.
        case F_TEST_RM8_R:
        case F_TEST_RM8_IMM: {
            uint32_t v;
            if (isReg) { Reg8Read(W_MEM, o.rm); v = W_MEM; }
            else { uint32_t ea = EmitEA(o); EmitLoad8(W_MEM, ea); v = W_MEM; }
            if (o.form == F_TEST_RM8_R) { Reg8Read(W_RES, o.a); A.Put(AND(W_RES, v, W_RES)); }
            else { A.MovImm32(W_RES, o.aux & 0xFF); A.Put(AND(W_RES, v, W_RES)); }
            if(o.form==F_TEST_RM8_IMM && g_r10Optimize)FlagsLogicalMask(W_RES,o.aux&0xff,8,false);
            else FlagsLogical8(W_RES);
            return true;
        }
        case F_TEST8_AL_IMM: {
            A.Put(UXTB(W_RES, GReg(EAX)));
            A.MovImm32(W_MEM, o.aux & 0xFF);
            A.Put(AND(W_RES, W_RES, W_MEM));
            if(g_r10Optimize)FlagsLogicalMask(W_RES,o.aux&0xff,8,false);
            else FlagsLogical8(W_RES);
            return true;
        }
        case F_TEST_RM32_R: {
            if (o.flags & HF_OP16) {
                if (isReg) Reg16Read(W_T0, o.rm);
                else { uint32_t ea = EmitEA(o); EmitLoad16(W_T0, ea); }
                Reg16Read(W_T1, o.a); A.Put(AND(W_T0, W_T0, W_T1)); CallLogic16();
                return true;
            }
            uint32_t v;
            if (isReg) v = GReg(o.rm);
            else { uint32_t ea = EmitEA(o); EmitLoad32(W_MEM, ea); v = W_MEM; }
            A.Put(ANDS(W_RES, v, GReg(o.a)));
            if (!omitFlags) FlagsLogical(W_RES, true);
            return true;
        }
        case F_MOVZX8:
            if (o.flags & HF_OP16) {
                if (isReg) Reg8Read(W_MEM, o.rm); else { uint32_t ea = EmitEA(o); EmitLoad8(W_MEM, ea); }
                Reg16Write(o.a, W_MEM);
            } else if (isReg) Reg8Read(GReg(o.a), o.rm);
            else { uint32_t ea = EmitEA(o); EmitLoad8(GReg(o.a), ea); }
            return true;
        case F_MOVZX16:
            if (o.flags & HF_OP16) {
                if (isReg) Reg16Read(W_MEM, o.rm); else { uint32_t ea = EmitEA(o); EmitLoad16(W_MEM, ea); }
                Reg16Write(o.a, W_MEM);
            } else if (isReg) A.Put(UXTH(GReg(o.a), GReg(o.rm)));
            else { uint32_t ea = EmitEA(o); EmitLoad16(GReg(o.a), ea); }
            return true;
        case F_MOVSX8:
            if (o.flags & HF_OP16) {
                if (isReg) Reg8ReadS(W_MEM, o.rm); else { uint32_t ea = EmitEA(o); EmitLoadS8(W_MEM, ea); }
                Reg16Write(o.a, W_MEM);
            } else if (isReg) Reg8ReadS(GReg(o.a), o.rm);
            else { uint32_t ea = EmitEA(o); EmitLoadS8(GReg(o.a), ea); }
            return true;
        case F_LEA: {
            // v0.90: a 32-bit LEA computes straight into its destination register.
            uint32_t ea = (o.flags & HF_OP16) ? EmitEA(o) : EmitEA(o, GReg(o.a));
            if (o.flags & HF_OP16) { if (ea != W_MEM) A.Put(MOV(W_MEM, ea)); Reg16Write(o.a, W_MEM); }
            else if (ea != GReg(o.a)) A.Put(MOV(GReg(o.a), ea));
            return true;
        }
        case F_PUSH_R: {
            // ⚠ `push esp` pushes the ORIGINAL esp: Push32's value argument is evaluated
            // BEFORE the decrement at every interpreter call site, and x86 agrees. Copy
            // first when the source is the stack pointer itself.
            uint32_t v = GReg(o.a);
            if (o.a == ESP) { A.Put(MOV(W_MEM, GReg(ESP))); v = W_MEM; }
            A.Put(SUBi(GReg(ESP), GReg(ESP), 4));
            EmitStore(GReg(ESP), v, 4, i, true);
            return true;
        }
        case F_PUSH_IMM:
            A.MovImm32(W_MEM, o.aux);
            A.Put(SUBi(GReg(ESP), GReg(ESP), 4));
            EmitStore(GReg(ESP), W_MEM, 4, i, true);
            return true;
        case F_POP_R:
            if (o.a == ESP) { EmitLoad32(W_MEM, GReg(ESP)); A.Put(MOV(GReg(ESP), W_MEM)); }
            else { EmitLoad32(GReg(o.a), GReg(ESP)); A.Put(ADDi(GReg(ESP), GReg(ESP), 4)); }
            return true;
        case F_INC_R:
        case F_DEC_R: {
            if (o.flags & HF_OP16) {
                Reg16Read(W_T0, o.a); CallIncDec16(o.form == F_DEC_R); Reg16Write(o.a, W_RES);
                return true;
            }
            // inc/dec preserve CF. AF = (a ^ 1 ^ res) bit 4, and bit 4 of 1 is 0, so
            // (a ^ res) bit 4 is the same value — W_AB carries `a`.
            const uint32_t r = GReg(o.a);
            if (omitFlags) {
                A.Put(o.form == F_INC_R ? ADDi(r,r,1) : SUBi(r,r,1));
                return true;
            }
            A.Put(MOV(W_AB, r));
            A.Put(o.form == F_INC_R ? ADDSi(r, r, 1) : SUBSi(r, r, 1));
            FlagsFromNZCV(r, o.form != F_INC_R, /*keepCF=*/true);
            return true;
        }
        // ---- SSE: the shared SseExec does the work (one implementation of the float
        // semantics, reached identically by the slow path, the hot path and here). What the
        // stencil buys is that the BLOCK NO LONGER ENDS at these instructions -- the census
        // put movaps/mulps/shufps/addps at ~30% of every remaining refusal, and a refusal
        // costs a dispatcher round trip plus a full interpreter decode.
        // ---- the 8-bit ALU grid. Writeback is a bitfield insert into the guest register
        // (or a byte store), and `cmp` (index 7) writes nothing at all -- same rule as 32-bit.
        case F_ALU8_R_RM8: {
            uint32_t v;
            if (isReg) { Reg8Read(W_MEM, o.rm); v = W_MEM; }
            else { uint32_t ea = EmitEA(o); EmitLoad8(W_MEM, ea); v = W_MEM; }
            Reg8Read(W_T1, o.a);
            EmitAlu8(o.b, W_T1, v);
            if (o.b != 7) Reg8Write(o.a, W_RES);
            return true;
        }
        case F_ALU8_RM8_R:
        case F_ALU8_RM8_IMM: {
            const bool imm = (o.form == F_ALU8_RM8_IMM);
            if (isReg) {
                Reg8Read(W_T1, o.rm);
                if (imm) A.MovImm32(W_MEM, o.aux & 0xFF); else Reg8Read(W_MEM, o.a);
                EmitAlu8(o.b, W_T1, W_MEM);
                if (o.b != 7) Reg8Write(o.rm, W_RES);
                return true;
            }
            uint32_t ea = EmitEA(o);
            if (ea != W_EA) { A.Put(MOV(W_EA, ea)); ea = W_EA; }   // EmitStore wants w9
            // The translated load already preserves the EA in its cold path.
            // Its native canonical path leaves this scratch address untouched.
            EmitLoad8(W_T1, ea);
            if (imm) A.MovImm32(W_MEM, o.aux & 0xFF); else Reg8Read(W_MEM, o.a);
            EmitAlu8(o.b, W_T1, W_MEM);                            // never touches w9
            if (o.b != 7) EmitStore(ea, W_RES, 1, i, true);
            return true;
        }
        case F_ALU8_AL_IMM: {
            A.Put(UXTB(W_T1, GReg(EAX)));
            A.MovImm32(W_MEM, o.aux & 0xFF);
            EmitAlu8(o.b, W_T1, W_MEM);
            if (o.b != 7) A.Put(BFI(GReg(EAX), W_RES, 0, 8));
            return true;
        }
        // ---- shifts and rotates: ShiftOp does the work (see the form comment). The count
        // is masked by ShiftOp itself, and `wrote` tells us whether a count of zero made the
        // whole thing a no-op -- x86 leaves both the operand AND the flags untouched there,
        // which is the rule most hand-written shift emitters get wrong.
        case F_SHIFT32_IMM:
        case F_SHIFT32_CL: {
            if (EmitShift32Immediate(o) || EmitShift32Variable(o)) return true;
            uint32_t ea = 0;
            const bool mem = !isReg;
            if (mem) { ea = EmitEA(o); if (ea != W_EA) { A.Put(MOV(W_EA, ea)); ea = W_EA; } }
            // 16 bytes of scratch for ShiftOp's `bool* wrote` (16, not 1: SP must stay
            // 16-byte aligned). x5 must be SP as a VALUE -- `mov x5, sp` is not encodable
            // (ORR reads register 31 as XZR), so it is `add x5, sp, #0`.
            A.Put(SUBXi(SP_REG, SP_REG, 16)); hostSpill += 16;
            // ⚠ w9 (the EA) is CALLER-SAVED: ShiftOp is free to clobber it, and when it did,
            // the writeback stored through garbage and faulted. Park it in the same scratch.
            if (mem) A.Put(STRw(ea, SP_REG, 8));
#if defined(TJ_SWITCH_TRANSLATED)
            // M2a r2: translated loads are C helper calls.  Do the load BEFORE marshalling
            // ShiftOp's x0/w1 arguments; the old ordering loaded x0=CpuState* and w1=op,
            // then called JitLoad32T(), which is allowed to clobber both caller-saved
            // registers before ShiftOp ever saw them.  A memory shift could therefore
            // enter ShiftOp with a bogus CpuState* and take down the host process.
            if (mem) { if (o.flags & HF_BYTE) EmitLoad8(W_MEM, ea); else if (o.flags & HF_OP16) EmitLoad16(W_MEM, ea); else EmitLoad32(W_MEM, ea); }
#endif
            A.Put(MOVX(0, X_CPU));
            A.Put(MOVZ(1, o.b));
#if defined(TJ_SWITCH_TRANSLATED)
            if (mem) A.Put(MOV(2, W_MEM)); else if (o.flags & HF_BYTE) Reg8Read(2, o.rm); else A.Put(MOV(2, GReg(o.rm)));
#else
            if (mem) { if (o.flags & HF_BYTE) EmitLoad8(2, ea); else if (o.flags & HF_OP16) EmitLoad16(2, ea); else EmitLoad32(2, ea); }
            else if (o.flags & HF_BYTE) Reg8Read(2, o.rm); else A.Put(MOV(2, GReg(o.rm)));
#endif
            if (o.form == F_SHIFT32_CL) A.Put(UXTB(3, GReg(ECX)));
            else                        A.MovImm32(3, o.aux);
            A.Put(MOVZ(4, (o.flags & HF_BYTE) ? 8 : ((o.flags & HF_OP16) ? 16 : 32)));
            A.Put(ADDXi(5, SP_REG, 0));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&ShiftOp);
            Call(X_P1);
            guardLive = false;                           // the call clobbered x14
            A.Put(MOV(W_MEM, 0));                        // w0 = the shifted result
            A.Put(LDRB(W_F1, SP_REG, 0));                // ...and the `wrote` byte
            if (mem) A.Put(LDRw(W_EA, SP_REG, 8));       // ...and the EA the call may have eaten
            A.Put(ADDXi(SP_REG, SP_REG, 16)); hostSpill -= 16;
            const uint32_t lSkip = A.NewLabel();
            A.Cbz(W_F1, lSkip);
            if (mem) EmitStore(W_EA, W_MEM, (o.flags & HF_BYTE) ? 1 : ((o.flags & HF_OP16) ? 2 : 4), i, true);
            else if (o.flags & HF_BYTE) Reg8Write(o.rm, W_MEM);
            else if (o.flags & HF_OP16) Reg16Write(o.rm, W_MEM);
            else A.Put(MOV(GReg(o.rm), W_MEM));
            A.Bind(lSkip);
            return true;
        }
        case F_MOV_R8_IMM: {
            A.MovImm32(W_MEM, o.aux & 0xFF);
            Reg8Write(o.a, W_MEM);
            return true;
        }
        case F_MOVSX16:
            if (o.flags & HF_OP16) {
                if (isReg) Reg16Read(W_MEM, o.rm); else { uint32_t ea = EmitEA(o); EmitLoad16(W_MEM, ea); }
                Reg16Write(o.a, W_MEM);              // sign-extension to 16 is the same 16-bit pattern
            } else if (isReg) A.Put(SBFX(GReg(o.a), GReg(o.rm), 0, 16));
            else { uint32_t ea = EmitEA(o); EmitLoadS16(GReg(o.a), ea); }
            return true;
        case F_TEST_RM32_IMM: {
            if (o.flags & HF_OP16) {
                if (isReg) Reg16Read(W_T0, o.rm); else { uint32_t ea = EmitEA(o); EmitLoad16(W_T0, ea); }
                A.MovImm32(W_T1, o.aux & 0xFFFFu); A.Put(AND(W_T0, W_T0, W_T1)); CallLogic16();
                return true;
            }
            uint32_t v;
            if (isReg) v = GReg(o.rm);
            else { uint32_t ea = EmitEA(o); EmitLoad32(W_MEM, ea); v = W_MEM; }
            A.MovImm32(W_F2, o.aux);
            A.Put(ANDS(W_RES, v, W_F2));
            if(!omitFlags){if(g_r10Optimize)FlagsLogicalMask(W_RES,o.aux,32,true);else FlagsLogical(W_RES,true);}
            return true;
        }
        case F_NOP:
            return true;
        case F_LEAVE:
            A.Put(MOV(GReg(ESP), GReg(EBP)));
            EmitLoad32(W_MEM, GReg(ESP));
            A.Put(ADDi(GReg(ESP), GReg(ESP), 4));
            A.Put(MOV(GReg(EBP), W_MEM));
            return true;
        case F_MOV_RM8_IMM:
            A.MovImm32(W_MEM, o.aux & 0xFFu);
            if (isReg) Reg8Write(o.rm, W_MEM);
            else { uint32_t ea = EmitEA(o); EmitStore(ea, W_MEM, 1, i, true); }
            return true;
        case F_IMUL_R_RM_IMM:
        case F_IMUL_R_RM: {
            if (isReg) A.Put(MOV(W_MEM, GReg(o.rm)));
            else { uint32_t ea = EmitEA(o); EmitLoad32(W_MEM, ea); }
            if (o.form == F_IMUL_R_RM) A.Put(MOV(W_T1, GReg(o.a))); else A.MovImm32(W_T1, o.aux);
            if(g_r10Optimize){
                // Signed 32x32 -> 64, then compare with the sign-extended low
                // word. Exactly Imul32Op's CF/OF rule; all other flags survive.
                A.Put(0x9B207C00u|(W_MEM<<16)|(W_T1<<5)|X_P0); // SMULL
                A.Put(MOV(GReg(o.a),X_P0));
                A.Put(Bitfield(0,true,X_P1,X_P0,0,31)); // SXTW low product
                A.Put(AddSubReg(true,true,true,XZR,X_P0,X_P1));
                A.Put(CSET(W_F0,C_NE));A.Put(ORR(W_F0,W_F0,W_F0,11));
                EmitMerge(0x801);
                return true;
            }
            A.Put(MOVX(0, X_CPU));
            if (o.form == F_IMUL_R_RM) { A.Put(MOV(1, W_T1)); A.Put(MOV(2, W_MEM)); }
            else { A.Put(MOV(1, W_MEM)); A.Put(MOV(2, W_T1)); }
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitImul32); Call(X_P1); guardLive = false;
            A.Put(MOV(GReg(o.a), 0));
            return true;
        }
        case F_SETCC_RM8:
            if(g_r10Optimize){
                switch(o.b>>1){
                case 0:A.Put(UBFX(W_MEM,W_FLAGS,11,1));break;
                case 1:A.Put(UBFX(W_MEM,W_FLAGS,0,1));break;
                case 2:A.Put(UBFX(W_MEM,W_FLAGS,6,1));break;
                case 3:A.Put(UBFX(W_MEM,W_FLAGS,0,1));A.Put(UBFX(W_F1,W_FLAGS,6,1));A.Put(ORR(W_MEM,W_MEM,W_F1));break;
                case 4:A.Put(UBFX(W_MEM,W_FLAGS,7,1));break;
                case 5:A.Put(UBFX(W_MEM,W_FLAGS,2,1));break;
                case 6:A.Put(EORlsr(W_MEM,W_FLAGS,W_FLAGS,4));A.Put(UBFX(W_MEM,W_MEM,7,1));break;
                default:A.Put(EORlsr(W_MEM,W_FLAGS,W_FLAGS,4));A.Put(UBFX(W_MEM,W_MEM,7,1));A.Put(UBFX(W_F1,W_FLAGS,6,1));A.Put(ORR(W_MEM,W_MEM,W_F1));break;
                }
                if(o.b&1){A.Put(MOVZ(W_F1,1));A.Put(EOR(W_MEM,W_MEM,W_F1));}
                if(isReg)Reg8Write(o.rm,W_MEM);
                else{uint32_t ea=EmitEA(o);EmitStore(ea,W_MEM,1,i,true);}
                return true;
            }
            A.Put(MOVX(0, X_CPU)); A.Put(MOVZ(1, o.b));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitCond); Call(X_P1); guardLive = false;
            A.Put(MOV(W_MEM, 0));
            if (isReg) Reg8Write(o.rm, W_MEM);
            else { uint32_t ea = EmitEA(o); EmitStore(ea, W_MEM, 1, i, true); }
            return true;
        case F_INCDEC_RM32: {
            if (isReg) A.Put(MOV(W_MEM, GReg(o.rm)));
            else { uint32_t ea = EmitEA(o); EmitLoad32(W_MEM, ea); }
            A.Put(MOVX(0, X_CPU)); A.Put(MOV(1, W_MEM)); A.Put(MOVZ(2, o.b != 0));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitIncDec32); Call(X_P1); guardLive = false;
            A.Put(MOV(W_RES, 0));
            if (isReg) A.Put(MOV(GReg(o.rm), W_RES));
            else { uint32_t ea = EmitEA(o); EmitStore(ea, W_RES, 4, i, true); }
            return true;
        }
        case F_PUSH_RM32: {
            if (isReg) A.Put(MOV(W_MEM, GReg(o.rm)));
            else { uint32_t ea = EmitEA(o); EmitLoad32(W_MEM, ea); }
            A.Put(SUBi(GReg(ESP), GReg(ESP), 4));
            EmitStore(GReg(ESP), W_MEM, 4, i, true);
            return true;
        }
        case F_REP_MOVS:
        case F_REP_CMPS:
        case F_REP_STOS: {
            uint32_t lRepDone = ~0u;
#if defined(TJ_SWITCH_TRANSLATED)
            // v0.90 inline REP MOVS/STOS (masked fast memory): DF clear, at most
            // 1 KiB, no forward overlap, both ranges inside the 256 MiB window and
            // the destination outside the translated-code range. Anything else
            // (and every CMPS) runs the original helper below. No flags change.
            if (g_maskedMem && o.form != F_REP_CMPS &&
                (o.b == 0xA4 || o.b == 0xA5 || o.b == 0xAA || o.b == 0xAB)) {
                const bool movs = o.form == F_REP_MOVS;
                const uint32_t es = (o.b == 0xA4 || o.b == 0xAA) ? 1u : ((o.flags & HF_OP16) ? 2u : 4u);
                const uint32_t shift = es == 4 ? 2 : es == 2 ? 1 : 0;
                const uint32_t lSlow = A.NewLabel(), lCopy = A.NewLabel(), lLoop = A.NewLabel();
                lRepDone = A.NewLabel();
                const uint32_t rC = GReg(ECX), rS = GReg(ESI), rD = GReg(EDI);
                const uint32_t N = W_MEM, S = W_EA, D = W_AB, T = W_RES;
                A.Cbz(rC, lRepDone);                       // count 0: architectural no-op
                A.Tb(W_FLAGS, 10, lSlow, true);            // DF set
                A.Put(CMPi(rC, 1024u >> shift)); A.Bc(C_HI, lSlow);
                if (shift) A.Put(LSLi(N, rC, shift)); else A.Put(MOV(N, rC));
                if (movs) {
                    // dst in (src, src+N) would replicate: exact helper.
                    A.Put(SUB(T, rD, rS)); A.Put(CMPr(T, N)); A.Bc(C_CC, lSlow);
                    A.Put(ANDmask28(S, rS));
                }
                A.Put(ANDmask28(D, rD));
                A.MovImm32(W_F0, 0x10000000u - 1024u);
                if (movs) { A.Put(CMPr(S, W_F0)); A.Bc(C_HI, lSlow); }
                A.Put(CMPr(D, W_F0)); A.Bc(C_HI, lSlow);
                // [D, D+N) vs the translated-code range (>= 4 KiB > N): test both ends.
                A.Put(SUBi(X_P0, D, g_storeChkLo >> 12, true));
                A.Put(CMPi(X_P0, (g_codeHi - g_storeChkLo) >> 12, true)); A.Bc(C_CC, lSlow);
                A.Put(ADD(X_P0, D, N)); A.Put(SUBi(X_P0, X_P0, 1));
                A.Put(SUBi(X_P0, X_P0, g_storeChkLo >> 12, true));
                A.Put(CMPi(X_P0, (g_codeHi - g_storeChkLo) >> 12, true)); A.Bc(C_CC, lSlow);
                A.Put(ADDXr(D, X_MEM, D));
                if (movs) A.Put(ADDXr(S, X_MEM, S));
                else {
                    // Replicate the element into x0/x1.
                    if (es == 1) { A.Put(UXTB(0, GReg(EAX))); A.Put(ORR(0, 0, 0, 8)); A.Put(ORR(0, 0, 0, 16)); }
                    else if (es == 2) { A.Put(UXTH(0, GReg(EAX))); A.Put(ORR(0, 0, 0, 16)); }
                    else A.Put(MOV(0, GReg(EAX)));
                    A.Put(LogicReg(1, false, true, 0, 0, 0, 0, 32)); // orr x0, x0, x0, lsl #32
                    A.Put(MOVX(1, 0));
                }
                A.Bind(lCopy);
                A.Put(SUBSi(T, N, 16)); 
                const uint32_t lTail = A.NewLabel();
                A.Bc(C_CC, lTail);
                A.Bind(lLoop);
                if (movs) A.Put(LDPxPost(0, 1, S, 16));
                A.Put(STPxPost(0, 1, D, 16));
                A.Put(SUBSi(T, T, 16)); A.Bc(C_CS, lLoop);
                A.Bind(lTail);
                for (int bit = 3; bit >= (int)shift; --bit) {
                    const uint32_t lSkip = A.NewLabel();
                    A.Tb(N, (uint32_t)bit, lSkip);
                    const uint32_t sz = (uint32_t)bit;     // 3=X 2=W 1=H 0=B
                    if (movs) A.Put(LdStPost(sz, true, 0, S, 1 << bit));
                    A.Put(LdStPost(sz, false, 0, D, 1 << bit));
                    A.Bind(lSkip);
                }
                if (movs) A.Put(ADD(rS, rS, N));
                A.Put(ADD(rD, rD, N));
                A.Put(MOVZ(rC, 0));
                A.Br(lRepDone);
                A.Bind(lSlow);
                ++g_inlineRepSites;
            }
#endif
            // The bulk REP helper owns ECX/ESI/EDI and STOS also consumes EAX.
            // Pinned guest registers normally live only in w19..w26, so publish the
            // four relevant values before the AAPCS call and reload its results.
            A.Put(STRw(GReg(EAX), X_CPU, OFF_R + EAX * 4));
            A.Put(STRw(GReg(ECX), X_CPU, OFF_R + ECX * 4));
            A.Put(STRw(GReg(ESI), X_CPU, OFF_R + ESI * 4));
            A.Put(STRw(GReg(EDI), X_CPU, OFF_R + EDI * 4));
            A.Put(MOVX(0, X_CPU)); A.Put(MOVZ(1, o.b));
            A.Put(MOVZ(2, (o.flags & HF_OP16) ? 1 : 0));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitRepString);
            Call(X_P1); guardLive = false;
            A.Put(MOV(W_RES, 0));
            A.Put(LDRw(GReg(EAX), X_CPU, OFF_R + EAX * 4));
            A.Put(LDRw(GReg(ECX), X_CPU, OFF_R + ECX * 4));
            A.Put(LDRw(GReg(ESI), X_CPU, OFF_R + ESI * 4));
            A.Put(LDRw(GReg(EDI), X_CPU, OFF_R + EDI * 4));
            const uint32_t lFault = A.NewLabel();
            A.Cbz(W_RES, lFault);
            // v0.90: continue the chain. The successor's checked prologue
            // revalidates code generations (the helper may have written code)
            // and the fault latch; v0.81 returned to the dispatcher here.
            if (lRepDone != ~0u) A.Bind(lRepDone);
            EmitGoto(next);
            A.Bind(lFault);
            // A fault leaves the REP instruction partially progressed, exactly like
            // the interpreter. Do not retire the faulting instruction; Run will
            // observe the shared translated-memory fault before executing again.
            EmitRetireBack(1);
            EmitSetEip(o.eip, W_F0); EmitExit(EX_OK);
            return true;
        }
        case F_GRP3_RM32: {
            const bool byte = (o.flags & HF_BYTE) != 0;
            if (isReg) { if (byte) Reg8Read(W_MEM, o.rm); else A.Put(MOV(W_MEM, GReg(o.rm))); }
            else { uint32_t ea = EmitEA(o); if (byte) EmitLoad8(W_MEM, ea); else EmitLoad32(W_MEM, ea); }
            if (o.b >= 4) {
                A.Put(STRw(GReg(EAX), X_CPU, OFF_R + EAX * 4));
                if (!byte) A.Put(STRw(GReg(EDX), X_CPU, OFF_R + EDX * 4));
            }
            A.Put(MOVX(0, X_CPU)); A.Put(MOVZ(1, o.b)); A.Put(MOV(2, W_MEM));
            void* fn = (o.b >= 6) ? (byte ? (void*)&JitGrp3Div8 : (void*)&JitGrp3Div32)
                                  : (byte ? (void*)&JitGrp3Fast8 : (void*)&JitGrp3Fast32);
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)fn);
            Call(X_P1); guardLive = false;
            A.Put(MOV(W_RES, 0));
            if (o.b >= 4) {
                A.Put(LDRw(GReg(EAX), X_CPU, OFF_R + EAX * 4));
                if (!byte) A.Put(LDRw(GReg(EDX), X_CPU, OFF_R + EDX * 4));
            }
            if (o.b >= 6) {
                const uint32_t lOk = A.NewLabel();
                A.Cbnz(W_RES, lOk);
                EmitSetEip(o.eip, W_F0); EmitRetireBack(nOps - i); EmitExit(EX_DIV);
                A.Bind(lOk);
            } else if (o.b <= 3) {
                if (isReg) { if (byte) Reg8Write(o.rm, W_RES); else A.Put(MOV(GReg(o.rm), W_RES)); }
                else { uint32_t ea = EmitEA(o); EmitStore(ea, W_RES, byte ? 1 : 4, i, true); }
            }
            return true;
        }
        case F_MOVS_ONCE: {
            A.Put(STRw(GReg(ESI), X_CPU, OFF_R + ESI * 4));
            A.Put(STRw(GReg(EDI), X_CPU, OFF_R + EDI * 4));
            A.Put(MOVX(0, X_CPU)); A.Put(MOVZ(1, o.b)); A.Put(MOVZ(2, (o.flags & HF_OP16) ? 1 : 0));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitMovsOnce); Call(X_P1); guardLive = false;
            A.Put(MOV(W_RES, 0));
            A.Put(LDRw(GReg(ESI), X_CPU, OFF_R + ESI * 4));
            A.Put(LDRw(GReg(EDI), X_CPU, OFF_R + EDI * 4));
            const uint32_t lOk = A.NewLabel(); A.Cbnz(W_RES, lOk);
            EmitSetEip(o.eip, W_F0); EmitRetireBack(nOps - i); EmitExit(EX_OK);
            A.Bind(lOk); EmitGoto(next); return true;
        }
        case F_CDQ:
            if (g_r10Optimize) {
                if (o.flags & HF_OP16) {
                    A.Put(SBFX(W_MEM, GReg(EAX), 15, 1));
                    A.Put(BFI(GReg(EDX), W_MEM, 0, 16));
                } else A.Put(SBFX(GReg(EDX), GReg(EAX), 31, 1));
                return true;
            }
            A.Put(MOV(0, GReg(EAX))); A.Put(MOV(1, GReg(EDX))); A.Put(MOVZ(2, (o.flags & HF_OP16) ? 1 : 0));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitCdq); Call(X_P1); guardLive = false;
            A.Put(MOV(GReg(EDX), 0)); return true;
        case F_SHRD_CL: {
            uint32_t ea = 0; const bool mem = !isReg;
            if (mem) { ea = EmitEA(o); if (ea != W_EA) { A.Put(MOV(W_EA, ea)); ea = W_EA; } }
            A.Put(SUBXi(SP_REG, SP_REG, 16)); hostSpill += 16;
            if (mem) A.Put(STRw(ea, SP_REG, 8));
            if (mem) EmitLoad32(W_MEM, ea); else A.Put(MOV(W_MEM, GReg(o.rm)));
            A.Put(MOVX(0, X_CPU)); A.Put(MOV(1, W_MEM)); A.Put(MOV(2, GReg(o.a)));
            A.Put(UXTB(3, GReg(ECX))); A.Put(ADDXi(4, SP_REG, 0));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitShrd32); Call(X_P1); guardLive = false;
            A.Put(MOV(W_MEM, 0)); A.Put(LDRB(W_F1, SP_REG, 0));
            if (mem) A.Put(LDRw(W_EA, SP_REG, 8));
            A.Put(ADDXi(SP_REG, SP_REG, 16)); hostSpill -= 16;
            const uint32_t lSkip = A.NewLabel(); A.Cbz(W_F1, lSkip);
            if (mem) EmitStore(W_EA, W_MEM, 4, i, true); else A.Put(MOV(GReg(o.rm), W_MEM));
            A.Bind(lSkip); return true;
        }
        case F_BT_RM32_R: {
            uint32_t base;
            if (isReg) { base = W_MEM; A.Put(MOV(base, GReg(o.rm))); }
            else { base = EmitEA(o); if (base != W_EA) { A.Put(MOV(W_EA, base)); base = W_EA; } }
            A.Put(MOVX(0, X_CPU)); A.Put(MOV(1, base)); A.Put(MOV(2, GReg(o.a))); A.Put(MOVZ(3, isReg ? 0 : 1));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitBt32); Call(X_P1); guardLive = false;
            if (!isReg) EmitMemoryFaultExit(); return true;
        }
        case F_XCHG_RM8_R8: {
            Reg8Read(W_T1, o.a);
            if (isReg) { Reg8Read(W_T0, o.rm); Reg8Write(o.rm, W_T1); Reg8Write(o.a, W_T0); }
            else {
                uint32_t ea = EmitEA(o); if (ea != W_EA) { A.Put(MOV(W_EA, ea)); ea = W_EA; }
                EmitLoad8(W_T0, ea); EmitStore(ea, W_T1, 1, i, false); Reg8Write(o.a, W_T0);
            }
            EmitGoto(next); return true;
        }
        case F_INCDEC_RM8: {
            if (isReg) Reg8Read(W_MEM, o.rm);
            else { uint32_t ea = EmitEA(o); EmitLoad8(W_MEM, ea); }
            A.Put(MOVX(0, X_CPU)); A.Put(MOV(1, W_MEM)); A.Put(MOVZ(2, o.b != 0));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitIncDec8);
            Call(X_P1); guardLive = false;
            A.Put(MOV(W_RES, 0));
            if (isReg) Reg8Write(o.rm, W_RES);
            else { uint32_t ea = EmitEA(o); EmitStore(ea, W_RES, 1, i, true); }
            return true;
        }
        case F_RDTSC:
            A.Put(MOVX(0, X_CPU));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitRdtsc);
            Call(X_P1); guardLive = false;
            A.Put(LDRw(GReg(EAX), X_CPU, OFF_R + EAX * 4));
            A.Put(LDRw(GReg(EDX), X_CPU, OFF_R + EDX * 4));
            return true;
        case F_PREFETCH:
            // Architecturally only a cache hint. Consuming ModRM in the decoder is all
            // the guest-visible work required; the Switch host needs no corresponding op.
            return true;
        case F_SSE: {
            uint32_t ea = 0;
            const bool mem = !isReg;
            if (mem) ea = EmitEA(o);
            uint32_t done=0;
#if defined(TJ_SWITCH_TRANSLATED)
            if(g_r10Optimize && (!mem || g_fastMemOn) &&
               (o.b==0x28 || o.b==0x29 || o.b==0x58 || o.b==0x59 || o.b==0xc6)) {
                const uint32_t slow=A.NewLabel();done=A.NewLabel();
                PackedSseMemory memory{GuestBase(),GuestSize(),kGuardShift,
                    (uint64_t)(uintptr_t)GuestHostBase(),(uint64_t)(uintptr_t)g_jitGuard};
                if(!EmitPackedSse(A,o.b,o.rm,(uint8_t)o.aux,X_CPU,ea,memory,slow))return false;
                A.Br(done);A.Bind(slow);
            }
#endif
            A.Put(MOVX(0, X_CPU));
            A.Put(MOVZ(1, o.b));
            A.Put(MOVZ(2, o.rm));
            A.Put(mem ? MOV(3, ea) : MOV(3, WZR));
            A.Put(MOVZ(4, o.aux & 0xFF));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&SseExec);
            Call(X_P1);
            guardLive = false;                         // the call clobbered x14
            const uint32_t lFail = A.NewLabel();
            A.Cbnz(0, lFail);                          // non-zero = alignment fault
            AddTail(TK_SSE, false, lFail, 0, o.eip, i, 0, 0);
            if(done)A.Bind(done);
            return true;
        }
        case F_X87: {   // single op; a RUN of them is emitted by EmitX87Batch instead
            uint32_t ea = 0;
            const bool mem = !isReg;
            if (mem) ea = EmitEA(o);
            // The ONLY guest GPR X87Exec touches is EAX, and only for `fnstsw ax`
            // (modrm 0xE0) — both units guard that write with exactly that test. Sync
            // EAX around the call there and nowhere else (§2.2).
            const bool touchesEax = (o.rm == 0xE0);
            if (touchesEax) A.Put(STRw(GReg(EAX), X_CPU, OFF_R));
            A.Put(MOVX(0, X_CPU));
            A.Put(MOVZ(1, o.b));
            A.Put(MOVZ(2, o.rm));
            A.Put(mem ? MOV(3, ea) : MOV(3, WZR));
            A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&X87Exec);
            Call(X_P1);
            guardLive = false;                         // the call clobbered x14
            if (touchesEax) A.Put(LDRw(GReg(EAX), X_CPU, OFF_R));
            const uint32_t lFail = A.NewLabel();
            A.Cbz(0, lFail);
            AddTail(TK_X87, false, lFail, 0, o.eip, i, 0, 0);
            return true;
        }

        // ---- terminators: each ENDS the block ------------------------------------
        case F_JCC: {
            const uint32_t lTaken = A.NewLabel();
            CC nativeCondition=C_AL;
            // v0.90: TEST r8,imm (1-2 mask bits) + JP/JNP: parity straight from the
            // masked byte left in W_RES; PF is not materialized when nothing else reads it.
            if(fuseArr && fuseArr[i] && (o.b==10 || o.b==11) && i){
                const auto& p=ops[i-1];const uint32_t mask=p.aux&0xff;
                if((p.form==F_TEST_RM8_IMM || p.form==F_TEST8_AL_IMM) && mask && __builtin_popcount(mask)<=2){
                    const uint32_t k1=(uint32_t)__builtin_ctz(mask);
                    uint32_t reg=W_RES;
                    if(__builtin_popcount(mask)==2){
                        const uint32_t k2=31u-(uint32_t)__builtin_clz(mask);
                        A.Put(EORlsr(W_F1,W_RES,W_RES,k2-k1));reg=W_F1;
                    }
                    // PF=1 <=> even number of set mask bits <=> the (xor) bit is 0.
                    A.Tb(reg,k1,lTaken,o.b==11);
                    EmitGoto(next);
                    A.Bind(lTaken);EmitGoto(o.aux);return true;
                }
            }
            if(!previousFlagsOmitted && AdjacentNativeCondition(i,o.b,nativeCondition)){
                A.Bc(nativeCondition,lTaken);EmitGoto(next);
                A.Bind(lTaken);EmitGoto(o.aux);return true;
            }
            // Test only the needed materialized guest bits. No NZCV mutation,
            // deferred flag state or dependence on a predecessor block.
            uint32_t branchReg=W_FLAGS,branchBit=0;
            switch (o.b >> 1) {
            case 0: branchBit=11;break; // OF
            case 1: branchBit=0;break;  // CF
            case 2: branchBit=6;break;  // ZF
            case 3: A.Put(ORRlsr(W_F1,W_FLAGS,W_FLAGS,6));branchReg=W_F1;break; // CF|ZF in bit0
            case 4: branchBit=7;break;  // SF
            case 5: branchBit=2;break;  // PF
            case 6: A.Put(EORlsr(W_F1,W_FLAGS,W_FLAGS,4));branchReg=W_F1;branchBit=7;break;
            default:A.Put(EORlsr(W_F1,W_FLAGS,W_FLAGS,4));
                    A.Put(ORR(W_F1,W_F1,W_FLAGS,1));branchReg=W_F1;branchBit=7;break;
            }
            A.Tb(branchReg,branchBit,lTaken,!(o.b&1));
            EmitGoto(next);
            A.Bind(lTaken);
            EmitGoto(o.aux);
            return true;
        }
        case F_JMP:
            EmitGoto(o.aux);
            return true;
        case F_CALL:
            if (KernelFn kf = KernelFor(o.aux)) {
                // v0.90: run the call kernel inline; it commits CALL+routine+RET or
                // changes nothing (w0 = 0) and the original call follows.
                ++g_kernelSites;
                const uint32_t lCall = A.NewLabel();
                SpillGuestGprs(true);
                A.MovImm32(W_F0, next); A.Put(STRw(W_F0, X_CPU, OFF_EIP));
                A.Put(MOVX(0, X_CPU));
                A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)kf); Call(X_P1);
                guardLive = false;
                ReloadGuestGprs(true);
                A.Cbz(0, lCall);
                A.Put(MOV(0, 0));                       // zero-extend the count
                A.Put(ADDXr(X_ACC, X_ACC, 0));          // retire the routine exactly
                EmitGoto(next);
                A.Bind(lCall);
            }
            A.MovImm32(W_MEM, next);
            A.Put(SUBi(GReg(ESP), GReg(ESP), 4));
            EmitStore(GReg(ESP), W_MEM, 4, i, /*sideExit=*/false);   // M1's L_CALL: no STORE_CHK
            EmitGoto(o.aux);
            return true;
        case F_CALL_RM:
            if (isReg) A.Put(MOV(W_RES, GReg(o.rm)));                // read BEFORE the push
            else { uint32_t ea = EmitEA(o); EmitLoad32(W_RES, ea); }
#if defined(TJ_SWITCH_TRANSLATED)
            // Canonical guarded stores preserve w11. Spill the indirect target
            // only in their cold helper tail. Non-fastmem keeps the original
            // unconditional spill, with identical fault/host-stack unwinding.
            if(!g_fastMemOn || !g_r10Optimize){
                A.Put(SUBXi(SP_REG, SP_REG, 16)); hostSpill += 16;
                A.Put(STRw(W_RES, SP_REG, 0));
            }
#endif
            A.MovImm32(W_MEM, next);
            A.Put(SUBi(GReg(ESP), GReg(ESP), 4));
            EmitStore(GReg(ESP), W_MEM, 4, i, /*sideExit=*/false,
                      (g_fastMemOn&&g_r10Optimize)?W_RES:WZR);
#if defined(TJ_SWITCH_TRANSLATED)
            if(!g_fastMemOn || !g_r10Optimize){
                A.Put(LDRw(W_RES, SP_REG, 0));
                A.Put(ADDXi(SP_REG, SP_REG, 16)); hostSpill -= 16;
            }
#endif
            EmitDynamicGoto(W_RES);
            return true;
        case F_JMP_RM:
            if (isReg) A.Put(MOV(W_RES, GReg(o.rm)));
            else { uint32_t ea = EmitEA(o); EmitLoad32(W_RES, ea); }
            EmitDynamicGoto(W_RES);
            return true;
        case F_RET:
        case F_RETN:
            EmitLoad32(W_MEM, GReg(ESP));
            A.Put(ADDi(GReg(ESP), GReg(ESP), 4));
            if (o.form == F_RETN && o.aux)
                A.AddImm32(GReg(ESP), GReg(ESP), (int32_t)o.aux, W_F1);
            EmitDynamicGoto(W_MEM);
            return true;
        default:
            return false;                   // no stencil: the caller declines the block
        }
    }

    #include "jit_x87_inline.inc"
    #include "jit_x87_region.inc"

    // ---- a RUN of consecutive x87 instructions in ONE call (see X87RunN).
    // The descriptors are compile-time constants and live in the block's own DATA area, so
    // the only runtime work before the call is computing the memory operands' addresses.
    // On a refusal the call reports how many completed, and the exit is the SAME EX_X87 the
    // single-op path takes -- with the eip and the retire-back computed from that count,
    // because both are dynamic here. Getting the retire wrong would desync maxSteps and the
    // [eng-mode] STOPPED line, so it is done explicitly rather than approximated.
    bool EmitX87Batch(uint32_t first, uint32_t n) {
        const uint32_t descOff = A.PutData(ops[first].eip) * 4;
        A.PutData((uint32_t)ops[first].b | ((uint32_t)ops[first].rm << 8) |
                  (((ops[first].flags & HF_ISREG) ? 0u : 1u) << 16) |
                  ((uint32_t)X87PreparedKind(ops[first].b,ops[first].rm)<<24));
        for (uint32_t j = 1; j < n; ++j) {
            A.PutData(ops[first + j].eip);
            A.PutData((uint32_t)ops[first + j].b | ((uint32_t)ops[first + j].rm << 8) |
                      (((ops[first + j].flags & HF_ISREG) ? 0u : 1u) << 16) |
                      ((uint32_t)X87PreparedKind(ops[first+j].b,ops[first+j].rm)<<24));
        }
        // ⚠ EAX. The single-op stencil's comment says it: the ONLY guest GPR the unit touches
        // is EAX, and only for `fnstsw ax` (modrm E0) -- which is ~19% of the x87 stream, so
        // a batch containing one is the common case, not the corner. The unit writes EAX in
        // CpuState while the pinned w19 still holds the stale value; without this sync the
        // det log diverges within a couple of thousand frames (it did).
        bool touchesEax = false;
        for (uint32_t j = 0; j < n; ++j) if (ops[first + j].rm == 0xE0) touchesEax = true;
        const uint32_t frame = ((4 * n + 4) + 15) & ~15u;
        A.Put(SUBXi(SP_REG, SP_REG, frame));
        if (touchesEax) A.Put(STRw(GReg(EAX), X_CPU, OFF_R));
        for (uint32_t j = 0; j < n; ++j) {
            const JitOp& oj = ops[first + j];
            if (oj.flags & HF_ISREG) continue;          // no memory operand: slot unused
            uint32_t ea = EmitEA(oj);
            A.Put(STRw(ea, SP_REG, 4 * j));
        }
        A.Put(MOVX(0, X_CPU));
        A.LdLitX(1, descOff, /*self=*/true);
        A.Put(MOVZ(2, n));
        A.Put(ADDXi(3, SP_REG, 0));                     // &eas[0]
        A.Put(ADDXi(4, SP_REG, 4 * n));                 // &failEip
        A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitX87FallbackRunN);
        Call(X_P1);
        guardLive = false;                              // the call clobbered x14
        // Reload BEFORE the branch: the failure path exits, and the exit thunk writes the
        // pinned registers back to CpuState -- a stale w19 there would undo the unit's write.
        if (touchesEax) A.Put(LDRw(GReg(EAX), X_CPU, OFF_R));
        const uint32_t lOk = A.NewLabel();
        A.Put(CMPi(0, n));
        A.Bc(C_EQ, lOk);                                // all n completed
        A.Put(LDRw(W_F0, SP_REG, 4 * n));               // the refusing instruction's eip
        A.MovImm32(W_F1, nOps - first);                 // ops from here to the block end...
        A.Put(SUB(W_F1, W_F1, 0));                      // ...minus the completed count (w0)
        A.Put(ADDXi(SP_REG, SP_REG, frame));
        A.Put(STRw(W_F0, X_CPU, OFF_EIP));
        A.Put(SUBXr(X_ACC, X_ACC, W_F1));
        EmitExit(EX_X87);
        A.Bind(lOk);
        A.Put(ADDXi(SP_REG, SP_REG, frame));
        return true;
    }

    void EmitTails() {
        Cat _c(*this, EC_TAIL);
        for (uint32_t t = 0; t < nTail; ++t) {
            const Tail& T = tail[t];
            checkedRange=T.rangeProof;
            A.Bind(T.lIn);
            if (T.kind == TK_MSTORE) {
                // w16 = canonical address (set immediately before the branch here).
                const uint32_t slowStore = A.NewLabel();
                A.LdLitX(X_GUARD, (uint64_t)(uintptr_t)g_jitGuard);
                A.Put(LSRi(W_F0, X_P0, kGuardShift)); A.Put(LDRBreg(W_F0, X_GUARD, W_F0));
                if (T.c > 1) {
                    A.Put(ADDi(W_F1, X_P0, T.c - 1)); A.Put(LSRi(W_F1, W_F1, kGuardShift));
                    A.Put(LDRBreg(W_F1, X_GUARD, W_F1)); A.Put(ORR(W_F0, W_F0, W_F1));
                }
                A.Cbnz(W_F0, slowStore);
                A.Put(LdStReg(T.c==4?2:T.c==2?1:0,0,T.b,X_MEM,X_P0,2,false));
                A.Br(T.lBack);
                A.Bind(slowStore);
            }
            if (T.kind == TK_STORE || T.kind == TK_MSTORE) {
                // ea in {w9, w19..w26}, val in {w10, w11, w19..w26} — never w0/w1, so the
                // argument moves cannot clobber each other.
                hostSpill=T.spill;
                // v0.90: inside an x87 region the helper would clobber the resident
                // stack. Publish the exact state as of this op first; continue at the
                // next op through the dispatcher instead of the (stale) hot path.
                if(T.region>=0) RegionPublish(regionSnaps[T.region],T.regionEmpty,false);
                if(T.preserve!=WZR) SaveCallerEA(T.preserve);
                A.Put(MOV(0, T.a));
                A.Put(MOV(1, T.b));
                A.Put(MOVZ(2, T.c));
                A.LdLitX(3, genDataOff, /*self=*/true);
                A.LdLitX(X_P1, (uint64_t)(uintptr_t)(void*)&JitStoreSlow);
                Call(X_P1);
                if(T.preserve!=WZR) RestoreCallerEA(T.preserve);
#if defined(TJ_SWITCH_TRANSLATED)
                currentInsn=T.d; hostSpill=T.spill;
                if(!T.sideExit) EmitMemoryFaultExit();
#endif
                if (T.region>=0) {
                    ++g_regionStoreTails;
                    EmitSetEip(ops[T.d + 1].eip, W_F0);
                    EmitRetireBack(nOps - (T.d + 1));
                    EmitExit(EX_OK);
                    continue;
                }
                if (T.sideExit) {
                    const uint32_t lNo = A.NewLabel();
                    A.Cbz(0, lNo);
                    EmitSetEip(ops[T.d + 1].eip, W_F0);     // §1.3.2: resume AFTER the store
                    EmitRetireBack(nOps - (T.d + 1));
                    EmitExit(EX_OK);
                    A.Bind(lNo);
                }
                A.LdLitX(X_GUARD, (uint64_t)(uintptr_t)g_jitGuard);   // the call clobbered it
                A.Br(T.lBack);
            } else if (T.kind == TK_LOAD_RUN) {
                // EmitOp may append ordinary load-fault tails; the fixed array
                // remains stable and the outer loop emits those afterwards.
                hostSpill=T.spill;
                for(uint32_t k=0;k<T.b;++k) EmitOp(T.a+k);
                A.Br(T.lBack);
            } else if (T.kind == TK_REGION_EXIT) {
                // An x87 op inside a region refused: publish the state before it,
                // run it through the original single-op helper, leave at the next op.
                hostSpill=T.spill;
                RegionPublish(regionSnaps[T.b],T.c,true);
                A.LdLitX(X_P0,(uint64_t)(uintptr_t)&g_regionExitsRun);
                A.Put(LDRx(X_P1,X_P0,0));A.Put(ADDXi(X_P1,X_P1,1));A.Put(STRx(X_P1,X_P0,0));
                if(!EmitOp(T.a))A.Fail(Asm::BAD_TAILS);
                EmitSetEip(ops[T.a + 1].eip, W_F0);
                EmitRetireBack(nOps - (T.a + 1));
                EmitExit(EX_OK);
            } else if (T.kind == TK_REGION_ALT) {
                // Entry refusal: the original per-op path for the whole region,
                // with the guest/FPU state untouched by the region so far.
                hostSpill=T.spill;
                A.LdLitX(X_P0,(uint64_t)(uintptr_t)&g_regionAltsRun);
                A.Put(LDRx(X_P1,X_P0,0));A.Put(ADDXi(X_P1,X_P1,1));A.Put(STRx(X_P1,X_P0,0));
                const uint32_t end=T.a+T.b;
                for(uint32_t i=T.a;i<end;){
                    if(ops[i].form==F_X87){
                        uint32_t m=1;bool axChanged=ops[i].b==0xDF && ops[i].rm==0xE0;
                        while(i+m<end && ops[i+m].form==F_X87){
                            const JitOp& nx=ops[i+m];
                            if(axChanged && !(nx.flags&HF_ISREG) && (nx.base==EAX || nx.idx==EAX))break;
                            axChanged|=nx.b==0xDF && nx.rm==0xE0;++m;
                        }
                        if(m>1){if(!EmitX87Batch(i,m))A.Fail(Asm::BAD_TAILS);}
                        else if(!EmitOp(i))A.Fail(Asm::BAD_TAILS);
                        i+=m;continue;
                    }
                    if(!EmitOp(i,deadArr?deadArr[i]:false))A.Fail(Asm::BAD_TAILS);
                    ++i;
                }
                A.Br(T.lBack);
            } else if (T.kind == TK_X87_BATCH) {
                // The original batch prepares its own addresses and preserves
                // partial failure/retirement semantics. It starts with the
                // same guest registers and stack as at its guarded island.
                hostSpill=T.spill;
                if(!EmitX87Batch(T.a,T.b))A.Fail(Asm::BAD_TAILS);
                A.Br(T.lBack);
            } else if (T.kind == TK_LOAD) {
#if defined(TJ_SWITCH_TRANSLATED)
                currentInsn=T.d; hostSpill=T.spill;
                // A memory RMW keeps its EA across the helper; ordinary canonical
                // RAM never touches the host stack. Guest GPRs are callee-saved.
                const bool preserveEa = T.b < 19 && T.b != T.a;
                if(preserveEa) SaveCallerEA(T.b);
                A.Put(MOV(0,T.b));
                const unsigned size=T.c&0xFFu;
                const bool sign=(T.c&0x100u)!=0;
                void* fn=size==4?(void*)&JitLoad32T:size==2?
                    (sign?(void*)&JitLoadS16T:(void*)&JitLoad16T):
                    (sign?(void*)&JitLoadS8T:(void*)&JitLoad8T);
                A.LdLitX(X_P1,(uint64_t)(uintptr_t)fn); Call(X_P1);
                if(T.a!=0) A.Put(MOV(T.a,0));
                if(preserveEa) RestoreCallerEA(T.b);
                EmitMemoryFaultExit();
                A.LdLitX(X_GUARD,(uint64_t)(uintptr_t)g_jitGuard);
                A.Br(T.lBack);
#endif
            } else if (T.kind == TK_SSE) {
                // Alignment fault: leave with eip AT the instruction and nothing written, so
                // the interpreter re-runs it and raises the fault with its own exact code.
                // Compile refuses to start a block here, so this cannot spin.
                EmitSetEip(T.a, W_F0);
                EmitRetireBack(nOps - T.b);
                EmitExit(EX_OK);
            } else {                                        // TK_X87: the unit refused
                EmitSetEip(T.a, W_F0);
                EmitRetireBack(nOps - T.b);
                EmitExit(EX_X87);
            }
        }
        checkedRange=false;
    }
};


// ------------------------------------------------------------------ TJ_ENG_JIT_SELFTEST
// The det battery proves the emitted code against the interpreter over whatever the GAME
// executes. This proves the part the game might not reach: for every ALU index, every
// carry-in, and a corpus of operands chosen to sit on the edges (sign flips, carries,
// nibble carries for AF, parity boundaries), run the EMITTED stencil and the
// INTERPRETER's own AluOp on identical state and compare the result and all six
// materialized flags bit for bit. Register forms only — the flag logic lives there;
// memory forms differ only in where the operand comes from, and the det legs cover that.
//
// This is a MINIATURE of the project's standing method: same inputs, two mechanisms, zero
// diffs — and it runs on the device as well as under qemu.
bool EmitBlockCode(const Block& b, const JitOp* ops, void** outCode, void** outBody);

int SelfTestRun(const JitOp* ops, uint32_t nOps, CpuState& s) {
    Block b{};
    b.entry = 0x1000; b.nOps = (uint16_t)nOps; b.nPages = 0;   // no gen list: no prologue check
    void* code = nullptr; void* body = nullptr;
    if (!EmitBlockCode(b, ops, &code, &body)) return -1;
    return ((EnterFn)g_enterThunk)(&s, body, -1000);
}

bool JitSelfTest() {
    static const uint32_t kVals[] = {
        0u, 1u, 2u, 7u, 8u, 0x0Fu, 0x10u, 0x7Fu, 0x80u, 0xFFu, 0x100u, 0x7FFFu, 0x8000u,
        0xFFFFu, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu, 0xFFFFFFF0u, 0x0000FFF0u,
        0x12345678u, 0xA5A5A5A5u, 0x5A5A5A5Au, 0xDEADBEEFu, 0x0000000Fu,
    };
    constexpr uint32_t kN = sizeof(kVals) / sizeof(kVals[0]);
    // A junk EFLAGS background: the merge must PRESERVE every bit outside the six.
    const uint32_t kBg[2] = { 0x00000202u, 0x000006D7u };
    uint64_t cases = 0, bad = 0;

    JitOp ops[2];
    memset(ops, 0, sizeof ops);
    ops[1].form = kFormEnd; ops[1].eip = 0x2000; ops[1].base = ops[1].idx = -1;
    ops[0].eip = 0x1000; ops[0].base = ops[0].idx = -1;

    auto Report = [&](const char* what, int alu, uint32_t a, uint32_t bb, uint32_t inFl,
                      const CpuState& got, const CpuState& want) {
        if (bad < 12)
            printf("[jit] SELFTEST MISMATCH %s op=%d a=%08X b=%08X inFl=%08X -> "
                   "res %08X/%08X eflags %08X/%08X\n", what, alu, a, bb, inFl,
                   got.r[EAX], want.r[EAX], got.eflags, want.eflags);
        ++bad;
    };

    // ---- the eight ALU indices, as `alu eax, ecx` (mod==3)
    for (int alu = 0; alu < 8; ++alu) {
        ops[0].form = F_ALU_R_RM32; ops[0].a = EAX; ops[0].rm = ECX;
        ops[0].b = (uint8_t)alu; ops[0].flags = HF_ISREG;
        for (uint32_t i = 0; i < kN; ++i)
            for (uint32_t j = 0; j < kN; ++j)
                for (int cf = 0; cf < 2; ++cf) {
                    CpuState g{}, w{};
                    g.r[EAX] = w.r[EAX] = kVals[i];
                    g.r[ECX] = w.r[ECX] = kVals[j];
                    g.r[ESP] = w.r[ESP] = 0x40000000u;
                    g.eflags = w.eflags = kBg[cf] | (cf ? F_CF : 0);
                    if (SelfTestRun(ops, 1, g) < 0) { printf("[jit] SELFTEST: emit failed\n"); return false; }
                    uint32_t r = AluOp(w, alu, w.r[EAX], w.r[ECX], 32);
                    if (alu != 7) w.r[EAX] = r;
                    ++cases;
                    if (g.r[EAX] != w.r[EAX] || g.eflags != w.eflags)
                        Report("alu", alu, kVals[i], kVals[j], kBg[cf] | (cf ? F_CF : 0), g, w);
                }
    }
    // ---- inc / dec (CF preserved)
    for (int d = 0; d < 2; ++d) {
        ops[0].form = d ? F_DEC_R : F_INC_R; ops[0].a = EAX; ops[0].flags = 0;
        for (uint32_t i = 0; i < kN; ++i)
            for (int cf = 0; cf < 2; ++cf) {
                CpuState g{}, w{};
                g.r[EAX] = w.r[EAX] = kVals[i];
                g.r[ESP] = w.r[ESP] = 0x40000000u;
                g.eflags = w.eflags = kBg[cf] | (cf ? F_CF : 0);
                if (SelfTestRun(ops, 1, g) < 0) return false;
                uint32_t keep = w.eflags & F_CF;
                w.r[EAX] = d ? FlagsSub(w, w.r[EAX], 1, 0, 32) : FlagsAdd(w, w.r[EAX], 1, 0, 32);
                w.eflags = (w.eflags & ~F_CF) | keep;
                ++cases;
                if (g.r[EAX] != w.r[EAX] || g.eflags != w.eflags)
                    Report(d ? "dec" : "inc", -1, kVals[i], 1, kBg[cf], g, w);
            }
    }
    // ---- test eax, ecx (no writeback)
    ops[0].form = F_TEST_RM32_R; ops[0].a = ECX; ops[0].rm = EAX; ops[0].flags = HF_ISREG;
    for (uint32_t i = 0; i < kN; ++i)
        for (uint32_t j = 0; j < kN; ++j) {
            CpuState g{}, w{};
            g.r[EAX] = w.r[EAX] = kVals[i];
            g.r[ECX] = w.r[ECX] = kVals[j];
            g.r[ESP] = w.r[ESP] = 0x40000000u;
            g.eflags = w.eflags = kBg[0];
            if (SelfTestRun(ops, 1, g) < 0) return false;
            FlagsLogic(w, w.r[EAX] & w.r[ECX], 32);
            ++cases;
            if (g.r[EAX] != w.r[EAX] || g.eflags != w.eflags)
                Report("test", -1, kVals[i], kVals[j], kBg[0], g, w);
        }
    // ---- the 8-bit ALU grid, every operation including adc/sbb, against AluOp(...,8).
    // This is the corpus that matters most in this file: byte flags are derived by hand
    // (CF from bit 8 of a 32-bit sum, SF from bit 7, OF from a sign-agreement test) rather
    // than read out of NZCV, so an off-by-one bit position would be invisible everywhere
    // except here and in a det log days later.
    {
        for (int alu = 0; alu < 8; ++alu) {
            ops[0].form = F_ALU8_R_RM8; ops[0].b = (uint8_t)alu;
            ops[0].a = 1 /*CL*/; ops[0].rm = 4 /*AH*/; ops[0].flags = HF_ISREG; ops[0].aux = 0;
            for (uint32_t i = 0; i < kN; ++i)
                for (uint32_t j = 0; j < kN; ++j)
                    for (uint32_t cf = 0; cf < 2; ++cf) {
                        CpuState g{}, w{};
                        g.r[EAX] = w.r[EAX] = kVals[i];
                        g.r[ECX] = w.r[ECX] = kVals[j];
                        g.r[ESP] = w.r[ESP] = 0x40000000u;
                        g.eflags = w.eflags = kBg[cf] | (cf ? F_CF : 0);
                        if (SelfTestRun(ops, 1, g) < 0) return false;
                        uint32_t res = AluOp(w, alu, *Reg8(w, 1), *Reg8(w, 4), 8);
                        if (alu != 7) *Reg8(w, 1) = (uint8_t)res;
                        ++cases;
                        if (g.r[EAX] != w.r[EAX] || g.r[ECX] != w.r[ECX] || g.eflags != w.eflags)
                            Report("alu8 r,rm", alu, kVals[i], kVals[j], w.eflags, g, w);
                    }
            // and the al,imm8 encoding, which writes back through a different path
            ops[0].form = F_ALU8_AL_IMM; ops[0].flags = 0;
            for (uint32_t i = 0; i < kN; ++i)
                for (uint32_t j = 0; j < kN; ++j) {
                    ops[0].aux = kVals[j] & 0xFF;
                    CpuState g{}, w{};
                    g.r[EAX] = w.r[EAX] = kVals[i];
                    g.r[ESP] = w.r[ESP] = 0x40000000u;
                    g.eflags = w.eflags = kBg[j & 1] | ((j & 1) ? F_CF : 0);
                    if (SelfTestRun(ops, 1, g) < 0) return false;
                    uint32_t res = AluOp(w, alu, w.r[EAX] & 0xFF, ops[0].aux, 8);
                    if (alu != 7) w.r[EAX] = (w.r[EAX] & 0xFFFFFF00u) | (res & 0xFF);
                    ++cases;
                    if (g.r[EAX] != w.r[EAX] || g.eflags != w.eflags)
                        Report("alu8 al,imm", alu, kVals[i], ops[0].aux, w.eflags, g, w);
                }
        }
    }
    // ---- byte TEST: 84 (reg,reg), F6 /0 (reg,imm8) and A8 (al,imm8), against the
    // interpreter's own FlagsLogic(res, 8). The byte forms have their own flag writer
    // (ZF/PF from the low byte, SF from bit 7, CF/OF/AF cleared), so they need their own
    // corpus rather than riding on the 32-bit one: a stencil that read SF from bit 31 or
    // parity from the wrong byte would pass every 32-bit case and be wrong here.
    {
        // both halves of each byte-register pair, so AH/CH/DH/BH addressing is covered too
        static const int kR8[] = { 0 /*AL*/, 1 /*CL*/, 4 /*AH*/, 5 /*CH*/ };
        for (int ra = 0; ra < 4; ++ra)
            for (int rb = 0; rb < 4; ++rb) {
                ops[0].form = F_TEST_RM8_R; ops[0].a = (uint8_t)kR8[ra];
                ops[0].rm = (uint8_t)kR8[rb]; ops[0].flags = HF_ISREG; ops[0].aux = 0;
                for (uint32_t i = 0; i < kN; ++i)
                    for (uint32_t cf = 0; cf < 2; ++cf) {
                        CpuState g{}, w{};
                        g.r[EAX] = w.r[EAX] = kVals[i];
                        g.r[ECX] = w.r[ECX] = kVals[(i * 7 + 3) % kN];
                        g.r[ESP] = w.r[ESP] = 0x40000000u;
                        g.eflags = w.eflags = kBg[cf];
                        if (SelfTestRun(ops, 1, g) < 0) return false;
                        uint8_t va = *Reg8(w, kR8[ra]), vb = *Reg8(w, kR8[rb]);
                        FlagsLogic(w, (uint32_t)(vb & va), 8);
                        ++cases;
                        if (g.r[EAX] != w.r[EAX] || g.r[ECX] != w.r[ECX] || g.eflags != w.eflags)
                            Report("test8 r,r", -1, va, vb, kBg[cf], g, w);
                    }
            }
        for (uint32_t i = 0; i < kN; ++i)
            for (uint32_t j = 0; j < kN; ++j) {
                uint8_t imm = (uint8_t)kVals[j];
                // F6 /0 on CL
                ops[0].form = F_TEST_RM8_IMM; ops[0].a = 0; ops[0].rm = 1 /*CL*/;
                ops[0].flags = HF_ISREG; ops[0].aux = imm;
                CpuState g{}, w{};
                g.r[ECX] = w.r[ECX] = kVals[i];
                g.r[ESP] = w.r[ESP] = 0x40000000u;
                g.eflags = w.eflags = kBg[j & 1];
                if (SelfTestRun(ops, 1, g) < 0) return false;
                FlagsLogic(w, (uint32_t)((uint8_t)w.r[ECX] & imm), 8);
                ++cases;
                if (g.r[ECX] != w.r[ECX] || g.eflags != w.eflags)
                    Report("test8 rm,imm", -1, kVals[i], imm, kBg[j & 1], g, w);
                // A8 on AL
                ops[0].form = F_TEST8_AL_IMM; ops[0].flags = 0; ops[0].aux = imm;
                CpuState g2{}, w2{};
                g2.r[EAX] = w2.r[EAX] = kVals[i];
                g2.r[ESP] = w2.r[ESP] = 0x40000000u;
                g2.eflags = w2.eflags = kBg[j & 1];
                if (SelfTestRun(ops, 1, g2) < 0) return false;
                FlagsLogic(w2, (w2.r[EAX] & 0xFFu) & imm, 8);
                ++cases;
                if (g2.r[EAX] != w2.r[EAX] || g2.eflags != w2.eflags)
                    Report("test8 al,imm", -1, kVals[i], imm, kBg[j & 1], g2, w2);
            }
    }
    // ---- every jcc condition against Cond(), over a flag corpus that hits each bit pair
    {
        ops[0].form = F_JCC; ops[0].aux = 0x00001234u; ops[0].flags = 0;
        ops[1].eip = 0x00005678u;
        for (int c = 0; c < 16; ++c) {
            ops[0].b = (uint8_t)c;
            for (uint32_t f = 0; f < 4096; ++f) {
                // spread the 12 bits of the corpus over CF PF AF ZF SF OF + junk
                uint32_t fl = ((f & 1) ? F_CF : 0) | ((f & 2) ? F_PF : 0) |
                              ((f & 4) ? F_AF : 0) | ((f & 8) ? F_ZF : 0) |
                              ((f & 16) ? F_SF : 0) | ((f & 32) ? F_OF : 0) |
                              ((f >> 6) << 12);
                CpuState g{}, w{};
                g.eflags = w.eflags = fl;
                g.r[ESP] = w.r[ESP] = 0x40000000u;
                if (SelfTestRun(ops, 1, g) < 0) return false;
                uint32_t want = Cond(w, c) ? 0x1234u : 0x5678u;
                ++cases;
                if (g.eip != want) {
                    if (bad < 12)
                        printf("[jit] SELFTEST MISMATCH jcc cc=%d eflags=%08X -> %08X want %08X\n",
                               c, fl, g.eip, want);
                    ++bad;
                }
            }
        }
        ops[1].eip = 0x2000;
    }
    printf("[jit] SELFTEST: %llu cases, %llu mismatches -- %s\n",
           (unsigned long long)cases, (unsigned long long)bad, bad ? "FAIL" : "PASS");
    fflush(stdout);
    return bad == 0;
}

BlockEmit g_be;                     // one instance; ~40 KB, reused for every compile

// Emit one block. Returns true with *outCode = the PROLOGUE (link target) and
// *outBody = the post-revalidation entry the dispatcher jumps to; false leaves the block
// on M1's threaded executor, which stays the fallback for anything M2 declines.
uint64_t g_deadFlags = 0;

// ------------------------------------------------------------------ v0.90 flag liveness
// Per-flag (CF PF AF ZF SF OF) backward liveness over the block, with block-exit
// live-out derived from the actual successor code. Each op then materializes only the
// flags some later reader can observe. Two documented ABI assumptions: flags are dead
// on entry to a CALL target and after a RET (compiled C/C++ and the XDK libraries
// never consume flags across a call boundary). Unknown forms read every flag.
constexpr uint32_t FL_CF=1u, FL_PF=4u, FL_AF=16u, FL_ZF=64u, FL_SF=128u, FL_OF=2048u, FL_ALL=0x8D5u;
bool g_flagLiveness = true;
uint64_t g_flagBitsSaved = 0;
struct FlagFx { uint32_t reads, kills, writes; bool known; };
inline uint32_t CondFlagReads(uint32_t cc) {
    static const uint32_t t[8]={FL_OF,FL_CF,FL_ZF,FL_CF|FL_ZF,FL_SF,FL_PF,FL_SF|FL_OF,FL_ZF|FL_SF|FL_OF};
    return t[(cc>>1)&7];
}
FlagFx FlagEffects(uint8_t form, uint8_t b, uint8_t rm, uint32_t aux, uint8_t hf) {
    FlagFx f{0,0,0,true};
    const bool byte=(hf&HF_BYTE)!=0;
    switch (form) {
    case F_ALU_R_RM32: case F_ALU_RM32_R: case F_ALU_RM32_IMM: case F_ALU_EAX_IMM:
    case F_ALU8_RM8_R: case F_ALU8_R_RM8: case F_ALU8_AL_IMM: case F_ALU8_RM8_IMM:
        f.reads=(b==2||b==3)?FL_CF:0; f.kills=f.writes=FL_ALL; break;
    case F_TEST_RM32_R: case F_TEST_RM32_IMM: case F_TEST_RM8_R: case F_TEST_RM8_IMM: case F_TEST8_AL_IMM:
        f.kills=f.writes=FL_ALL; break;
    case F_INC_R: case F_DEC_R: case F_INCDEC_RM32: case F_INCDEC_RM8:
        f.kills=f.writes=FL_ALL&~FL_CF; break;
    case F_JCC: case F_SETCC_RM8:
        f.reads=CondFlagReads(b); break;
    case F_SHIFT32_IMM: case F_SHIFT32_CL: {
        const bool cl=form==F_SHIFT32_CL;
        const int bits=byte?8:((hf&HF_OP16)?16:32);
        uint32_t w=0;
        if (b==0||b==1) w=FL_CF|FL_OF;
        else if (b==2) { f.reads=FL_CF; w=FL_CF|FL_OF; }
        else if (b==3) { f.reads=FL_CF; w=FL_CF|FL_OF; }
        else w=FL_ALL;
        if (cl) { f.writes=w; f.kills=0; if(b==2||b==3) f.reads=FL_ALL; break; }
        const uint32_t count=aux&31u;
        if (!count) break;                                     // no effect at all
        if ((b==2||b==3) && count%(uint32_t)(bits+1)==0) break; // rcl/rcr no-op
        if (b==3 && count!=1) w=FL_CF;                          // rcr keeps OF unless count==1
        f.writes=f.kills=w; break; }
    case F_IMUL_R_RM_IMM: case F_IMUL_R_RM:
        f.kills=f.writes=FL_CF|FL_OF; break;
    case F_GRP3_RM32:
        if (b==0||b==1||b==3) f.kills=f.writes=FL_ALL;
        else if (b==4||b==5) f.kills=f.writes=FL_CF|FL_OF;
        break;                                                  // not/div/idiv: none
    case F_BT_RM32_R: f.kills=f.writes=FL_CF; break;
    case F_SHRD_CL: f.writes=FL_CF|FL_OF|FL_ZF|FL_SF|FL_PF; f.kills=0; break;
    case F_REP_CMPS: f.writes=FL_ALL; f.kills=0; break;
    case F_X87:
        // FCMOVcc (DA/DB C0..DF) and F(U)COMI(P) (DB/DF E8..F7) observe or replace
        // EFLAGS; treat them conservatively. v0.90: FNSTSW AX (DF E0), FUCOMPP (DA E9)
        // and FNCLEX/FNINIT (DB E0..E7) do not touch EFLAGS. v0.81 classified FNSTSW AX
        // as reading every flag, which kept all flags live ahead of each FP compare.
        if (rm>=0xC0 && (((b==0xDA||b==0xDB) && rm<0xE0) || ((b==0xDB||b==0xDF) && rm>=0xE8 && rm<0xF8)))
            { f.reads=FL_ALL; f.writes=FL_ALL; f.kills=0; }
        break;
    case F_SSE:
        if (b==0x2E||b==0x2F) { f.reads=0; f.writes=f.kills=FL_ALL; }
        break;
    case F_MOV_R_RM32: case F_MOV_RM32_R: case F_MOV_R8_RM8: case F_MOV_RM8_R8:
    case F_MOV_R_IMM32: case F_MOV_RM32_IMM: case F_MOV_R8_IMM: case F_MOV_RM8_IMM:
    case F_LEA: case F_MOVZX8: case F_MOVZX16: case F_MOVSX8: case F_MOVSX16:
    case F_PUSH_R: case F_POP_R: case F_PUSH_IMM: case F_PUSH_RM32: case F_LEAVE: case F_NOP:
    case F_PREFETCH: case F_RDTSC: case F_CDQ: case F_MOVS_ONCE: case F_REP_MOVS: case F_REP_STOS:
    case F_XCHG_RM8_R8:
    case F_JMP: case F_JMP_RM: case F_CALL: case F_CALL_RM: case F_RET: case F_RETN:
        break;
    default: f.reads=FL_ALL; f.known=false; break;
    }
    return f;
}
// Flags live on entry to guest code at `eip`. Decodes through the shared hot-form
// cache; anything it cannot classify reads everything.
uint32_t FlagLiveIn(uint32_t eip, int depth) {
    uint32_t live=0, written=0;
    for (int steps=0; steps<48; ++steps) {
        if (eip < g_execLo || eip >= g_execHi) return live | (FL_ALL & ~written);
        const uint32_t off=eip-g_smcLo; if (off>=g_smcSpan) return live | (FL_ALL & ~written);
        HotDec& e=g_hotTab[HotHash(eip)];
        if (!HotFresh(e,eip)) TryCacheSite(eip);
        if (!HotFresh(e,eip) || e.form==F_NONE) return live | (FL_ALL & ~written);
        const FlagFx fx=FlagEffects(e.form,e.b,e.rm,e.aux,e.flags);
        live |= fx.reads & ~written;
        written |= fx.kills;
        if ((written & FL_ALL) == FL_ALL) return live;
        switch (e.form) {
        case F_CALL: case F_CALL_RM: case F_RET: case F_RETN: return live;
        case F_JMP_RM: return live | (FL_ALL & ~written);
        case F_JMP:
            if (depth<=0) return live | (FL_ALL & ~written);
            return live | (FlagLiveIn(e.aux, depth-1) & ~written);
        case F_JCC:
            if (depth<=0) return live | (FL_ALL & ~written);
            live |= FlagLiveIn(e.aux, depth-1) & ~written;
            break;                                              // continue on the fall-through
        default: break;
        }
        eip=e.next;
    }
    return live | (FL_ALL & ~written);
}
uint32_t BlockFlagLiveOut(const JitOp* ops, uint32_t n) {
    const JitOp& last=ops[n-1];
    switch (last.form) {
    case F_CALL: case F_CALL_RM: case F_RET: case F_RETN: return 0;
    case F_JMP_RM: return FL_ALL;
    case F_JMP: return FlagLiveIn(last.aux, 3);
    case F_JCC: return FlagLiveIn(last.aux, 3) | FlagLiveIn(ops[n].eip, 3);
    case F_REP_MOVS: case F_REP_CMPS: case F_REP_STOS: case F_MOVS_ONCE: case F_XCHG_RM8_R8:
        return FlagLiveIn(ops[n].eip, 3);                   // terminators that fall through
    default: return FlagLiveIn(ops[n].eip, 3);              // cap / declined successor
    }
}
// v0.90: can JCC `cc` branch on its adjacent producer `p` without the producer
// materializing the condition flags into guest EFLAGS? Mirrors
// BlockEmit::AdjacentNativeCondition plus the byte-TEST parity stencil.
static bool FusableJcc(const JitOp& p, uint8_t cc) {
    if (!g_r10Optimize) return false;
    if (!(p.flags&(HF_OP16|HF_BYTE))) {
        bool wide=false;
        switch (p.form) {
        case F_ALU_EAX_IMM: case F_INC_R: case F_DEC_R: wide=true; break;
        case F_ALU_R_RM32: case F_ALU_RM32_R: case F_ALU_RM32_IMM:
        case F_TEST_RM32_R: case F_TEST_RM32_IMM:
            wide=(p.flags&HF_ISREG)!=0; break;
        default: break;
        }
        // ADC/SBB keep their full flag path.
        if (wide && (p.form==F_ALU_R_RM32||p.form==F_ALU_RM32_R||p.form==F_ALU_RM32_IMM||p.form==F_ALU_EAX_IMM) &&
            (p.b==2||p.b==3)) wide=false;
        if (wide) {
            switch (cc) { case 0: case 1: case 4: case 5: case 8: case 9: case 12: case 13: case 14: case 15: return true;
            default: return false; }
        }
    }
    const uint32_t mask=p.aux&0xff;
    const bool byteTest=(p.form==F_TEST_RM8_IMM && (p.flags&HF_ISREG) && mask) ||
                        (p.form==F_TEST8_AL_IMM && mask);
    if (byteTest && (cc==4 || cc==5)) return true;
    if (byteTest && (cc==10 || cc==11) && __builtin_popcount(mask)<=2) return true;
    return false;
}
void FindFlagNeeds(const JitOp* ops, uint32_t n, uint32_t* need, bool* fuse=nullptr) {
    uint32_t live=BlockFlagLiveOut(ops,n);
    uint32_t liveAfterJcc=0; bool fuseNext=false;
    for (uint32_t i=n; i-- > 0;) {
        const JitOp& o=ops[i];
        const FlagFx fx=FlagEffects(o.form,o.b,o.rm,o.aux,o.flags);
        if (fuse) fuse[i]=false;
        if (fuseNext) {
            // Producer of a fused JCC: only flags observed after the branch are kept.
            need[i]=fx.writes & liveAfterJcc;
            fuse[i]=true; fuse[i+1]=true; fuseNext=false;
        } else need[i]=fx.writes & live;
        if (fuse && o.form==F_JCC && i>0 && FusableJcc(ops[i-1],o.b) &&
            (FlagEffects(ops[i-1].form,ops[i-1].b,ops[i-1].rm,ops[i-1].aux,ops[i-1].flags).kills & CondFlagReads(o.b))==CondFlagReads(o.b)) {
            liveAfterJcc=live; fuseNext=true;
        }
        live=(live & ~fx.kills) | fx.reads;
    }
}

void FindDeadFlags(const JitOp* ops, uint32_t n, bool* dead) {
    bool overwritten = false;
    for (uint32_t i=n; i-- > 0;) {
        const JitOp& o=ops[i];
        const bool reg=(o.flags&HF_ISREG)!=0;
        dead[i]=false;
        const bool alu=o.form==F_ALU_EAX_IMM ||
            (reg && (o.form==F_ALU_R_RM32 || o.form==F_ALU_RM32_R || o.form==F_ALU_RM32_IMM));
        const bool test=reg && (o.form==F_TEST_RM32_R || o.form==F_TEST_RM32_IMM);
        if ((alu||test) && !(o.flags&HF_OP16)) {
            dead[i]=overwritten && (!alu || (o.b!=2 && o.b!=3));
            // ADC/SBB observe incoming CF. Conservatively retain every prior flag.
            overwritten=!alu || (o.b!=2 && o.b!=3);
            continue;
        }
        if ((o.form==F_INC_R||o.form==F_DEC_R) && !(o.flags&HF_OP16)) {
            dead[i]=overwritten;
            continue;
        }
        if (reg && o.form==F_SHIFT32_IMM && !(o.flags&(HF_BYTE|HF_OP16)) &&
            o.b!=2 && o.b!=3) {
            // A masked count of zero has no observable effect. Rotates only
            // replace CF/OF; shifts replace the complete arithmetic flag set.
            if (o.aux & 31u) {
                dead[i]=overwritten;
                if (o.b>=4) overwritten=true;
            }
            continue;
        }
        const bool move=o.form==F_MOV_R_IMM32 || o.form==F_MOV_R8_IMM || o.form==F_LEA ||
            (reg && (o.form==F_MOV_R_RM32 || o.form==F_MOV_RM32_R ||
                     o.form==F_MOV_R8_RM8 || o.form==F_MOV_RM8_R8 ||
                     o.form==F_MOV_RM32_IMM || o.form==F_MOVZX8 ||
                     o.form==F_MOVZX16 || o.form==F_MOVSX8 || o.form==F_MOVSX16));
        if (!move) overwritten=false;
    }
}

// Only nonfaulting pure 32-bit guest register operations can carry generation
// validity to a direct successor. Call() is a second, emission-based veto.
// The audited optional profiler leaf touches only profiler RAM/ticks and cannot
// alter guest code, generations, mapping or the guest-memory fault latch.
bool PureGenerationCarrier(const JitOp* ops,uint32_t n){
    for(uint32_t i=0;i<n;++i){
        const auto& o=ops[i];
        if(o.flags&(HF_OP16|HF_BYTE|HF_SEGFS))return false;
        switch(o.form){
        case F_NOP:case F_MOV_R_IMM32:case F_LEA:case F_INC_R:case F_DEC_R:
        case F_ALU_EAX_IMM:case F_JCC:case F_JMP:break;
        case F_MOV_R_RM32:case F_MOV_RM32_R:case F_MOV_RM32_IMM:
        case F_ALU_R_RM32:case F_ALU_RM32_R:case F_ALU_RM32_IMM:
        case F_TEST_RM32_R:case F_TEST_RM32_IMM:
            if(!(o.flags&HF_ISREG))return false;
            break;
        default:return false;
        }
    }
    return n!=0;
}

static bool EmitBlockCodeOnce(const Block& b, const JitOp* ops, void** outCode, void** outBody, bool regions, bool* cacheFull);
// v0.90: blocks are first emitted with x87 regions; a region-specific refusal
// (helper inside a region, operand register clash, size limits) re-emits the
// whole block with the v0.81 island path. A full code cache is not retried.
bool EmitBlockCode(const Block& b, const JitOp* ops, void** outCode, void** outBody) {
    bool cacheFull=false;
    if (g_x87Regions) {
        if (EmitBlockCodeOnce(b, ops, outCode, outBody, true, &cacheFull)) return true;
        if (cacheFull || !g_be.regionsUsed) return false;
        ++g_regionRetries;
    }
    return EmitBlockCodeOnce(b, ops, outCode, outBody, false, &cacheFull);
}
static bool EmitBlockCodeOnce(const Block& b, const JitOp* ops, void** outCode, void** outBody, bool regions, bool* cacheFull) {
    if (!g_emitOn || !g_code || !EnsureThunk()) return false;

    BlockEmit& E = g_be;
    E.A.Reset();
    E.regionsOn=regions; E.regionsUsed=false; E.regionFailed=false; E.regionNoCall=false;
    E.regionCtx=-1; E.nRegionSnaps=0; E.regionEntryEmpty=0; E.deadArr=nullptr;
    E.ops = ops; E.nOps = b.nOps; E.entry = b.entry;
    E.inlinePrevious=false;E.inlinePreviousActive=0;E.inlinePreviousHead=0;E.inlinePreviousEmpty=0;
    E.nTail = 0; E.guardLive = false; E.hostSpill = 0; E.currentInsn = 0;
    E.checkedRange=false;
    E.shareGenerationSafe=PureGenerationCarrier(ops,b.nOps);
    E.sourceProofOff=~0u;
    E.billed = 0; E.cat = EC_FRAME;      // prologue/epilogue words bill to the frame bucket
    E.lExit = E.A.NewLabel();
    E.lFaultExit = E.A.NewLabel();
    bool deadFlags[kMaxBlockOps]{};
    static uint32_t needFlagArr[kMaxBlockOps];
    static bool fuseFlagArr[kMaxBlockOps+1];
    E.needArr = nullptr; E.fuseArr = nullptr;
    if(g_r10Optimize && g_flagLiveness){
        FindFlagNeeds(ops,b.nOps,needFlagArr,fuseFlagArr);
        E.fuseArr = fuseFlagArr;
        for(uint32_t k=0;k<b.nOps;++k){
            deadFlags[k]=needFlagArr[k]==0;
            g_flagBitsSaved+= (uint32_t)__builtin_popcount(FlagEffects(ops[k].form,ops[k].b,ops[k].rm,ops[k].aux,ops[k].flags).writes & ~needFlagArr[k] & 0x8D5u);
        }
        E.needArr = needFlagArr;
    }else if(g_r10Optimize) FindDeadFlags(ops,b.nOps,deadFlags);
    E.deadArr = deadFlags;

    // The block's OWN generation list, inside its OWN image: an evicted block whose code
    // is still reachable through a link answers the side-exit question correctly.
    E.genDataOff = E.A.PutData(b.nPages) * 4;
    for (uint32_t i = 0; i < b.nPages; ++i) { E.A.PutData(b.page[i]); E.A.PutData(b.gen[i]); }
    if(E.shareGenerationSafe && b.nPages){
        E.sourceProofOff=E.A.PutData(b.nPages)*4;
        for(uint32_t i=0;i<b.nPages;++i){E.A.PutData(b.page[i]);E.A.PutData(b.gen[i]);}
    }

    const uint32_t lStale = E.A.NewLabel(), lSlice = E.A.NewLabel();

    // ---- prologue: dynamic/unproved linked entries revalidate the gen list.
    // r3j also reaches this point through an indirect BR on dynamic-target-cache hits,
    // therefore it needs a valid BTI landing pad just like the dispatcher body below.
    E.Bill(); E.cat = EC_PROLOG;
#if !defined(TJ_SWITCH_TRANSLATED)
    E.A.Put(BTI_C());   // Switch: Cortex-A57 has no BTI and Horizon maps no guarded pages
#endif
    for (uint32_t i = 0; i < b.nPages; ++i) {
        E.A.LdLitX(X_P0, (uint64_t)(uintptr_t)&g_pageGen[b.page[i]]);
        E.A.Put(LDRw(W_F0, X_P0, 0));
        if (b.gen[i] <= 0xFFF) E.A.Put(CMPi(W_F0, b.gen[i]));
        else { E.A.MovImm32(W_F1, b.gen[i]); E.A.Put(CMPr(W_F0, W_F1)); }
        E.A.Bc(C_NE, lStale);
    }

    // v0.90: the translated-memory fault latch is tested after every helper call
    // (BlockEmit::Call), the only code that can set it, instead of on every entry.

    // ---- body: the DISPATCHER, patched links and dynamic targets enter HERE.
    const uint32_t bodyWord = E.A.Here();
#if !defined(TJ_SWITCH_TRANSLATED)
    E.A.Put(BTI_C());                                   // risk #10 (indirect landing pad)
#endif
    if (g_stats) {                                      // block-entry counter, stats legs only
        E.A.LdLitX(X_P0, (uint64_t)(uintptr_t)&g_jitBlockEnters);
        E.A.Put(LDRx(X_P1, X_P0, 0));
        E.A.Put(ADDXi(X_P1, X_P1, 1));
        E.A.Put(STRx(X_P1, X_P0, 0));
    }
    // Exact retire accounting AND a bounded chain in two instructions: the accumulator
    // starts at -budget. A strictly positive result would exceed the slice, so refund
    // this block and return. Zero is an exact fit and MUST execute: rejecting it can
    // report zero retired instructions on the first block at an exact maxSteps limit.
    E.A.Put(ADDSXi(X_ACC, X_ACC, b.nOps));
    E.A.Bc(C_GT, lSlice);

    if(g_blockSamples.enabled){
        const uint32_t skip=E.A.NewLabel();
        E.A.LdLitX(X_P0,(uint64_t)(uintptr_t)&g_blockSamples.countdown);
        E.A.Put(LDRw(X_P1,X_P0,0));E.A.Put(SUBSi(X_P1,X_P1,1));
        E.A.Put(STRw(X_P1,X_P0,0));E.A.Bc(C_GT,skip);
        // Direct call intentionally preserves resident x87 x29 and all NEON
        // registers: the target is verified general-regs-only, not E.Call().
        E.A.Put(STPxPre(29,30,SP_REG,-16));
        E.A.MovImm32(0,b.entry);E.A.MovImm32(1,b.nOps);
        E.A.LdLitX(X_P1,(uint64_t)(uintptr_t)(void*)&JitProfileBoundary);
        E.A.Put(BLR(X_P1));E.A.Put(LDPxPost(29,30,SP_REG,16));
        if(g_maskedMem) E.ReloadMemBase();
        E.A.Bind(skip);
    }

    E.Bill(); E.cat = EC_FRAME;
    for (uint32_t i = 0; i < b.nOps; ++i) {
        E.Bill(); E.curOp = (uint8_t)i;
        BlockEmit::Cat _work(E, EC_WORK);   // the op's own work; its helpers rebill their part
        if(uint32_t n=E.EmitIntegerRangeRun(i,deadFlags)){
            for(uint32_t k=0;k<n;++k)if(deadFlags[i+k])++g_deadFlags;
            i+=n-1;continue;
        }
        if(uint32_t n=E.EmitPushRun(i)){i+=n-1;continue;}
        if(uint32_t n=E.EmitCheckedPopRun(i)){i+=n-1;continue;}
        if(uint32_t n=E.EmitCheckedLoadRun(i)){i+=n-1;continue;}
        if(g_r10Optimize && ops[i].form==F_SSE && (ops[i].flags&HF_ISREG)){
            PackedSseRegisterOp run[kMaxBlockOps];uint32_t n=0;
            while(i+n<b.nOps && ops[i+n].form==F_SSE && (ops[i+n].flags&HF_ISREG)){
                const auto& o=ops[i+n];run[n++]={o.b,o.rm,(uint8_t)o.aux};
            }
            if(EmitPackedSseRegisterRun(E.A,run,n,X_CPU)){i+=n-1;continue;}
        }
        if (g_x87Batch && ops[i].form == F_X87 && E.regionsOn) {
            const auto& rp=E.MakeX87RegionPlan(i);
            if(rp.n){
                if(!E.EmitX87Region(i,rp)){
                    if (g_emitFailLogs++ < 32)
                        printf("[jit-emit-fail] entry=%08X reason=x87-region opIndex=%u run=%u\n",b.entry,i,rp.n);
                    return false;
                }
                g_x87Batched+=rp.x87;++g_x87Runs;
                i+=rp.n-1;continue;
            }
        }
        if (g_x87Batch && ops[i].form == F_X87) {
            const uint32_t direct=E.InlineX87Count(i);
            if(direct){
                if(!E.EmitInlineX87(i,direct))return false;
                g_x87Batched+=direct;++g_x87Runs;++g_inlineX87Compiled;
                i+=direct-1;continue;
            }
            uint32_t n = 1;
            bool axChanged=ops[i].b==0xDF && ops[i].rm==0xE0;
            while (i+n<b.nOps && ops[i+n].form==F_X87) {
                const JitOp& next=ops[i+n];
                // v0.90: stop before a run that a region can execute natively
                // (e.g. the arithmetic after an FSIN), instead of helper-batching it.
                if(E.regionsOn && E.MakeX87RegionPlan(i+n).x87>=3) break;
                // EAs are prepared before the callback. FNSTSW AX must finish
                // and reload the pinned EAX before an EA can consume that value.
                if(axChanged && !(next.flags&HF_ISREG) &&
                   (next.base==EAX || next.idx==EAX)) break;
                axChanged|=next.b==0xDF && next.rm==0xE0;
                ++n;
            }
            if (n > 1) {                     // a run: one call instead of n
                if (!E.EmitX87Batch(i, n)) {
                    ++g_nEmitFail;
                    if (g_emitFailLogs++ < 32)
                        printf("[jit-emit-fail] entry=%08X reason=x87-batch opIndex=%u run=%u eip=%08X\n",
                               b.entry, i, n, ops[i].eip);
                    return false;
                }
                g_x87Batched += n; ++g_x87Runs;
                i += n - 1;
                continue;
            }
        }
        if (deadFlags[i]) ++g_deadFlags;
        if (!E.EmitOp(i,deadFlags[i])) {
            ++g_nEmitFail;
            if (g_emitFailLogs++ < 32)
                printf("[jit-emit-fail] entry=%08X reason=stencil opIndex=%u eip=%08X form=%u\n",
                       b.entry, i, ops[i].eip, (unsigned)ops[i].form);
            return false;
        }
    }
    if (!IsTerminator(ops[b.nOps - 1].form)) {          // ran off the end (decliner/cap/edge)
        E.EmitGoto(ops[b.nOps].eip);
    }

    E.Bill(); E.curOp = 255;
    E.EmitTails();
    E.A.Bind(lStale);                                   // x28 not yet charged for this block
    E.EmitSetEip(b.entry, W_F0);
    E.EmitExit(EX_OK);
    E.A.Bind(lSlice);
    E.A.Put(SUBXi(X_ACC, X_ACC, b.nOps));
    E.EmitSetEip(b.entry, W_F0);
    E.EmitExit(EX_OK);
    E.A.Bind(E.lFaultExit);                             // a helper latched a guest fault
    E.A.Put(SUBXi(X_ACC, X_ACC, b.nOps));
    E.EmitSetEip(b.entry, W_F0);
    E.EmitExit(EX_OK);
    E.A.Bind(E.lExit);
    E.exitWord = E.A.Here();
    E.A.Put(B(0));                                      // patched to the shared epilogue

    E.Bill();                       // tails + epilogue land in the frame bucket
    // A later-emitted callback/tail invalidates every earlier exit's proof.
    // This is distinct from genDataOff, which store helpers still require.
    if(E.sourceProofOff!=~0u && !E.shareGenerationSafe)
        E.A.data[E.sourceProofOff/4]=0;
    if (!E.A.Finish()) {
        ++g_nEmitFail;
        if (g_emitFailLogs++ < 32)
            printf("[jit-emit-fail] entry=%08X reason=assemble mask=%03X nOps=%u words=%u labels=%u fixes=%u literals=%u lfix=%u data=%u tails=%u\n",
                   b.entry, E.A.badMask, (unsigned)b.nOps, E.A.n, E.A.nLbl, E.A.nFix,
                   E.A.nLit, E.A.nLFix, E.A.nData, E.nTail);
        return false;
    }
    uint32_t* imgRw = CodePlace(E.A.w, E.A.n);
    if (!imgRw) { *cacheFull=true; return false; }        // cache full: the caller flushes
    uint32_t* img = CodeExecAlias(imgRw);
    // Self-relative data must point at RX, while all patch bytes go through RW.
    E.A.PatchSelf(imgRw, img);
    uint32_t* siteRw = imgRw + E.exitWord;
    uint32_t* siteRx = img + E.exitWord;
    intptr_t d = ((intptr_t)g_epilogue - (intptr_t)siteRx) / 4;
    *siteRw = B((int32_t)d);
    if (!CodeCommit(imgRw, (size_t)E.A.n * 4)) {
        ++g_nEmitFail;
        if (g_emitFailLogs++ < 32)
            printf("[jit-emit-fail] entry=%08X reason=commit words=%u\n", b.entry, E.A.n);
        return false;
    }
    *outCode = img;
    *outBody = img + bodyWord;
    ++g_nEmitted;
#if defined(TJ_HARNESS)
    harness_jit_note(b.entry, b.nOps, img, (uint32_t)E.A.n * 4u);
    E.Bill();
    harness_jit_cats(img, E.A.n, E.wordCat, E.wordOp);
#endif

    if (g_dumpVa && g_dumpVa == b.entry) {
        printf("[jit] emitted @%08X: %u words at %p (body +%u, exit->%p)\n",
               b.entry, E.A.n, (void*)img, bodyWord, (void*)g_epilogue);
        for (uint32_t i = 0; i < E.A.n; ++i)
            printf("[jit]   %p  %08X\n", (void*)(img + i), img[i]);
        fflush(stdout);
    }
    return true;
}
