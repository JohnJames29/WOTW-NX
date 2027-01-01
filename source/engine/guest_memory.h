#pragma once
#include <cstddef>
#include <cstdint>

namespace tj::engine {

void EngineSetGuestWindow(uint32_t guestBase, void* hostBase, uint32_t size);
// Out-of-line translation: 0x8xxxxxxx RAM aliases and the fault latch.
void* GuestPtrRawSlow(uint32_t guestAddr, size_t len);
const void* GuestPtrRawConstSlow(uint32_t guestAddr, size_t len);
// v0.90: the in-window case is inlined (it was ~23k calls per frame).
// g_gmFastSize is 0 until a host window exists, so nothing takes the fast path then.
extern uint32_t g_gmFastBase, g_gmFastSize;
extern uint8_t* g_gmFastHost;
inline void* GuestPtrRaw(uint32_t guestAddr, size_t len) {
    const uint32_t off = guestAddr - g_gmFastBase;
    if (__builtin_expect(off < g_gmFastSize && len <= (size_t)(g_gmFastSize - off), 1))
        return g_gmFastHost + off;
    return GuestPtrRawSlow(guestAddr, len);
}
inline const void* GuestPtrRawConst(uint32_t guestAddr, size_t len) {
    const uint32_t off = guestAddr - g_gmFastBase;
    if (__builtin_expect(off < g_gmFastSize && len <= (size_t)(g_gmFastSize - off), 1))
        return g_gmFastHost + off;
    return GuestPtrRawConstSlow(guestAddr, len);
}
uint32_t GuestAddr(const void* hostPtr);

// Canonical address used by SMC tracking as well as translation.
uint32_t GuestCanonicalAddress(uint32_t addr);
bool GuestMemoryContains(uint32_t addr,size_t bytes);
const bool* GuestMemoryFaultFlag();

uint32_t GuestBase();
// v0.90 masked fast memory: bytes of valid host memory immediately BELOW the guest
// window (so host(guest VA 0) is addressable), and the guest VA range holding all
// translatable code. Translated stores outside that range need no SMC check.
void EngineSetGuestLowPad(uint32_t bytes);
uint32_t GuestLowPad();
void EngineSetCodeRange(uint32_t lo, uint32_t hi);
uint32_t GuestCodeLo();
uint32_t GuestCodeHi();
// Host-generated x86 code (hook trampolines / specialized clones) that guest code never
// writes. Translating it does not require SMC guards on ordinary translated stores.
void EngineAddHostCodeRange(uint32_t lo, uint32_t hi);
bool GuestHostCodeContains(uint32_t lo, uint32_t hi);
uint32_t GuestSize();
void* GuestHostBase();

// Diagnostic translated-memory fault latch. Invalid guest reads/writes are redirected
// to a scratch page instead of aborting the host process. The interpreter checks the
// latch and returns a normal Fault so bring-up can print the offending Xbox VA.
void GuestMemoryClearFault();
extern bool g_gmFaultPending;
inline bool GuestMemoryFaultPending() { return g_gmFaultPending; }
uint32_t GuestMemoryFaultAddress();
uint32_t GuestMemoryFaultLength();
bool GuestMemoryFaultWasWrite();

template <typename T>
inline T* GuestPtr(uint32_t guestAddr, size_t len = sizeof(T)) {
    return static_cast<T*>(GuestPtrRaw(guestAddr, len));
}

template <>
inline void* GuestPtr<void>(uint32_t guestAddr, size_t len) {
    return GuestPtrRaw(guestAddr, len);
}

template <typename T>
inline const T* GuestPtrConst(uint32_t guestAddr, size_t len = sizeof(T)) {
    return static_cast<const T*>(GuestPtrRawConst(guestAddr, len));
}

template <>
inline const void* GuestPtrConst<void>(uint32_t guestAddr, size_t len) {
    return GuestPtrRawConst(guestAddr, len);
}

} // namespace tj::engine
