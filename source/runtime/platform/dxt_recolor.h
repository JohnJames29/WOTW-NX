#pragma once
// v0.93: recolouring of the game's player-identification textures (DXT5) for the
// tournament colours. Pure functions (unit-tested on the host): decode a DXT5 block,
// recolour pixels from a slot colour to a target colour, encode DXT5 again.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace tj::platform::recolor {
struct Rgba { uint8_t r, g, b, a; };

inline void decodeColor565(uint16_t c, int& r, int& g, int& b) { r = ((c >> 11) & 31) * 255 / 31; g = ((c >> 5) & 63) * 255 / 63; b = (c & 31) * 255 / 31; }
inline uint16_t encode565(int r, int g, int b) {
    auto q = [](int v, int bits) { const int m = (1 << bits) - 1; return std::clamp((v * m + 127) / 255, 0, m); };
    return (uint16_t)((q(r, 5) << 11) | (q(g, 6) << 5) | q(b, 5));
}

// One 16-byte DXT5 block -> 16 pixels (row-major 4x4)
inline void decodeBlock(const uint8_t* p, Rgba out[16]) {
    const int a0 = p[0], a1 = p[1]; int at[8] = {a0, a1};
    if (a0 > a1) for (int i = 2; i < 8; ++i) at[i] = ((8 - i) * a0 + (i - 1) * a1) / 7;
    else { for (int i = 2; i < 6; ++i) at[i] = ((6 - i) * a0 + (i - 1) * a1) / 5; at[6] = 0; at[7] = 255; }
    uint64_t abits = 0; for (int i = 0; i < 6; ++i) abits |= (uint64_t)p[2 + i] << (8 * i);
    uint16_t c0, c1; uint32_t bits; std::memcpy(&c0, p + 8, 2); std::memcpy(&c1, p + 10, 2); std::memcpy(&bits, p + 12, 4);
    int r[4], g[4], b[4]; decodeColor565(c0, r[0], g[0], b[0]); decodeColor565(c1, r[1], g[1], b[1]);
    // DXT5 colour blocks always use the four-colour interpolation
    r[2] = (2 * r[0] + r[1]) / 3; g[2] = (2 * g[0] + g[1]) / 3; b[2] = (2 * b[0] + b[1]) / 3;
    r[3] = (r[0] + 2 * r[1]) / 3; g[3] = (g[0] + 2 * g[1]) / 3; b[3] = (b[0] + 2 * b[1]) / 3;
    for (int i = 0; i < 16; ++i) { const int ci = (bits >> (2 * i)) & 3; out[i] = {(uint8_t)r[ci], (uint8_t)g[ci], (uint8_t)b[ci], (uint8_t)at[(abits >> (3 * i)) & 7]}; }
}

