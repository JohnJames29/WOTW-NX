#pragma once
#include <algorithm>
#include <cstdint>

namespace tj::platform {
// Selection motion of the original list screens (FIGHT SETTINGS, OPTIONS), measured
// frame by frame in the deterministic harness (v0.93, 60 swaps per second):
//  - the newly selected row grows linearly from 1.0 x to 1.15 x in 7 frames while the
//    row it left shrinks back to 1.0 x over the same 7 frames;
//  - the blue SPRK flare jumps to the new row at once (no slide) and keeps breathing:
//    its size swings by about 10 % (min -> max in 15 frames, back in 25), restarting
//    on every selection change with its smallest size 6 frames after the change.
// The host menus (SAVE PROFILES) and the tournament menus use this one model.
struct MenuMotion {
    int selected = -1, previous = -1;
    uint32_t since = 0;
};
constexpr float kMotionGrow = .15f, kMotionFrames = 7.f, kMotionBurst = .10f;

// Call once per drawn frame with the current selection.
inline void MenuMotionUpdate(MenuMotion& m, int selected, uint32_t tick) {
    if (selected == m.selected) return;
    if (m.selected < 0 || selected < 0) { m.previous = -1; m.since = tick - 64; }   // first frame: no transition
    else { m.previous = m.selected; m.since = tick; }
    m.selected = selected;
}
// Text scale of row `row` relative to an unselected row (1 .. 1.15).
inline float MenuRowScale(const MenuMotion& m, int row, uint32_t tick) {
    const float t = std::min(64.f, float(tick - m.since) + 1.f), f = std::min(1.f, t / kMotionFrames);
    if (row == m.selected) return 1.f + kMotionGrow * f;
    if (row == m.previous) return 1.f + kMotionGrow * (1.f - f);
    return 1.f;
}
// Flare size factor around its mean (about 0.95 .. 1.05).
inline float MenuBurstScale(const MenuMotion& m, uint32_t tick) {
    const int p = (int)((tick - m.since + 40u * 1000u - 6u) % 40u);   // 0 = smallest
    const float wave = p < 15 ? p / 15.f : 1.f - float(p - 15) / 25.f;
    return 1.f + kMotionBurst * (wave - .5f);
}
}
