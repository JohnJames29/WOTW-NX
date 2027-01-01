// WOTW-NX harness, deko3d VALIDATION build (build_harness.py --real-deko3d):
// links devkitPro's real deko3d *debug* library (libdeko3dd.a) instead of dk_shim.cpp
// and supplies the libnx nvidia/nwindow services it calls. Nothing is rendered —
// GPU command lists are accepted and dropped — but every deko3d API call the
// production backend makes runs through deko3d's own DEBUG parameter/state checks
// (alignment, sizes, memory-block flags, image usage, descriptor sets, swapchain,
// command-memory callbacks). Any violation is logged as "[dk-real] ERROR" and the
// process exits, so a scenario that completes made no detectable API misuse.
#include <switch.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "harness.h"

extern "C" {
// ---- thread pointer for deko3d's thread_local debug context (-mtp=soft ABI: only x0 changes)
alignas(64) unsigned char g_harnessTls[4096];
__asm__(".global __aarch64_read_tp\n.type __aarch64_read_tp,%function\n__aarch64_read_tp:\n"
        "  adrp x0, g_harnessTls\n  add x0, x0, :lo12:g_harnessTls\n  ret\n");

u32 __nx_applet_exit_mode = 0;
void mutexLock(Mutex*) {}
void mutexUnlock(Mutex*) {}
Result errorApplicationCreate(ErrorApplicationConfig*, const char* dialog, const char* full) {
    harness_note("[dk-real] ERROR dialog: %s | %s\n", dialog ? dialog : "", full ? full : "");
    fprintf(stdout, "[dk-real] ERROR %s | %s\n", dialog ? dialog : "", full ? full : ""); fflush(stdout);
    return 0;
}
Result errorApplicationShow(ErrorApplicationConfig*) { return 0; }

// ---- nv services
static unsigned g_maps, g_mapped, g_kickoffs, g_entries;
static u32 g_mapSizes[1u << 16];   // nvmap handle -> size (handles are sequential)
Result nvInitialize(void) { return 0; }
void nvExit(void) { harness_note("[dk-real] nv exit: maps=%u mapped=%u kickoffs=%u gpfifoEntries=%u\n", g_maps, g_mapped, g_kickoffs, g_entries); }
Result nvGpuInit(void) { return 0; }
void nvGpuExit(void) {}
Result nvFenceInit(void) { return 0; }
void nvFenceExit(void) {}
Result nvMapInit(void) { return 0; }
void nvMapExit(void) {}

const nvioctl_gpu_characteristics* nvGpuGetCharacteristics(void) {
    static nvioctl_gpu_characteristics c;
    static bool init = false;
    if (!init) { init = true; std::memset(&c, 0, sizeof c); c.num_gpc = 1; c.num_tpc_per_gpc = 2; c.sm_arch_warp_count = 0x80; }
    return &c;
}
const nvioctl_zcull_info* nvGpuGetZcullInfo(void) {   // values as documented for the Tegra X1 (libnx ioctl.h)
    static const nvioctl_zcull_info z = {0x20, 0x20, 0x400, 0x800, 0x20, 0x20, 0xC0, 0x20, 0x40, 0x10};
    return &z;
}
u32 nvGpuGetZcullCtxSize(void) { return 0x5800; }
Result nvGpuGetTimestamp(u64* ts) { *ts = armGetSystemTick(); return 0; }

Result nvMapCreate(NvMap* m, void* cpu_addr, u32 size, u32 align, NvKind kind, bool cacheable) {
    std::memset(m, 0, sizeof *m);
    if (!cpu_addr || !size || (size & 0xFFF) || ((uintptr_t)cpu_addr & 0xFFF) || (align & (align - 1))) {
        harness_note("[dk-real] ERROR nvMapCreate addr=%p size=%#x align=%#x\n", cpu_addr, size, align); return MAKERESULT(1, 1);
    }
    m->handle = ++g_maps; m->id = m->handle; g_mapSizes[m->handle & 0xFFFF] = size; m->size = size; m->cpu_addr = cpu_addr; m->kind = kind;
    m->has_init = true; m->is_cpu_cacheable = cacheable;
    return 0;
}
void nvMapClose(NvMap* m) { m->has_init = false; }

// One deterministic GPU VA space; big-page (0x20000) aligned like the real allocator.
static iova_t g_nextIova = 0x400000000ull;
Result nvAddressSpaceCreate(NvAddressSpace* a, u32 page_size) { a->fd = 1; a->page_size = page_size; a->has_init = true; return 0; }
void nvAddressSpaceClose(NvAddressSpace* a) { a->has_init = false; }
Result nvAddressSpaceAlloc(NvAddressSpace*, bool, u64 size, iova_t* out) {
    *out = g_nextIova; g_nextIova += (size + 0x1FFFF) & ~0x1FFFFull; g_nextIova += 0x20000; return 0;
}
Result nvAddressSpaceFree(NvAddressSpace*, iova_t, u64) { return 0; }
Result nvAddressSpaceMap(NvAddressSpace* a, u32 handle, bool, NvKind, iova_t* out) {
    (void)a; const u64 size = g_mapSizes[handle & 0xFFFF];
    if (!size) { harness_note("[dk-real] ERROR map of unknown nvmap handle %u\n", handle); return MAKERESULT(1, 5); }
    *out = g_nextIova; g_nextIova += (size + 0x1FFFF) & ~0x1FFFFull; g_nextIova += 0x20000;
    ++g_mapped; return 0;
}
Result nvAddressSpaceMapFixed(NvAddressSpace*, u32, bool, NvKind, iova_t) { ++g_mapped; return 0; }
Result nvAddressSpaceModify(NvAddressSpace*, iova_t, u64, u64, NvKind) { return 0; }
Result nvAddressSpaceUnmap(NvAddressSpace*, iova_t) { return 0; }

Result nvGpuChannelCreate(NvGpuChannel* c, struct NvAddressSpace*, NvChannelPriority) {
    std::memset(c, 0, sizeof *c); c->base.fd = 2; c->base.has_init = true; c->fence.id = 7; c->fence.value = 0; return 0;
}
void nvGpuChannelClose(NvGpuChannel* c) { c->base.has_init = false; }
Result nvGpuChannelZcullBind(NvGpuChannel*, iova_t) { return 0; }
Result nvGpuChannelAppendEntry(NvGpuChannel* c, iova_t start, size_t num_cmds, u32 flags, u32 threshold) {
    (void)start; (void)flags; (void)threshold;
    if (!num_cmds || num_cmds > 0x1FFFFF) { harness_note("[dk-real] ERROR gpfifo entry cmds=%zu\n", num_cmds); return MAKERESULT(1, 2); }
    ++c->num_entries; ++g_entries;
    if (c->num_entries >= GPFIFO_QUEUE_SIZE) return nvGpuChannelKickoff(c);
    return 0;
}
Result nvGpuChannelKickoff(NvGpuChannel* c) {
    c->fence.value += c->fence_incr; c->fence_incr = 0; c->num_entries = 0; ++g_kickoffs; return 0;
}
Result nvGpuChannelGetErrorNotification(NvGpuChannel*, NvNotification* n) { std::memset(n, 0, sizeof *n); return 0; }
Result nvGpuChannelGetErrorInfo(NvGpuChannel*, NvError* e) { std::memset(e, 0, sizeof *e); return 0; }
// deko3d's internal fences complete when the GPU writes a semaphore in memory. The
// dropped GPU work is treated as complete: nvFenceWait is only reached from
// dk::detail::Fence::wait with &m_internal.m_fence (deko3d 0.5.0 layout: type @0,
// value @4, gpu addr @8, cpu addr @16, device @24, NvFence @32), so the release the
// GPU would have performed is applied here.
Result nvFenceWait(NvFence* f, s32) {
    unsigned char* base = (unsigned char*)f - 32;
    uint32_t type, value; volatile uint32_t* sem;
    std::memcpy(&type, base, 4); std::memcpy(&value, base + 4, 4); std::memcpy(&sem, base + 16, sizeof sem);
    if (type == 1 && sem) *sem = value;
    return 0;
}
Result nvMultiFenceWait(NvMultiFence*, s32) { return 0; }

// ---- native window: a 3-slot queue whose presents drive the harness frame clock
static unsigned g_slots, g_nextSlot, g_presents;
bool nwindowIsValid(NWindow*) { return true; }
Result nwindowSetDimensions(NWindow* nw, u32 w, u32 h) { nw->width = w; nw->height = h; harness_note("[dk-real] window %ux%u\n", w, h); return 0; }
Result nwindowConfigureBuffer(NWindow*, s32 slot, NvGraphicBuffer*) { if ((unsigned)slot + 1 > g_slots) g_slots = slot + 1; return 0; }
Result nwindowSetTransform(NWindow*, u32) { return 0; }
Result nwindowReleaseBuffers(NWindow*) { g_slots = 0; g_nextSlot = 0; return 0; }
Result nwindowSetCrop(NWindow*, s32, s32, s32, s32) { return 0; }
Result nwindowSetSwapInterval(NWindow*, u32) { return 0; }
Result nwindowDequeueBuffer(NWindow*, s32* slot, NvMultiFence* fence) {
    if (!g_slots) { harness_note("[dk-real] ERROR dequeue without configured buffers\n"); return MAKERESULT(1, 3); }
    *slot = (s32)(g_nextSlot++ % g_slots); if (fence) std::memset(fence, 0, sizeof *fence); return 0;
}
static FILE* g_frameLog;
Result nwindowQueueBuffer(NWindow*, s32 slot, const NvMultiFence*) {
    if ((unsigned)slot >= g_slots) { harness_note("[dk-real] ERROR queue slot %d\n", slot); return MAKERESULT(1, 4); }
    ++g_presents;
    if (g_frameLog) fprintf(g_frameLog, "%u 0000000000000000 0 0\n", harness_frame + 1);
    harness_on_present();
    return 0;
}

// ---- harness hooks the software-GPU shim normally provides
void harness_dk_configure(int, const char*, const char* frameLog) { if (frameLog && !g_frameLog) g_frameLog = fopen(frameLog, "ab"); }
void harness_dk_shader_tag(const void*, int) {}
void harness_dk_draw_tag(uint32_t, uint32_t, uint32_t, uint32_t) {}
}