// 16 pixels -> one DXT5 block: alpha endpoints min/max (8-value mode), colour endpoints
// at the extremes of the block's principal axis (luminance-weighted fallback).
inline void encodeBlock(const Rgba px[16], uint8_t* p) {
    int amin = 255, amax = 0; for (int i = 0; i < 16; ++i) { amin = std::min<int>(amin, px[i].a); amax = std::max<int>(amax, px[i].a); }
    if (amax == amin) { p[0] = (uint8_t)amax; p[1] = (uint8_t)amin; std::memset(p + 2, 0, 6); }
    else {
        p[0] = (uint8_t)amax; p[1] = (uint8_t)amin; int at[8] = {amax, amin};
        for (int i = 2; i < 8; ++i) at[i] = ((8 - i) * amax + (i - 1) * amin) / 7;
        uint64_t abits = 0;
        for (int i = 0; i < 16; ++i) { int best = 0, bd = 1 << 30; for (int k = 0; k < 8; ++k) { const int d = std::abs(at[k] - px[i].a); if (d < bd) { bd = d; best = k; } } abits |= (uint64_t)best << (3 * i); }
        for (int i = 0; i < 6; ++i) p[2 + i] = (uint8_t)(abits >> (8 * i));
    }
    // colour: principal axis through the mean (power iteration on the covariance)
    float mean[3] = {0, 0, 0}; for (int i = 0; i < 16; ++i) { mean[0] += px[i].r; mean[1] += px[i].g; mean[2] += px[i].b; }
    for (float& m : mean) m /= 16.f;
    float cov[6] = {0, 0, 0, 0, 0, 0};
    for (int i = 0; i < 16; ++i) { const float r = px[i].r - mean[0], g = px[i].g - mean[1], b = px[i].b - mean[2];
        cov[0] += r * r; cov[1] += r * g; cov[2] += r * b; cov[3] += g * g; cov[4] += g * b; cov[5] += b * b; }
    float ax[3] = {.299f, .587f, .114f};
    for (int it = 0; it < 6; ++it) {
        const float x = cov[0] * ax[0] + cov[1] * ax[1] + cov[2] * ax[2], y = cov[1] * ax[0] + cov[3] * ax[1] + cov[4] * ax[2], z = cov[2] * ax[0] + cov[4] * ax[1] + cov[5] * ax[2];
        const float n = std::sqrt(x * x + y * y + z * z); if (n < 1e-6f) break; ax[0] = x / n; ax[1] = y / n; ax[2] = z / n;
    }
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 16; ++i) { const float t = (px[i].r - mean[0]) * ax[0] + (px[i].g - mean[1]) * ax[1] + (px[i].b - mean[2]) * ax[2]; lo = std::min(lo, t); hi = std::max(hi, t); }
    auto at = [&](float t, int c) { return (int)std::lround(std::clamp(mean[c] + ax[c] * t, 0.f, 255.f)); };
    uint16_t c0 = encode565(at(hi, 0), at(hi, 1), at(hi, 2)), c1 = encode565(at(lo, 0), at(lo, 1), at(lo, 2));
    if (c0 < c1) std::swap(c0, c1);
    std::memcpy(p + 8, &c0, 2); std::memcpy(p + 10, &c1, 2);
    int r[4], g[4], b[4]; decodeColor565(c0, r[0], g[0], b[0]); decodeColor565(c1, r[1], g[1], b[1]);
    r[2] = (2 * r[0] + r[1]) / 3; g[2] = (2 * g[0] + g[1]) / 3; b[2] = (2 * b[0] + b[1]) / 3;
    r[3] = (r[0] + 2 * r[1]) / 3; g[3] = (g[0] + 2 * g[1]) / 3; b[3] = (b[0] + 2 * b[1]) / 3;
    uint32_t bits = 0;
    for (int i = 0; i < 16; ++i) { int best = 0, bd = 1 << 30;
        for (int k = 0; k < 4; ++k) { const int dr = r[k] - px[i].r, dg = g[k] - px[i].g, db = b[k] - px[i].b, d = dr * dr * 3 + dg * dg * 4 + db * db * 2; if (d < bd) { bd = d; best = k; } }
        bits |= (uint32_t)best << (2 * i); }
    if (c0 == c1) bits = 0;
    std::memcpy(p + 12, &bits, 4);
}

// The slot-coloured part of a pixel takes the target colour; white highlights, grey
// and black outlines stay. Weight by saturation; brightness keeps the pattern.
inline Rgba recolorPixel(Rgba px, uint32_t targetRgb) {
    const float r = px.r / 255.f, g = px.g / 255.f, b = px.b / 255.f;
    const float mx = std::max({r, g, b}), mn = std::min({r, g, b}), s = mx > 0 ? (mx - mn) / mx : 0;
    const float w = std::clamp((s - .15f) / .30f, 0.f, 1.f);
    if (w <= 0) return px;
    const float tr = ((targetRgb >> 16) & 255) / 255.f, tg = ((targetRgb >> 8) & 255) / 255.f, tb = (targetRgb & 255) / 255.f;
    const float tmx = std::max({tr, tg, tb, 1e-3f});
    // brightness of the pixel relative to a full-strength slot colour, on the target hue
    const float k = mx / tmx * std::min(1.f, tmx * 1.15f);
    auto mix = [&](float a, float c) { return (uint8_t)std::lround(std::clamp(a + (c - a) * w, 0.f, 1.f) * 255.f); };
    return {mix(r, std::min(1.f, tr * k)), mix(g, std::min(1.f, tg * k)), mix(b, std::min(1.f, tb * k)), px.a};
}

