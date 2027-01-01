// WOTW-NX deterministic host harness: shared declarations.
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

// newlib_glue.c
extern char harness_sdmc_root[1024];
extern volatile uint64_t harness_virtual_ticks;
uint64_t __harness_tick(void);
void harness_advance_ns(uint64_t ns);
uint64_t harness_real_ns(void);
void harness_lock(volatile uint32_t* l);
int harness_trylock(volatile uint32_t* l);
void harness_unlock(volatile uint32_t* l);
uint32_t harness_tid(void);
void harness_set_thread_tcb(void* tcb);

// nx_shim.cpp
extern uint32_t harness_frame;          // completed presentations (eglSwapBuffers / deko3d present)
void harness_on_present(void);          // advance virtual vsync, apply input script, capture/quit
int harness_capture_requested(void);    // nonzero when the current frame must be rasterized/dumped
const char* harness_capture_name(void);
void harness_request_capture(const char* name);   // runtime diagnostics: rasterize the next frame
void harness_note(const char* fmt, ...);

// Instruction-count region markers (no-ops natively; the qemu plugin watches
// harness_mark_region's address and records x0 as the active region id).
void harness_mark_region(uint32_t id);

#ifdef __cplusplus
}
#endif
