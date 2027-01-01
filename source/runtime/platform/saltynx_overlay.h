#pragma once
#include <cstdint>

namespace tj::platform {
// v0.93: FPS and resolution for SaltyNX's overlays (Status Monitor Overlay and its
// forks). SaltyNX's NX-FPS plugin fills a block in SaltyNX's shared page inside
// commercial games; it never loads into a homebrew runtime, so the port fills the
// same block itself. Protocol (SaltyNX saltysd_proc/source/service.c and
// saltysd_core NX-FPS-Common.hpp): named port "SaltySD" (one session at a time),
// command 7 returns the 4 KiB page's handle, command 6 (u64 size) reserves room and
// returns its offset, command 0 ends the session. The block starts with the magic
// 0x465053; overlays clear pluginActive and expect it set again within ~100 ms.
// Without SaltyNX every call does nothing.
struct SaltyNxStatus { bool connected = false, page = false, block = false, reused = false; uint32_t lastResult = 0; };
// main thread, early (before other threads use sm): connect once, map, find/reserve
SaltyNxStatus SaltyNxInit(bool enabled, bool deko3d);
// each present (cheap: a few stores into the mapped page)
void SaltyNxFrame(uint32_t width, uint32_t height);
// once a second: whole frames in the last second and the average FPS; retries a
// missing SaltyNX every few seconds
void SaltyNxSecond(double fps, double fpsAverage);
}