inline size_t mipBytes(int w, int h) { return (size_t)std::max(1, (w + 3) / 4) * std::max(1, (h + 3) / 4) * 16; }
inline size_t chainBytes(int w, int h, int levels) { size_t n = 0; for (int l = 0; l < levels; ++l) { n += mipBytes(std::max(1, w >> l), std::max(1, h >> l)); } return n; }

// Recolours a DXT5 mip chain (Xbox DXT textures are stored block-linear, unswizzled).
inline std::vector<uint8_t> recolorDxt5(const uint8_t* src, int w, int h, int levels, uint32_t targetRgb) {
    std::vector<uint8_t> out(src, src + chainBytes(w, h, levels));
    size_t at = 0;
    for (int l = 0; l < levels; ++l) {
        const int lw = std::max(1, w >> l), lh = std::max(1, h >> l), blocks = std::max(1, (lw + 3) / 4) * std::max(1, (lh + 3) / 4);
        for (int k = 0; k < blocks; ++k, at += 16) {
            Rgba px[16]; decodeBlock(out.data() + at, px);
            for (auto& q : px) q = recolorPixel(q, targetRgb);
            encodeBlock(px, out.data() + at);
        }
    }
    return out;
}

// The original HUD art comes in four team variants (blue, red, yellow, green) that
// share every pixel except the team-coloured ones. Those pixels are found by comparing
// the variants; only they take the new colour, so gold trim, white highlights and
// shared fills stay as drawn. `base` is the variant the new colour starts from.
inline std::vector<uint8_t> recolorFamily(const uint8_t* const variant[4], int w, int h, int levels, unsigned base, uint32_t targetRgb) {
    std::vector<uint8_t> out(variant[base], variant[base] + chainBytes(w, h, levels));
    size_t at = 0;
    for (int l = 0; l < levels; ++l) {
        const int lw = std::max(1, w >> l), lh = std::max(1, h >> l), blocks = std::max(1, (lw + 3) / 4) * std::max(1, (lh + 3) / 4);
        for (int k = 0; k < blocks; ++k, at += 16) {
            Rgba v[4][16]; for (int i = 0; i < 4; ++i) decodeBlock(variant[i] + at, v[i]);
            Rgba px[16]; bool any = false;
            for (int p = 0; p < 16; ++p) {
                int diff = 0;
                for (int i = 0; i < 4; ++i) if (i != (int)base)
                    diff = std::max({diff, std::abs(v[i][p].r - v[base][p].r), std::abs(v[i][p].g - v[base][p].g), std::abs(v[i][p].b - v[base][p].b)});
                const float wgt = std::clamp((diff - 12) / 40.f, 0.f, 1.f);
                px[p] = v[base][p];
                if (wgt > 0) { any = true; const Rgba c = recolorPixel(v[base][p], targetRgb);
                    px[p].r = (uint8_t)std::lround(px[p].r + (c.r - px[p].r) * wgt); px[p].g = (uint8_t)std::lround(px[p].g + (c.g - px[p].g) * wgt);
                    px[p].b = (uint8_t)std::lround(px[p].b + (c.b - px[p].b) * wgt); }
            }
            if (any) encodeBlock(px, out.data() + at);   // untouched blocks keep their exact bytes
        }
    }
    return out;
}
}
