#pragma once
#include <cstdint>
namespace tj::platform {
// Port-only command/lock scratch is not Xbox-owned physical memory. These
// disjoint addresses already have backing in the unchanged 256 MiB guest window.
// Check the loaded image before using the gap; never steal pages from MmAllocate.
struct BridgeMemory {
    static constexpr uint32_t Begin=0x04000000, PushBytes=32u<<20;
    static constexpr uint32_t Lock=Begin+PushBytes, LockBytes=8u<<20;
    static constexpr uint32_t End=Lock+LockBytes;
    static bool Fits(uint32_t imageEnd,uint32_t base,uint32_t bytes) {
        return imageEnd<=Begin && base<=Begin && uint64_t(base)+bytes>=End;
    }
};
}
