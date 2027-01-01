#pragma once
// v0.91 decoded-texture fixups. Each one recognises a single original texture by
// exact decoded pixel values (no game data is embedded here) and only then edits
// the decoded copy that is sent to the GPU. The game files are never modified.
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace tj::assets {

// Yellow multiplayer slot panel (FE "MYEL", 128x256): its gold frame and the
// darker separator line the purple/red/green panels have are both encoded in
// almost the same yellow as the fill, so the gold slot border is invisible on
// Player 3's panel. The frame is redrawn in a deeper gold with a dark inner line,
// following the panel's own alpha/shadow shape. rgba: R,G,B,A bytes, row-major.
inline bool FixupYellowSlotPanel(int w, int h, uint8_t* rgba) {
    if (w != 128 || h != 256 || !rgba) return false;
    auto px = [&](int x, int y) { return rgba + ((size_t)y * w + x) * 4; };
    auto near = [](const uint8_t* p, int r, int g, int b, int a) {
        return std::abs(p[0] - r) <= 4 && std::abs(p[1] - g) <= 4 && std::abs(p[2] - b) <= 4 && std::abs(p[3] - a) <= 4;
    };
    // Fill, frame and the panel's soft outer edge, as decoded from the original.
    if (!near(px(64, 128), 197, 171, 18, 255) || !near(px(2, 128), 189, 174, 24, 255) ||
        !near(px(1, 128), 189, 174, 24, 240) || px(0, 128)[3] > 32 || !near(px(64, 64), 197, 171, 18, 255))
        return false;
    // Panel = opaque, non-shadow pixels. Chessboard distance to the outside.
    std::vector<uint8_t> d((size_t)w * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t* p = px(x, y);
            const int lum = (p[0] * 30 + p[1] * 59 + p[2] * 11) / 100;
            d[(size_t)y * w + x] = (p[3] > 100 && lum > 60) ? 255 : 0;
        }
    auto at = [&](int x, int y) -> int { return (x < 0 || y < 0 || x >= w || y >= h) ? 0 : d[(size_t)y * w + x]; };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t& v = d[(size_t)y * w + x]; if (!v) continue;
            int m = v; m = std::min(m, at(x - 1, y - 1) + 1); m = std::min(m, at(x, y - 1) + 1);
            m = std::min(m, at(x + 1, y - 1) + 1); m = std::min(m, at(x - 1, y) + 1); v = (uint8_t)m;
        }
    for (int y = h - 1; y >= 0; --y)
        for (int x = w - 1; x >= 0; --x) {
            uint8_t& v = d[(size_t)y * w + x]; if (!v) continue;
            int m = v; m = std::min(m, at(x + 1, y + 1) + 1); m = std::min(m, at(x, y + 1) + 1);
            m = std::min(m, at(x - 1, y + 1) + 1); m = std::min(m, at(x + 1, y) + 1); v = (uint8_t)m;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int k = d[(size_t)y * w + x]; uint8_t* p = px(x, y);
            if (k == 1 || k == 2) { p[0] = 226; p[1] = 176; p[2] = 44; }      // gold frame
            else if (k == 3) { p[0] = 128; p[1] = 100; p[2] = 12; }           // dark separator
        }
    return true;
}

} // namespace tj::assets
