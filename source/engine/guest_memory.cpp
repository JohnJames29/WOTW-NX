#include "engine/guest_memory.h"
#include <cstdio>
#include <cstring>

namespace tj::engine {

static uint32_t g_guestBase = 0;
static uint32_t g_guestSize = 0;
static uint8_t* g_hostBase = nullptr;

alignas(16) static uint8_t g_faultSink[4096];
bool g_gmFaultPending = false;   // v0.90: read inline via GuestMemoryFaultPending()
#define g_faultPending g_gmFaultPending
static uint32_t g_faultAddr = 0;
static uint32_t g_faultLen = 0;
static bool g_faultWrite = false;

uint32_t g_gmFastBase = 0, g_gmFastSize = 0;
uint8_t* g_gmFastHost = nullptr;

void EngineSetGuestWindow(uint32_t guestBase, void* hostBase, uint32_t size) {
    g_guestBase = guestBase;
    g_guestSize = size;
    g_hostBase = static_cast<uint8_t*>(hostBase);
    g_gmFastBase = guestBase;
    g_gmFastSize = hostBase ? size : 0;
    g_gmFastHost = static_cast<uint8_t*>(hostBase);
    GuestMemoryClearFault();
}

static void LatchFault(uint32_t guestAddr, size_t len, bool write) {
    if (!g_faultPending) {
        g_faultPending = true;
        g_faultAddr = guestAddr;
        g_faultLen = (uint32_t)(len > 0xFFFFFFFFu ? 0xFFFFFFFFu : len);
        g_faultWrite = write;
        std::printf("[guestmem] trapped %s outside guest window: VA=%08X len=%zu (window=%08X..%08X)\n",
                    write ? "WRITE" : "READ", guestAddr, len,
                    g_guestBase, g_guestBase + g_guestSize);
    }
}

static void* Translate(uint32_t guestAddr, size_t len, bool write) {
    // Xbox code sometimes turns a RAM pointer into an uncached/physical-style
    // 0x8xxxxxxx alias and then dereferences that alias on the CPU.  Our Switch
    // guest arena stores the same allocation at its low 28-bit translated VA, so
    // fold only valid 0x8 aliases back onto that backing.  Do this here rather
    // than at individual renderer call sites because the alias can escape back
    // into original guest x86 code (the first real case is 8A49EFD0).
    const uint32_t originalAddr = guestAddr;
    if ((guestAddr & 0xF0000000u) == 0x80000000u) {
        const uint32_t low = guestAddr & 0x0FFFFFFFu;
        if (g_hostBase && low >= g_guestBase) {
            const uint64_t aliasOff = (uint64_t)low - g_guestBase;
            if (aliasOff + len <= g_guestSize) {
                static unsigned aliasLogCount = 0;
                if (aliasLogCount < 8) {
                    std::printf("[guestmem] xbox RAM alias %08X -> %08X len=%zu\n",
                                originalAddr, low, len);
                    ++aliasLogCount;
                }
                guestAddr = low;
            }
        }
    }

    bool ok = g_hostBase && guestAddr >= g_guestBase;
    uint64_t off = ok ? (uint64_t)guestAddr - g_guestBase : 0;
    if (!ok || len > g_guestSize || off > g_guestSize - len) {
        LatchFault(guestAddr, len, write);
        // Keep the current guest instruction from crashing the Switch host. Reads see
        // deterministic zero bytes; writes disappear into this page. The Run loop will
        // observe the fault latch and stop before executing another guest instruction.
        if (!write) std::memset(g_faultSink, 0, sizeof(g_faultSink));
        return g_faultSink; // scalar/x87 accesses fit; checked bulk callers stop on latch
    }
    return g_hostBase + off;
}

void* GuestPtrRawSlow(uint32_t guestAddr, size_t len) {
    return Translate(guestAddr, len, true);
}

const void* GuestPtrRawConstSlow(uint32_t guestAddr, size_t len) {
    return Translate(guestAddr, len, false);
}

uint32_t GuestAddr(const void* hostPtr) {
    const uintptr_t p = reinterpret_cast<uintptr_t>(hostPtr);
    const uintptr_t base = reinterpret_cast<uintptr_t>(g_hostBase);
    if (g_hostBase && p >= base && p-base <= g_guestSize) {
        uint64_t off = p-base;
        if (off <= 0xFFFFFFFFull - g_guestBase)
            return g_guestBase + static_cast<uint32_t>(off);
    }
    const uintptr_t sink = reinterpret_cast<uintptr_t>(g_faultSink);
    if (p >= sink && p-sink < sizeof(g_faultSink)) {
        return g_faultAddr;
    }
    LatchFault(g_faultAddr ? g_faultAddr : 0xFFFFFFFFu, 1, false);
    return g_faultAddr ? g_faultAddr : 0xFFFFFFFFu;
}

uint32_t GuestCanonicalAddress(uint32_t addr) {
    if ((addr & 0xF0000000u) == 0x80000000u) {
        const uint32_t low = addr & 0x0FFFFFFFu;
        if (g_hostBase && low >= g_guestBase && low - g_guestBase < g_guestSize) return low;
    }
    return addr;
}
bool GuestMemoryContains(uint32_t addr,size_t bytes) {
    addr=GuestCanonicalAddress(addr);
    return g_hostBase && addr>=g_guestBase && bytes<=g_guestSize &&
        uint64_t(addr)-g_guestBase<=g_guestSize-bytes;
}
const bool* GuestMemoryFaultFlag() { return &g_faultPending; }
uint32_t GuestBase() { return g_guestBase; }
static uint32_t g_lowPad = 0, g_codeLo = 0, g_codeHi = 0;
void EngineSetGuestLowPad(uint32_t bytes) { g_lowPad = bytes; }
uint32_t GuestLowPad() { return g_lowPad; }
void EngineSetCodeRange(uint32_t lo, uint32_t hi) { g_codeLo = lo; g_codeHi = hi; }
uint32_t GuestCodeLo() { return g_codeLo; }
uint32_t GuestCodeHi() { return g_codeHi; }
static uint32_t g_hostCode[8][2]; static unsigned g_hostCodeN = 0;
void EngineAddHostCodeRange(uint32_t lo, uint32_t hi) { if (g_hostCodeN < 8) { g_hostCode[g_hostCodeN][0] = lo; g_hostCode[g_hostCodeN][1] = hi; ++g_hostCodeN; } }
bool GuestHostCodeContains(uint32_t lo, uint32_t hi) {
    for (unsigned i = 0; i < g_hostCodeN; ++i) if (lo >= g_hostCode[i][0] && hi <= g_hostCode[i][1]) return true;
    return false;
}
uint32_t GuestSize() { return g_guestSize; }
void* GuestHostBase() { return g_hostBase; }

void GuestMemoryClearFault() {
    g_faultPending = false;
    g_faultAddr = 0;
    g_faultLen = 0;
    g_faultWrite = false;
}
uint32_t GuestMemoryFaultAddress() { return g_faultAddr; }
uint32_t GuestMemoryFaultLength() { return g_faultLen; }
bool GuestMemoryFaultWasWrite() { return g_faultWrite; }

} // namespace tj::engine
