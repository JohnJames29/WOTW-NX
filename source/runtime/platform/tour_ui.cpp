#include "tour_ui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace tj::platform::tui {
namespace {
// ------------------------------------------------------------------ images
struct Image {
    int w = 0, h = 0; std::vector<uint32_t> px; // 0xAARRGGBB, straight alpha
    Image() = default;
    Image(int W, int H) : w(W), h(H), px((size_t)W * H, 0) {}
    uint32_t& at(int x, int y) { return px[(size_t)y * w + x]; }
};
inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline uint32_t argbf(float r, float g, float b, float a) {
    auto c = [](float v) { return (uint32_t)std::lround(clamp01(v) * 255.f); };
    return c(a) << 24 | c(r) << 16 | c(g) << 8 | c(b);
}
struct Col { float r, g, b; };
inline Col lerp(Col a, Col b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
inline Col rgb(int r, int g, int b) { return {r / 255.f, g / 255.f, b / 255.f}; }
// Gold ramp: 0 = deep shadow, 1 = specular highlight.
Col goldRamp(float t) {
    t = clamp01(t);
    const Col k[5] = {rgb(96, 52, 6), rgb(176, 112, 18), rgb(232, 176, 44), rgb(255, 228, 120), rgb(255, 252, 214)};
    const float f = t * 4; const int i = std::min(3, (int)f);
    return lerp(k[i], k[i + 1], f - i);
}
// Signed distances (negative inside).
inline float sdCircle(float x, float y, float cx, float cy, float r) { return std::hypot(x - cx, y - cy) - r; }
inline float sdRoundBox(float x, float y, float cx, float cy, float hx, float hy, float r) {
    const float qx = std::fabs(x - cx) - hx + r, qy = std::fabs(y - cy) - hy + r;
    return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
}
inline float sdEllipse(float x, float y, float cx, float cy, float rx, float ry) {
    // Scaled-circle approximation; exact enough for anti-aliased art at this size.
    const float dx = (x - cx) / rx, dy = (y - cy) / ry, k = std::hypot(dx, dy);
    return (k - 1) * std::min(rx, ry);
}
inline float sdSegment(float x, float y, float ax, float ay, float bx, float by, float r) {
    const float px = x - ax, py = y - ay, vx = bx - ax, vy = by - ay;
    const float h = clamp01((px * vx + py * vy) / (vx * vx + vy * vy));
    return std::hypot(px - vx * h, py - vy * h) - r;
}
inline float cover(float d) { return clamp01(.5f - d); } // 1px anti-aliasing
// Composites a straight-alpha colour over a pixel.
void blend(uint32_t& dst, Col c, float a) {
    if (a <= 0) return;
    const float da = (dst >> 24) / 255.f, oa = a + da * (1 - a);
    if (oa <= 0) return;
    const float dr = (dst >> 16 & 255) / 255.f, dg = (dst >> 8 & 255) / 255.f, db = (dst & 255) / 255.f;
    dst = argbf((c.r * a + dr * da * (1 - a)) / oa, (c.g * a + dg * da * (1 - a)) / oa, (c.b * a + db * da * (1 - a)) / oa, oa);
}

// ------------------------------------------------------------------ procedural art
Image makeWhite() { Image m(16, 16); for (auto& p : m.px) p = 0xFFFFFFFF; return m; }
// Tintable panel fill: white with a soft top light and a darker lower band.
Image makePanel() {
    Image m(48, 48);
    for (int y = 0; y < 48; ++y) for (int x = 0; x < 48; ++x) {
        const float d = sdRoundBox(x + .5f, y + .5f, 24, 24, 23.5f, 23.5f, 10);
        const float v = y / 47.f; float k = 1.0f - .20f * v;
        if (y < 14) k = std::min(1.f, k + .10f * (1 - y / 14.f));
        blend(m.at(x, y), {k, k, k}, cover(d));
    }
    return m;
}
// Gold bevel frame (transparent interior).
Image makeFrame() {
    Image m(48, 48);
    for (int y = 0; y < 48; ++y) for (int x = 0; x < 48; ++x) {
        const float fx = x + .5f, fy = y + .5f;
        const float outer = sdRoundBox(fx, fy, 24, 24, 23.5f, 23.5f, 10), inner = sdRoundBox(fx, fy, 24, 24, 18.5f, 18.5f, 6);
        const float ring = std::max(outer, -inner);
        const float a = cover(ring); if (a <= 0) continue;
        // Bevel: light from the top-left, depth across the ring.
        const float depth = clamp01(-outer / 5.f);                 // 0 outer edge .. 1 inner edge
        float light = .62f + .30f * (1 - fy / 48.f) - .10f * (fx / 48.f);
        light += .18f * std::sin(depth * 3.14159f);
        Col c = goldRamp(light);
        if (-outer < 1.1f || -inner > -1.0f && -inner < 0.9f) c = lerp(c, rgb(70, 38, 4), .75f); // dark rims
        blend(m.at(x, y), c, a);
    }
    return m;
}
Image makeShadow() {
    Image m(64, 64);
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
        const float d = sdRoundBox(x + .5f, y + .5f, 32, 32, 18, 18, 8);
        const float a = d < 0 ? .55f : .55f * std::exp(-(d * d) / (2 * 4.5f * 4.5f));
        blend(m.at(x, y), {0, 0, .03f}, a);
    }
    return m;
}
Image makeGlow() {
    Image m(64, 64);
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
        const float d = sdRoundBox(x + .5f, y + .5f, 32, 32, 18, 18, 8);
        const float a = d < -2 ? 0 : std::exp(-(d * d) / (2 * 4.0f * 4.0f));
        blend(m.at(x, y), rgb(255, 246, 190), a);
    }
    return m;
}
Image makeCross() {
    Image m(64, 64);
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
        const float fx = x + .5f, fy = y + .5f;
        const float d = std::min(sdSegment(fx, fy, 15, 15, 49, 49, 6.5f), sdSegment(fx, fy, 49, 15, 15, 49, 6.5f));
        const float outline = cover(d - 2.5f);
        blend(m.at(x, y), rgb(60, 0, 0), outline);
        const float a = cover(d); if (a <= 0) continue;
        const float hl = clamp01(-d / 6.5f);
        blend(m.at(x, y), lerp(rgb(170, 10, 10), rgb(255, 80, 64), hl * (1 - fy / 80.f)), a);
    }
    return m;
}
Image makeCircle() {
    Image m(32, 32);
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) blend(m.at(x, y), {1, 1, 1}, cover(sdCircle(x + .5f, y + .5f, 16, 16, 14)));
    return m;
}
Image makeRing() {
    Image m(32, 32);
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
        const float d = std::fabs(sdCircle(x + .5f, y + .5f, 16, 16, 12.5f)) - 1.8f;
        blend(m.at(x, y), {1, 1, 1}, cover(d));
    }
    return m;
}
Image makeArrow() {
    Image m(32, 32);
    auto tri = [](float x, float y) { // right-pointing rounded triangle
        const float a = sdSegment(x, y, 9, 6, 25, 16, 0), b = sdSegment(x, y, 25, 16, 9, 26, 0), c = sdSegment(x, y, 9, 26, 9, 6, 0);
        const bool inside = x > 9 && (y - 6) * 16 - (x - 9) * 10 >= 0 && (y - 26) * 16 + (x - 9) * 10 <= 0;
        const float d = std::min(a, std::min(b, c)); return (inside ? -d : d) - 2.5f;
    };
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
        const float d = tri(x + .5f, y + .5f);
        blend(m.at(x, y), rgb(50, 26, 2), cover(d - 2));
        blend(m.at(x, y), goldRamp(.55f + .4f * (1 - y / 32.f)), cover(d));
    }
    return m;
}
// A golden cup with handles, knot, stem and stepped base.
Image makeTrophy() {
    const int W = 192, H = 224; Image m(W, H);
    auto shape = [&](float x, float y, float& light) -> float {
        float d = 1e9f; light = .6f;
        // bowl: lower half of an ellipse from the rim down to the stem
        float bowl = std::max(sdEllipse(x, y, 96, 30, 62, 100), 30 - y);
        bowl = std::max(bowl, y - 130);
        if (bowl < d) { d = bowl; const float hw = std::max(8.f, 62.f * std::sqrt(std::max(0.f, 1 - std::pow((y - 30) / 100.f, 2.f))));
            const float xr = (x - 96) / hw; light = .80f - .55f * std::pow(std::fabs(xr + .25f), 1.6f) + .35f * std::exp(-std::pow((xr + .48f) / .10f, 2.f)); }
        // rim
        const float rim = sdEllipse(x, y, 96, 30, 64, 11);
        if (rim < d) { d = rim; light = .72f + .2f * (1 - (y - 19) / 22.f); }
        // handles (outer arcs)
        for (int side = -1; side <= 1; side += 2) {
            const float cx = 96 + side * 64.f, cy = 70;
            float ring = std::fabs(sdCircle(x, y, cx, cy, 22)) - 6.f;
            ring = std::max(ring, side < 0 ? x - (cx + 6) : (cx - 6) - x);
            if (ring < d) { d = ring; light = .55f + .35f * (1 - (y - 48) / 48.f); }
        }
        const float knot = sdEllipse(x, y, 96, 138, 18, 8);
        if (knot < d) { d = knot; light = .55f + .4f * (1 - std::fabs(x - 92) / 18.f); }
        const float stem = sdRoundBox(x, y, 96, 154, 9, 18, 3);
        if (stem < d) { d = stem; light = .45f + .5f * (1 - std::fabs(x - 93) / 9.f); }
        const float b1 = sdRoundBox(x, y, 96, 178, 32, 8, 4), b2 = sdRoundBox(x, y, 96, 195, 48, 10, 4), b3 = sdRoundBox(x, y, 96, 212, 58, 7, 3);
        if (b1 < d) { d = b1; light = .55f + .35f * (1 - std::fabs(x - 88) / 32.f); }
        if (b2 < d) { d = b2; light = .50f + .38f * (1 - std::fabs(x - 84) / 48.f); }
        if (b3 < d) { d = b3; light = .42f + .38f * (1 - std::fabs(x - 82) / 58.f); }
        return d;
    };
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        float light; const float d = shape(x + .5f, y + .5f, light);
        blend(m.at(x, y), rgb(64, 34, 2), cover(d - 2.2f));
        const float a = cover(d); if (a <= 0) continue;
        Col c = goldRamp(light);
        // inside of the cup visible through the rim
        const float mouth = sdEllipse(x + .5f, y + .5f, 96, 30, 55, 7);
        if (mouth < 0) c = lerp(goldRamp(.30f + .25f * ((y - 23) / 14.f)), c, clamp01(.5f + mouth));
        blend(m.at(x, y), c, a);
    }
    return m;
}
// Left laurel branch (mirrored for the right side).
Image makeLaurel() {
    const int W = 96, H = 192; Image m(W, H);
    auto bez = [](float t, float& x, float& y, float& tx, float& ty) {
        const float x0 = 72, y0 = 186, x1 = -8, y1 = 104, x2 = 62, y2 = 8;
        x = (1 - t) * (1 - t) * x0 + 2 * (1 - t) * t * x1 + t * t * x2; y = (1 - t) * (1 - t) * y0 + 2 * (1 - t) * t * y1 + t * t * y2;
        tx = 2 * (1 - t) * (x1 - x0) + 2 * t * (x2 - x1); ty = 2 * (1 - t) * (y1 - y0) + 2 * t * (y2 - y1);
        const float n = std::hypot(tx, ty); tx /= n; ty /= n;
    };
    struct Leaf { float cx, cy, ax, ay, len, wid; };
    std::vector<Leaf> leaves;
    for (int i = 0; i < 9; ++i) {
        const float t = .06f + i * .108f; float x, y, tx, ty; bez(t, x, y, tx, ty);
        for (int side = -1; side <= 1; side += 2) {
            const float ang = side * .62f; // leaves point forward along the stem, splayed out
            const float ax = tx * std::cos(ang) - ty * std::sin(ang), ay = tx * std::sin(ang) + ty * std::cos(ang);
            const float len = 15.f - i * .45f, wid = 5.6f - i * .15f;
            leaves.push_back({x + ax * len * .95f, y + ay * len * .95f, ax, ay, len, wid});
        }
    }
    float tx, ty, topx, topy; bez(1.0f, topx, topy, tx, ty);
    leaves.push_back({topx + tx * 12, topy + ty * 12, tx, ty, 13, 5});
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        const float fx = x + .5f, fy = y + .5f; float d = 1e9f, light = .6f;
        // stem
        for (int k = 0; k < 24; ++k) { float bx, by, a, b, cx, cy; bez(k / 24.f, bx, by, a, b); bez((k + 1) / 24.f, cx, cy, a, b);
            const float s = sdSegment(fx, fy, bx, by, cx, cy, 2.2f); if (s < d) { d = s; light = .5f; } }
        for (const auto& l : leaves) {
            const float px = fx - l.cx, py = fy - l.cy, u = px * l.ax + py * l.ay, v = -px * l.ay + py * l.ax;
            // pointed leaf: intersection of two offset circles
            const float r = (l.len * l.len + l.wid * l.wid) / (2 * l.wid);
            const float s = std::max(std::hypot(u, v - (r - l.wid)), std::hypot(u, v + (r - l.wid))) - r;
            if (s < d) { d = s; light = .55f + .35f * (v / l.wid) * -1 * .5f + .25f * (u / l.len); }
        }
        blend(m.at(x, y), rgb(64, 34, 2), cover(d - 1.8f));
        blend(m.at(x, y), goldRamp(light), cover(d));
    }
    return m;
}

// ------------------------------------------------------------------ XMF access
uint32_t rd32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
bool readFile(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(path.c_str(), "rb"); if (!f) return false;
    if (std::fseek(f, 0, SEEK_END) != 0) { std::fclose(f); return false; }
    const long n = std::ftell(f); if (n < 56 || n > 32 * 1024 * 1024) { std::fclose(f); return false; }
    std::rewind(f); out.resize((size_t)n); const size_t got = std::fread(out.data(), 1, out.size(), f); std::fclose(f);
    return got == out.size();
}
bool decodeNamed(const std::vector<uint8_t>& bytes, const char* name, Image& out) {
    auto span = [&](uint64_t at, uint64_t n) { return at <= bytes.size() && n <= bytes.size() - at; };
    const uint8_t* p = bytes.data(); if (bytes.size() < 56 || std::memcmp(p, "XMF1", 4)) return false;
    const uint32_t count = rd32(p + 12); const uint64_t tx = 56ull + rd32(p + 36), ids = tx + rd32(p + 40), pixels = ids + 4ull + count * 8ull;
    if (!count || count > 4096 || !span(tx, 4ull + count * 16ull) || !span(ids, 4ull + count * 8ull) || !span(pixels, 0)) return false;
    for (unsigned i = 0; i < count; ++i) {
        const uint64_t entry = tx + 4 + i * 16ull; if (std::memcmp(p + entry + 12, name, 4)) continue;
        const uint64_t header = tx + rd32(p + entry + 4); if (!span(header, 20)) return false;
        const uint64_t data = pixels + rd32(p + header + 4); if (!span(data, 0)) return false;
        const uint32_t fmt = rd32(p + header + 12); const int w = 1 << ((fmt >> 20) & 15), h = 1 << ((fmt >> 24) & 15), code = (fmt >> 8) & 255;
        if (w > 512 || h > 512 || code == 0x0B) return false;
        auto t = tj::assets::DecodeXboxTexture(code, p + data, bytes.size() - (size_t)data, nullptr, w, h);
        if (!t.ok) return false;
        out = Image(w, h); out.px = std::move(t.rgba); return true;
    }
    return false;
}
// Transparent texels take the colour of nearby visible ones, so bilinear/mip
// filtering never pulls dark fringes from the original's transparent RGB.
void bleed(Image& m) {
    std::vector<uint8_t> known(m.px.size());
    for (size_t i = 0; i < m.px.size(); ++i) known[i] = (m.px[i] >> 24) != 0;
    for (int pass = 0; pass < 6; ++pass) {
        std::vector<uint8_t> nextKnown = known; bool any = false;
        for (int y = 0; y < m.h; ++y) for (int x = 0; x < m.w; ++x) {
            const size_t i = (size_t)y * m.w + x; if (known[i]) continue;
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                const int X = x + dx, Y = y + dy; if (X < 0 || Y < 0 || X >= m.w || Y >= m.h) continue;
                const size_t j = (size_t)Y * m.w + X; if (!known[j]) continue;
                const uint32_t c = m.px[j]; r += c >> 16 & 255; g += c >> 8 & 255; b += c & 255; ++n;
            }
            if (n) { m.px[i] = (r / n) << 16 | (g / n) << 8 | (b / n); nextKnown[i] = 1; any = true; }
        }
        known.swap(nextKnown); if (!any) break;
    }
}
// 9-slice corner size (texels) per sprite.
float cornerOf(uint16_t sp) {
    switch (sp) { case SpPanel: case SpFrame: return 16; case SpShadow: case SpGlow: return 24; default: return 0; }
}
} // namespace

tj::assets::DecodedTexture Atlas::Texture() const {
    tj::assets::DecodedTexture t; t.width = w; t.height = h; t.rgba = argb; t.ok = ok; t.hasAlpha = true; t.format = "ARGB"; return t;
}

bool BuildAtlas(const std::string& root, const uint8_t* metrics, size_t size, Atlas& out) {
    out = Atlas{};
    if (!metrics || size != sizeof(Glyph) * 124) return false;
    std::memcpy(out.glyphs.data(), metrics, size);
    struct Item { uint16_t id; Image img; };
    std::vector<Item> items;
    auto add = [&](uint16_t id, Image&& img) { if (img.w && img.h) items.push_back({id, std::move(img)}); };
    add(SpWhite, makeWhite()); add(SpPanel, makePanel()); add(SpFrame, makeFrame()); add(SpShadow, makeShadow());
    add(SpGlow, makeGlow()); add(SpCross, makeCross()); add(SpTrophy, makeTrophy()); add(SpLaurel, makeLaurel());
    add(SpCircle, makeCircle()); add(SpRing, makeRing()); add(SpArrow, makeArrow());
    std::vector<uint8_t> fe, osd, font;
    const bool haveFe = readFile(root + "/GFX/FE/FE.xmf", fe), haveOsd = readFile(root + "/GFX/OSD/OSD.xmf", osd),
               haveFont = readFile(root + "/GFX/SFX/FONT.xmf", font);
    auto named = [&](const std::vector<uint8_t>& file, bool have, const char* name, uint16_t id) {
        Image m; if (have && decodeNamed(file, name, m)) { bleed(m); add(id, std::move(m)); return true; }
        std::printf("[tournament-ui] optional art %s unavailable\n", name); return false;
    };
    static const char* portraits[11] = {"TOM1", "JER1", "SPI1", "BUT1", "NIB1", "DUC1", "TYK1", "EAG1", "MON1", "ROB1", "LIO1"};
    for (unsigned i = 0; i < 11; ++i) named(fe, haveFe, portraits[i], SpPortrait0 + i);
    static const char* icons[kCostumeIcons] = {"COBA", "COBE", "COCA", "COHE", "CONO", "COSC", "COSH", "COWE"};
    for (unsigned i = 0; i < kCostumeIcons; ++i) named(fe, haveFe, icons[i], SpCostume0 + i);
    named(fe, haveFe, "SPRK", SpBurstBlue); named(fe, haveFe, "SPR2", SpBurstGold); named(fe, haveFe, "VERS", SpVersus);
    named(fe, haveFe, "QUES", SpRandom); named(fe, haveFe, "STAR", SpStar);
    named(font, haveFont, "INFI", SpInfinity); named(font, haveFont, "BUTX", SpButtonA); named(font, haveFont, "BUTC", SpButtonB);
    named(font, haveFont, "BUTS", SpButtonX); named(font, haveFont, "BUTT", SpButtonY); named(font, haveFont, "DPAD", SpDpad);
    named(osd, haveOsd, "MED1", SpMedal1); named(osd, haveOsd, "MED2", SpMedal2); named(osd, haveOsd, "MED3", SpMedal3);
    // The fonts are required (glyph metrics index them).
    if (!named(font, haveFont, "FONT", SpFontGold)) return false;
    if (!named(font, haveFont, "FONG", SpFontGrey)) { Image m; decodeNamed(font, "FONT", m); add(SpFontGrey, std::move(m)); }
    for (const auto& g : out.glyphs) if (g.x0 > g.x1 || g.y0 > g.y1 || g.x1 > 256 || g.y1 > 256) return false;
    // Shelf packing, tallest first, 8 texel gutters filled by edge extension.
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.img.h > b.img.h; });
    const int pad = 8, W = 1024; int H = 0;
    struct Place { int x, y; }; std::vector<Place> place(items.size());
    { int x = 0, y = 0, shelf = 0;
      for (size_t i = 0; i < items.size(); ++i) {
          const int iw = items[i].img.w + pad * 2, ih = items[i].img.h + pad * 2;
          if (x + iw > W) { x = 0; y += shelf; shelf = 0; }
          place[i] = {x + pad, y + pad}; x += iw; shelf = std::max(shelf, ih);
      }
      H = y + shelf; }
    int AH = 256; while (AH < H) AH <<= 1;
    if (AH > 2048) return false;
    out.w = W; out.h = AH; out.argb.assign((size_t)W * AH, 0);
    for (size_t i = 0; i < items.size(); ++i) {
        const Image& m = items[i].img; const int px = place[i].x, py = place[i].y;
        for (int y = -pad; y < m.h + pad; ++y) for (int x = -pad; x < m.w + pad; ++x) {
            const int sx = std::clamp(x, 0, m.w - 1), sy = std::clamp(y, 0, m.h - 1);
            uint32_t c = m.px[(size_t)sy * m.w + sx];
            if (x != sx || y != sy) c &= 0x00FFFFFF | (((c >> 24) * (std::abs(x - sx) + std::abs(y - sy) > 1 ? 0u : 1u)) << 24);
            const int X = px + x, Y = py + y; if (X < 0 || Y < 0 || X >= W || Y >= AH) continue;
            out.argb[(size_t)Y * W + X] = c;
        }
        Region& r = out.r[items[i].id];
        r.u0 = (float)px / W; r.v0 = (float)py / AH; r.u1 = (float)(px + m.w) / W; r.v1 = (float)(py + m.h) / AH;
        r.w = m.w; r.h = m.h; r.ok = true;
        if(items[i].id>=SpButtonA&&items[i].id<=SpDpad)r.prompt=MeasurePrompt(m.px.data(),m.w,m.h);
    }
    out.ok = true;
    std::printf("[tournament-ui] atlas %dx%d sprites=%u fonts=%u/%u portraits=%u\n", W, AH, (unsigned)items.size(),
        out.r[SpFontGold].ok, out.r[SpFontGrey].ok, (unsigned)std::count_if(out.r.begin() + SpPortrait0, out.r.begin() + SpPortrait0 + 11, [](const Region& r) { return r.ok; }));
    return true;
}

// ------------------------------------------------------------------ canvas
void Canvas::Emit(const MenuQuad& m) { q.push_back(m); }

void Canvas::Sprite(uint16_t sp, float x, float y, float w, float h, uint32_t argb, float u0, float v0, float u1, float v1, unsigned slot) {
    if (!(argb >> 24) || w <= 0 || h <= 0) return;
    float U0, V0, U1, V1;
    if (slot == kAtlasSlot) {
        if (!a || sp >= SpCount || !a->r[sp].ok) { if (sp == SpWhite || !a) return; sp = SpWhite; u0 = v0 = .25f; u1 = v1 = .75f; }
        const Region& r = a->r[sp];
        if(r.prompt.Valid()&&u0==0&&v0==0&&u1==1&&v1==1){
            const auto box=FitPrompt(x+w*.5f,y+h*.5f,r.prompt,kPromptInkHeight/std::max(.001f,s));
            x=box.x;y=box.y;w=box.w;h=box.h;
        }
        U0 = r.u0 + (r.u1 - r.u0) * u0; U1 = r.u0 + (r.u1 - r.u0) * u1; V0 = r.v0 + (r.v1 - r.v0) * v0; V1 = r.v0 + (r.v1 - r.v0) * v1;
    } else { U0 = u0; V0 = v0; U1 = u1; V1 = v1; }
    // view transform then clip (UVs follow the clipped edges linearly)
    float X0 = x * s + ox, Y0 = y * s + oy, X1 = (x + w) * s + ox, Y1 = (y + h) * s + oy;
    if (X1 <= cx0 || Y1 <= cy0 || X0 >= cx1 || Y0 >= cy1) return;
    { float t0 = U0, t1 = U1; const float a0 = X0, a1 = X1; float b0 = a0, b1 = a1;
      // left/right clip
      if (b0 < cx0) { t0 = U0 + (U1 - U0) * (cx0 - a0) / (a1 - a0); b0 = cx0; }
      if (b1 > cx1) { t1 = U0 + (U1 - U0) * (cx1 - a0) / (a1 - a0); b1 = cx1; }
      X0 = b0; X1 = b1; U0 = t0; U1 = t1; }
    { float t0 = V0, t1 = V1; const float a0 = Y0, a1 = Y1; float b0 = a0, b1 = a1;
      if (b0 < cy0) { t0 = V0 + (V1 - V0) * (cy0 - a0) / (a1 - a0); b0 = cy0; }
      if (b1 > cy1) { t1 = V0 + (V1 - V0) * (cy1 - a0) / (a1 - a0); b1 = cy1; }
      Y0 = b0; Y1 = b1; V0 = t0; V1 = t1; }
    if (X1 - X0 <= 0 || Y1 - Y0 <= 0) return;
    Emit({X0, Y0, X1 - X0, Y1 - Y0, U0, V0, U1, V1, argb, slot});
}

void Canvas::Nine(uint16_t sp, float x, float y, float w, float h, float border, uint32_t argb) {
    if (!a || sp >= SpCount || !a->r[sp].ok) { Rect(x, y, w, h, argb); return; }
    const Region& r = a->r[sp]; const float c = cornerOf(sp);
    if (c <= 0) { Sprite(sp, x, y, w, h, argb); return; }
    const float cu = c / r.w, cv = c / r.h;
    border = std::min(border, std::min(w, h) * .5f);
    const float xs[4] = {x, x + border, x + w - border, x + w}, ys[4] = {y, y + border, y + h - border, y + h};
    const float us[4] = {0, cu, 1 - cu, 1}, vs[4] = {0, cv, 1 - cv, 1};
    for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i)
        Sprite(sp, xs[i], ys[j], xs[i + 1] - xs[i], ys[j + 1] - ys[j], argb, us[i], vs[j], us[i + 1], vs[j + 1]);
}

namespace {
const Glyph* findGlyph(const Atlas* a, unsigned char c) {
    if (!a) return nullptr;
    if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
    for (const auto& g : a->glyphs) if (g.code == c && g.x1 > g.x0 && g.y1 > g.y0) return &g;
    return nullptr;
}
constexpr unsigned char kEmDash = 1;
}

float Canvas::TextWidth(const std::string& str, float scale) const {
    float x = 0;
    for (unsigned char ch : str) {
        if (ch == ' ') { x += 10 * scale; continue; }
        if (ch == kEmDash) { x += 30 * scale; continue; }
        const Glyph* g = findGlyph(a, ch); if (!g) g = findGlyph(a, '?');
        x += g ? (float(g->x1 - g->x0) * .8f + 1.f) * scale : 10 * scale;
    }
    return x;
}

float Canvas::Text(const std::string& str, float x, float y, float scale, uint32_t argb, Align align, bool grey, bool outline) {
    const float width = TextWidth(str, scale);
    if (align == Center) x -= width * .5f; else if (align == Right) x -= width;
    const uint16_t font = grey ? SpFontGrey : SpFontGold;
    if (!a || !a->r[font].ok) return width;
    const Region& r = a->r[font]; const float fw = (float)r.w, fh = (float)r.h;
    auto pass = [&](float dx, float dy, uint32_t color) {
        float cx = x + dx;
        for (unsigned char ch : str) {
            if (ch == ' ') { cx += 10 * scale; continue; }
            if (ch == kEmDash) { // a long dash drawn from the '-' glyph
                if (const Glyph* g = findGlyph(a, '-'))
                    Sprite(font, cx + 2 * scale, y + dy, 26 * scale, float(g->y1 - g->y0) * scale, color, g->x0 / fw + .01f, g->y0 / fh, g->x1 / fw - .01f, g->y1 / fh);
                cx += 30 * scale; continue;
            }
            const Glyph* g = findGlyph(a, ch); if (!g) g = findGlyph(a, '?');
            if (!g) { cx += 10 * scale; continue; }
            const float gw = float(g->x1 - g->x0) * .8f * scale, gh = float(g->y1 - g->y0) * scale;
            Sprite(font, cx, y + dy, gw, gh, color, g->x0 / fw, g->y0 / fh, g->x1 / fw, g->y1 / fh);
            cx += (float(g->x1 - g->x0) * .8f + 1.f) * scale;
        }
    };
    if (outline) {
        const float o = std::max(1.2f, 1.7f * scale);
        const uint32_t dark = (std::min<uint32_t>(argb >> 24, 0xE0u) << 24) | (kNavy & 0xFFFFFF);
        pass(-o, -o, dark); pass(o, -o, dark); pass(-o, o, dark); pass(o, o, dark); pass(0, o * 1.5f, dark);
    }
    pass(0, 0, argb);
    return width;
}

float Canvas::TextFit(const std::string& str, float x, float y, float scale, float maxWidth, uint32_t argb, Align align, bool grey, bool outline) {
    const float w = TextWidth(str, scale);
    if (w > maxWidth && w > 0) { const float k = maxWidth / w; y += 34 * scale * (1 - k) * .5f; scale *= k; }
    return Text(str, x, y, scale, argb, align, grey, outline);
}

// Original menu text: advance = the glyph cell's width (no extra spacing), a space is
// 15 texels, letters kMenuHeight x their cell height; the ink starts at the cell top.
float Canvas::MenuWidth(const std::string& str, float k) const {
    const float sx = kMenuAdvance * k; float x = 0;
    for (unsigned char ch : str) {
        if (ch == ' ') { x += 15 * sx; continue; }
        if (ch == kEmDash) { x += 30 * sx; continue; }
        const Glyph* g = findGlyph(a, ch); if (!g) g = findGlyph(a, '?');
        x += g ? float(g->x1 - g->x0) * sx : 15 * sx;
    }
    return x;
}

float Canvas::MenuText(const std::string& str, float x, float y, float k, uint32_t argb, Align align, bool grey) {
    const float width = MenuWidth(str, k);
    if (align == Center) x -= width * .5f; else if (align == Right) x -= width;
    const uint16_t font = grey ? SpFontGrey : SpFontGold;
    if (!a || !a->r[font].ok) return width;
    const Region& r = a->r[font]; const float fw = (float)r.w, fh = (float)r.h, sx = kMenuAdvance * k, sy = kMenuHeight * k;
    for (unsigned char ch : str) {
        if (ch == ' ') { x += 15 * sx; continue; }
        if (ch == kEmDash) {
            if (const Glyph* g = findGlyph(a, '-'))
                Sprite(font, x + 2 * sx, y, 26 * sx, float(g->y1 - g->y0) * sy, argb, g->x0 / fw + .01f, g->y0 / fh, g->x1 / fw - .01f, g->y1 / fh);
            x += 30 * sx; continue;
        }
        const Glyph* g = findGlyph(a, ch); if (!g) g = findGlyph(a, '?');
        if (!g) { x += 15 * sx; continue; }
        const float gw = float(g->x1 - g->x0) * sx;
        Sprite(font, x, y, gw, float(g->y1 - g->y0) * sy, argb, g->x0 / fw, g->y0 / fh, g->x1 / fw, g->y1 / fh);
        x += gw;
    }
    return width;
}

float Canvas::MenuTextFit(const std::string& str, float x, float y, float k, float maxWidth, uint32_t argb, Align align, bool grey) {
    const float w = MenuWidth(str, k);
    if (w > maxWidth && w > 0) { const float f = maxWidth / w; y += 30 * kMenuHeight * k * (1 - f) * .5f; k *= f; }
    return MenuText(str, x, y, k, argb, align, grey);
}

void Canvas::Backdrop() { Sprite(0, 0, 0, 1280, 720, 0xFFFFFFFF, 0, 0, 1, 1, HostMenuBackdropSlot()); }   // BG1 or BG2 (game theme)

void Canvas::Title(const std::string& title, const std::string& subtitle) {
    // v0.94: titles are not selectable and carry no glow (only the selected row does)
    TextFit(title, 640, 10, 1.45f, 900, kGold, Center);
    if (!subtitle.empty()) TextFit(subtitle, 640, 62, .74f, 900, kGold, Center);
}

void Canvas::Panel(float x, float y, float w, float h, uint32_t fill, bool frame, float radius) {
    const float b = std::min(radius * 1.6f, std::min(w, h) * .5f);
    Nine(SpShadow, x - 6, y - 4, w + 14, h + 14, b + 8, 0xFFFFFFFF);
    Nine(SpPanel, x, y, w, h, b, fill);
    if (frame) Nine(SpFrame, x, y, w, h, b, 0xFFFFFFFF);
}

void Canvas::Focus(float x, float y, float w, float h, float radius) {
    const float k = .55f + .45f * std::sin(float(tick % 60) * (6.2831853f / 60.f));
    const float b = std::min(radius * 2.4f, std::min(w, h) * .5f + 8);
    Nine(SpGlow, x - 10, y - 10, w + 20, h + 20, b + 6, (uint32_t)(0x60 + 0x9F * k) << 24 | 0xFFF4B0);
}

// ------------------------------------------------------------------ colours / names
uint32_t ShadeColor(uint32_t c, float k) {
    auto ch = [&](int s) { return (uint32_t)std::min(255.f, std::max(0.f, float(c >> s & 255) * k)) << s; };
    return (c & 0xFF000000) | ch(16) | ch(8) | ch(0);
}
uint32_t MixColor(uint32_t a, uint32_t b, float t) {
    auto ch = [&](int s) { return (uint32_t)std::lround(float(a >> s & 255) + (float(b >> s & 255) - float(a >> s & 255)) * t) << s; };
    return ch(24) | ch(16) | ch(8) | ch(0);
}
uint32_t Desaturate(uint32_t c, float t) {
    const float r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255, l = r * .3f + g * .59f + b * .11f;
    auto m = [&](float v) { return (uint32_t)std::lround(v + (l - v) * t); };
    return (c & 0xFF000000) | m(r) << 16 | m(g) << 8 | m(b);
}

std::string ParticipantName(const tour::State& t, unsigned p, const Names& n) {
    if (p >= t.participants) return "?";
    const auto& x = t.part[p];
    if (x.name[0]) return std::string(x.name, strnlen(x.name, sizeof x.name));
    if (x.human) return "PLAYER " + std::to_string(tour::HumanNumber(t, p));
    std::string s = "CPU \x01 " + (x.character < 11 ? n.character[x.character] : std::string("?"));
    if (const unsigned d = tour::CpuDuplicateNumber(t.part.data(), t.participants, p)) s += " " + std::to_string(d);
    return s;
}
std::string ParticipantTag(const tour::State& t, unsigned p) {
    if (p >= t.participants) return "";
    return t.part[p].human ? std::to_string(tour::HumanNumber(t, p)) + "P" : "CPU";
}
std::string EntrantName(const tour::State& t, int e, const Names& n) {
    if (e < 0 || e >= t.entrants) return "";
    const auto& x = t.ent[e];
    if (tour::TeamMode(t.set.type) && x.members) return tour::TeamLabel(t.part[x.member[0]].team);
    return x.members ? ParticipantName(t, x.member[0], n) : "?";
}
std::string EntrantTag(const tour::State& t, int e) {
    if (e < 0 || e >= t.entrants) return "";
    const auto& x = t.ent[e]; std::string s;
    for (unsigned k = 0; k < x.members; ++k) { if (k) s += "+"; s += ParticipantTag(t, x.member[k]); }
    return s;
}
uint32_t EntrantColor(const tour::State& t, int e) {
    if (e < 0 || e >= t.entrants) return 0xFF505868;
    return tour::PaletteColor(t.ent[e].color);
}

// Original hint layout (measured): button circle 45 units, label 31 units after it in
// the menu font at 0.75 x, left group from x 91, right group ending at x 1176.
void Hints(Canvas& c, const std::vector<Hint>& hints, float centerY) {
    const bool board = centerY > kMenuHintY + 1;
    constexpr float size = 45.f; // One true button size across settings, achievements and boards.
    float k = board ? .64f : .75f, gap = size * .69f, spacing = 46;
    auto itemW = [&](const Hint& h) { const bool icon = h.button < SpCount && h.button != SpWhite;
        return (icon ? size + gap : 0.f) + c.MenuWidth(h.label, k); };
    auto groupW = [&](uint8_t side) { float w = 0; int n = 0;
        for (const auto& h : hints) if (h.side == side) { w += itemW(h); ++n; }
        return n ? w + spacing * (n - 1) : 0.f; };
    // Fit labels/spacing when busy; never silently shrink the button artwork.
    auto need = [&]() { const float l = groupW(HintLeft), r = groupW(HintRight), m = groupW(HintCenter);
        return l + r + m + (l > 0 && m > 0 ? spacing : 0) + (r > 0 && m > 0 ? spacing : 0) + (l > 0 && r > 0 && m <= 0 ? spacing : 0); };
    for (int pass = 0; pass < 6 && need() > 1176 - 91; ++pass) {
        const float f = std::max(.6f, (1176 - 91) / need() * .995f); k *= f; gap *= f; spacing *= f;
    }
    auto draw = [&](const Hint& h, float x) {
        const bool icon = h.button < SpCount && h.button != SpWhite;
        if (icon) { c.Sprite(h.button, x, centerY - size * .5f, size, size); x += size + gap; }
        c.MenuText(h.label, x, centerY - 30 * kMenuHeight * k * .5f, k, kMenuLabel, Left);
    };
    float x = 91;
    for (const auto& h : hints) if (h.side == HintLeft) { draw(h, x); x += itemW(h) + spacing; }
    x = 1176 - groupW(HintRight);
    for (const auto& h : hints) if (h.side == HintRight) { draw(h, x); x += itemW(h) + spacing; }
    // the centre group is centred on the screen when it fits there, otherwise centred in
    // the room between the corner groups
    const float cw = groupW(HintCenter), lo = 91 + (groupW(HintLeft) > 0 ? groupW(HintLeft) + spacing : 0.f),
                hi = 1176 - (groupW(HintRight) > 0 ? groupW(HintRight) + spacing : 0.f) - cw;
    x = 640 - cw * .5f;
    if (x < lo || x > hi) x = lo <= hi ? std::clamp(x, lo, hi) : (lo + hi) * .5f;
    for (const auto& h : hints) if (h.side == HintCenter) { draw(h, x); x += itemW(h) + spacing; }
}

// ------------------------------------------------------------------ original menu style
// v0.93 margins: titles, rows and notes stay inside x 90..1190, the span of the
// original hint bar (BACK from x 91, SELECT ending at 1176), as on the original screens.
constexpr float kMenuTextWidth = 1100;
void MenuTitle(Canvas& c, const std::string& title) {
    // FIGHT SETTINGS: letters 34 units high from y 109 (1.31 x a row), centred.
    c.MenuTextFit(title, 640, 109, 1.36f, kMenuTextWidth, kMenuLabel, Center);
}

void MenuNote(Canvas& c, const std::string& text, float y, uint32_t argb, float k) {
    c.MenuTextFit(text, 640, y, k, kMenuTextWidth, argb, Center);
}

namespace { float gLastRowCenter = 0, gMenuRowPitch = kMenuPitch; }
float DrawMenu(Canvas& c, const std::vector<Row>& rows, int selected, float top, float bottom, float scale, MenuMotion* motion) {
    if (rows.empty()) { gLastRowCenter = top; return top; }
    const float inkH = 30 * kMenuHeight;  // a row's letters at k = 1 (26 units)
    auto isButton = [&](size_t i) { return rows[i].button || rows[i].value.empty(); };
    std::vector<float> slot(rows.size()); float s = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (i && (rows[i].gapBefore || (isButton(i) && !isButton(i - 1)))) s += 1;
        slot[i] = s; s += 1;
    }
    float pitch = kMenuPitch;
    if (s > 1) pitch = std::min(kMenuPitch, (bottom - top - inkH) / (s - 1));
    pitch = std::max(pitch, kMenuPitch * .7f);
    const float k = std::min(1.f, pitch / kMenuPitch * 1.04f) * scale, maxW = kMenuTextWidth;
    const uint32_t tick = (uint32_t)c.tick;
    const int active = selected >= 0 && selected < (int)rows.size() && rows[selected].enabled ? selected : -1;
    if (motion) MenuMotionUpdate(*motion, active, tick);
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i]; const bool sel = (int)i == active;
        const float cy = top + slot[i] * pitch + inkH * k * .5f;
        const std::string label = isButton(i) ? r.label : r.label + ":";
        const std::string value = isButton(i) ? std::string() : r.value;
        const float grow = motion ? MenuRowScale(*motion, (int)i, tick) : sel ? kMenuSelected : 1.f;
        float kk = k * grow, full = k * kMenuSelected;
        float w = c.MenuWidth(label + value, kk), wFull = c.MenuWidth(label + value, full);
        if (wFull > maxW) { kk *= maxW / wFull; w *= maxW / wFull; wFull = maxW; }
        if (sel) {
            // the original's flare behind the selected row: SPRK stretched about 180
            // units past the text on each side and 88 high, drawn additively with a
            // cyan tint (red untouched). Menu quads are alpha blended, so a cyan colour at
            // 63 % stands in for the additive glow. It sits on the new row at once, at the
            // row's full selected width, and breathes (menu_motion.h).
            const float pulse = motion ? MenuBurstScale(*motion, tick) : 1.f;
            const float bw = std::min((wFull + 360 * k) * pulse, 1240.f), bh = 88 * k * pulse;   // never wider than the screen
            const bool gold = HostMenuBackdropSlot() == 4;   // v0.94: gold flare (SPR2) in the red theme
            c.Sprite(gold ? SpBurstGold : SpBurstBlue, 640 - bw * .5f, cy - bh * .5f, bw, bh, gold ? kMenuGlowGold : kMenuGlowBlue);
        }
        const float y = cy - inkH * kk * .5f;
        float x = 640 - w * .5f;
        x += c.MenuText(label, x, y, kk, r.enabled ? kMenuLabel : 0xFFFFFFFF, Left, !r.enabled);
        if (!value.empty()) c.MenuText(value, x, y, kk, !r.enabled ? 0xFFFFFFFF : r.valueInk ? r.valueInk : kMenuValue, Left, !r.enabled);
    }
    gLastRowCenter = top + slot.back() * pitch + inkH * k * .5f; gMenuRowPitch = pitch;
    return top + slot.back() * pitch + inkH * k;
}

void MenuDescription(Canvas& c, const std::vector<std::string>& lines, const std::vector<uint32_t>& inks, float k) {
    std::vector<size_t> shown; for (size_t i = 0; i < lines.size(); ++i) if (!lines[i].empty()) shown.push_back(i);
    if (shown.empty()) return;
    const float lineH = 30 * kMenuHeight * k, step = 29;
    // v0.94: the lines end just above the hint bar (A BACK / B SELECT), whatever the
    // number of rows; never above the last row's bottom edge
    const float total = step * (shown.size() - 1) + lineH;
    float y = kDescriptionBottom - total;
    const float lastRowBottom = gLastRowCenter + gMenuRowPitch * .55f;
    if (y < lastRowBottom + 6) y = lastRowBottom + 6;
    for (size_t n = 0; n < shown.size(); ++n) {
        const size_t i = shown[n];
        MenuNote(c, lines[i], y + step * n, i < inks.size() ? inks[i] : kMenuLabel, k);
    }
}


// ------------------------------------------------------------------ entrant panel
namespace {
enum SlotState : uint8_t { SlotPending, SlotAdvanced, SlotEliminated, SlotBye, SlotOpen, SlotChampion };
uint16_t portraitOf(const tour::State& t, unsigned p) { return (uint16_t)(SpPortrait0 + (p < t.participants ? std::min<unsigned>(t.part[p].character, 10) : 0)); }
// One portrait, or a team's two overlapping portraits with the first member in front
// (drawn last). Returns the x after the portraits.
float Portraits(Canvas& c, const tour::State& t, const tour::Entrant& ent, float x, float y, float ps, float step, uint32_t tint = 0xFFFFFFFF) {
    if (ent.members < 2) { if (ent.members) c.Sprite(portraitOf(t, ent.member[0]), x, y, ps, ps, tint); return x + ps; }
    c.Sprite(portraitOf(t, ent.member[1]), x + ps * step, y, ps, ps, tint);
    c.Sprite(portraitOf(t, ent.member[0]), x, y, ps, ps, tint);
    return x + ps * step + ps;
}
// Draws one entrant in the original slot-panel style. Effective (on-screen) size
// decides how much text fits: full name and tag, or the tag alone.
void entrantPanel(Canvas& c, const tour::State& t, const Names& n, int e, float x, float y, float w, float h, uint8_t state) {
    const float eff = c.s;
    if (state == SlotBye || state == SlotOpen || e < 0) {
        c.Panel(x, y, w, h, 0xFF1A2558, true, std::min(10.f, h * .25f));
        if (state == SlotBye) c.TextFit("BYE", x + w * .5f, y + h * .5f - 34 * std::min(.6f, h / 70.f) * .5f, std::min(.6f, h / 70.f), w - 12, kGrey, Center, true);
        else c.Sprite(SpRandom, x + w * .5f - h * .35f, y + h * .15f, h * .7f, h * .7f, 0x70FFFFFF);
        return;
    }
    uint32_t fill = EntrantColor(t, e);
    const bool out = state == SlotEliminated;
    if (out) fill = ShadeColor(Desaturate(fill, .55f), .55f);
    const float r = std::min(10.f, h * .25f);
    c.Panel(x, y, w, h, fill, true, r);
    const auto& ent = t.ent[e];
    // portraits (two overlapping for a team)
    const float ps = h - 6; const float px = Portraits(c, t, ent, x + 4, y + 3, ps, .62f, out ? 0xFFA0A0A0 : 0xFFFFFFFF);
    if (out) c.Sprite(SpCross, x + 4 + ps * .12f, y + 3 + ps * .12f, ps * .76f, ps * .76f);
    const float textX = px + 4, room = x + w - textX - 8;
    const std::string name = EntrantName(t, e, n), tag = EntrantTag(t, e);
    const uint32_t ink = out ? kGrey : kGold;
    if (w * eff >= 150 && h * eff >= 34) {
        float scale = std::min(.62f, h / 64.f);
        const float tagW = c.TextWidth(tag, scale * .9f);
        if (c.TextWidth(name, scale) + tagW + 14 <= room) {
            c.Text(name, textX, y + h * .5f - 17 * scale, scale, ink, Left, out);
            c.Text(tag, x + w - 8, y + h * .5f - 17 * scale * .9f, scale * .9f, ink, Right, out);
        } else if (h * eff >= 52) {
            c.TextFit(name, textX, y + h * .5f - 34 * scale * .92f, scale * .9f, room, ink, Left, out);
            c.TextFit(tag, textX, y + h * .5f + 2, scale * .7f, room, ink, Left, out);
        } else c.TextFit(name, textX, y + h * .5f - 17 * scale, scale, room, ink, Left, out);
    } else {
        const float scale = std::min(.75f, h / 44.f);
        c.TextFit(tag, x + w - 6, y + h * .5f - 17 * scale, scale, std::max(10.f, room), ink, Right, out);
    }
}
struct BSlot { float x = 0, y = 0, w = 0, h = 0; int entrant = -1; uint8_t state = SlotOpen; int match = -1; bool right = false; };
struct BLayout {
    int first = -1, count = 0, size = 0, rounds = 0;
    std::vector<std::vector<BSlot>> col; // col[c][i]
    BSlot winner; float pw = 0, ph = 0;
    std::vector<int> matchAt;            // [round offset .. ] -> state match index
    int matchIndex(int round, int k) const { int off = 0; for (int r = 0; r < round; ++r) off += size >> (r + 1); return matchAt[off + k]; }
};
bool collectBracket(const tour::State& t, uint8_t kind, uint8_t group, BLayout& L) {
    for (int m = 0; m < (int)t.match.size(); ++m) {
        const auto& x = t.match[m];
        if (x.kind != kind || x.group != group) continue;
        if (kind == tour::KindPlayoff && x.sides != 2) continue;
        L.matchAt.push_back(m);
    }
    L.count = (int)L.matchAt.size(); L.size = L.count + 1;
    if (L.count < 1 || (L.size & (L.size - 1))) return false;
    L.rounds = 0; while ((1 << L.rounds) < L.size) ++L.rounds;
    return L.size >= 2 && L.size <= 32;
}
void layoutBracket(const tour::State& t, BLayout& L, float top, float bottom) {
    const int S = L.size, R = L.rounds;
    const float H = bottom - top;
    // Panel sizes per bracket size (overview). Columns per side: R-1, finalists at centre.
    float pw, ph, gap;
    switch (S) {
        case 2: pw = 300; ph = 110; gap = 0; break;
        case 4: pw = 260; ph = 96; gap = 0; break;
        case 8: pw = 196; ph = 74; gap = 44; break;
        case 16: pw = 170; ph = 50; gap = 26; break;
        default: pw = 128; ph = 26; gap = 18; break;
    }
    L.pw = pw; L.ph = ph;
    L.col.assign(R + 1, {});
    for (int c = 0; c < R; ++c) L.col[c].resize(S >> c);
    // y positions: column 0 in pairs; deeper columns at the midpoint of their feeders.
    const int perSide0 = S / 2, pairs = std::max(1, perSide0 / 2);
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < perSide0; ++i) {
            auto& sl = L.col[0][side * perSide0 + i];
            float cy;
            if (S == 2) cy = top + H * .5f;
            else { const float pitch = H / pairs; const int p = i / 2; const float within = std::min(pitch * .27f, ph * .5f + std::max(6.f, ph * .12f));
                   cy = top + pitch * (p + .5f) + (i % 2 ? within : -within); }
            sl.y = cy - ph * .5f; sl.right = side == 1;
        }
    for (int c = 1; c < R; ++c)
        for (int i = 0; i < (S >> c); ++i) {
            auto& sl = L.col[c][i]; const auto& a = L.col[c - 1][i * 2]; const auto& b = L.col[c - 1][i * 2 + 1];
            sl.y = (a.y + b.y) * .5f; sl.right = i >= (S >> c) / 2;
        }
    // x positions
    const float margin = 34; // room for the NEXT arrows outside the outer columns
    for (int c = 0; c < R; ++c)
        for (auto& sl : L.col[c]) {
            sl.w = pw; sl.h = ph;
            if (c == R - 1) sl.x = sl.right ? 640 + 8 : 640 - 8 - pw; // finalists side by side
            else { const float x = margin + c * (pw + gap); sl.x = sl.right ? 1280 - x - pw : x; }
        }
    // finalists sit on the centre line between the two semi-final halves
    if (R >= 1 && L.col[R - 1].size() == 2) { for (auto& sl : L.col[R - 1]) sl.y = top + H * .5f - ph * .5f; }
    // entrants and states
    for (int c = 0; c < R; ++c)
        for (int i = 0; i < (S >> c); ++i) {
            auto& sl = L.col[c][i]; const int m = L.matchIndex(c, i / 2); const auto& x = t.match[m];
            sl.match = m; sl.entrant = x.side[i % 2];
            if (sl.entrant < 0) sl.state = x.state == tour::StateBye ? SlotBye : SlotOpen;
            else if (x.state == tour::StateDone || x.state == tour::StateBye) sl.state = x.winner == sl.entrant ? SlotAdvanced : SlotEliminated;
            else sl.state = SlotPending;
        }
    const auto& fin = t.match[L.matchIndex(R - 1, 0)];
    L.winner.entrant = fin.state == tour::StateDone ? fin.winner : -1;
    L.winner.state = L.winner.entrant >= 0 ? SlotChampion : SlotOpen;
}
uint32_t linkColor(uint8_t style) { return style == 1 ? 0xFFF2C640 : style == 2 ? 0xFF8C8C96 : 0xA0B49650; }
} // namespace

int BracketViewCount(const tour::State& t, const BracketOptions& o) {
    BLayout L; if (!collectBracket(t, o.kind, o.group, L)) return 1;
    return L.size >= 16 ? 6 : 1;
}
std::string BracketViewName(const tour::State& t, const BracketOptions& o) {
    BLayout L; if (!collectBracket(t, o.kind, o.group, L)) return "";
    if (o.view <= 0) return "FULL BRACKET";
    static const char* v[] = {"", "LEFT SIDE - TOP", "LEFT SIDE - BOTTOM", "RIGHT SIDE - TOP", "RIGHT SIDE - BOTTOM", "FINALS"};
    return L.size >= 16 ? v[std::min(o.view, 5)] : "FULL BRACKET";
}

void DrawBracket(Canvas& c, const tour::State& t, const Names& n, const BracketOptions& o, float top, float bottom) {
    BLayout L; if (!collectBracket(t, o.kind, o.group, L)) return;
    const float areaTop = top, areaBottom = bottom;
    // Leave room for the trophy and the WINNER panel around the centre line.
    layoutBracket(t, L, areaTop, areaBottom);
    const int S = L.size, R = L.rounds;
    // view transform
    c.Clip(0, areaTop - 6, 1280, areaBottom + 6);
    if (o.view > 0 && S >= 16) {
        float rx, ry, rw, rh; const float midY = (areaTop + areaBottom) * .5f, H = areaBottom - areaTop;
        switch (o.view) {
            case 1: rx = 10; ry = areaTop - 4; rw = 640; rh = H * .5f + 8; break;
            case 2: rx = 10; ry = midY - 4; rw = 640; rh = H * .5f + 8; break;
            case 3: rx = 630; ry = areaTop - 4; rw = 640; rh = H * .5f + 8; break;
            case 4: rx = 630; ry = midY - 4; rw = 640; rh = H * .5f + 8; break;
            default: rx = 300; ry = areaTop + H * .16f; rw = 680; rh = H * .68f; break;
        }
        const float vw = 1260, vh = areaBottom - areaTop + 8;
        const float sc = std::min(vw / rw, vh / rh);
        c.View(sc, 10 + (vw - rw * sc) * .5f - rx * sc, areaTop - 4 + (vh - rh * sc) * .5f - ry * sc);
    }
    const float thick = S >= 32 ? 3 : 4;
    // centre ornaments: trophy above the finalists, WINNER panel below.
    const float midY = (areaTop + areaBottom) * .5f;
    {
        float th = std::min(170.f, (midY - L.ph * .5f - areaTop) * (S >= 16 ? .62f : .9f));
        if (R >= 3) { // stay clear of the innermost bracket columns
            const auto& inner = L.col[R - 2]; const float gapX = inner.back().x - (inner.front().x + inner.front().w) - 28;
            th = std::min(th, gapX * 224.f / 192.f);
        }
        if (th > 40) {
            const float tw = th * 192 / 224.f, ty = midY - L.ph * .5f - th - (S >= 16 ? 14 : 18);
            const bool champ = o.champion && L.winner.entrant >= 0;
            c.Sprite(SpBurstBlue, 640 - th * 1.1f, ty - th * .2f, th * 2.2f, th * 1.4f, champ ? 0x00000000 : 0x90FFFFFF);
            if (champ) c.Sprite(SpBurstGold, 640 - th * 1.0f, ty - th * .25f, th * 2.0f, th * 1.5f, 0xE0FFFFFF);
            c.Sprite(SpTrophy, 640 - tw * .5f, ty, tw, th);
            if (S <= 8) {
                const float lh = th * .78f, lw = lh * .5f;
                c.Sprite(SpLaurel, 640 - tw * .5f - lw - 6, ty + th * .12f, lw, lh);
                c.Sprite(SpLaurel, 640 + tw * .5f + 6, ty + th * .12f, lw, lh, 0xFFFFFFFF, 1, 0, 0, 1);
            }
        }
    }
    // connectors (drawn first, panels on top)
    for (int col = 0; col < R; ++col) {
        const int count = S >> col;
        for (int i = 0; i + 1 < count; i += 2) {
            const BSlot& a = L.col[col][i]; const BSlot& b = L.col[col][i + 1];
            const int m = a.match; const auto& x = t.match[m];
            const bool decided = x.state == tour::StateDone || x.state == tour::StateBye;
            if (col == R - 1) { // final: link between the finalists
                const uint8_t st = decided ? 1 : 0;
                c.HLine(a.x + a.w, b.x, a.y + a.h * .5f, thick, linkColor(st));
                continue;
            }
            const BSlot& tgt = L.col[col + 1][i / 2];
            const bool right = a.right;
            auto style = [&](const BSlot& s) -> uint8_t { if (!decided) return 0; return s.entrant >= 0 && s.entrant == x.winner ? 1 : 2; };
            const float ex = right ? a.x : a.x + a.w;                 // feeder inner edge
            const bool overlap = right ? tgt.x + tgt.w > ex - 10 : tgt.x < ex + 10;
            float xm = overlap ? (right ? std::min(ex - 14, tgt.x + tgt.w * .8f) : std::max(ex + 14, tgt.x + tgt.w * .2f))
                               : (right ? (ex + tgt.x + tgt.w) * .5f : (ex + tgt.x) * .5f);
            const float ty = tgt.y + tgt.h * .5f;
            for (const BSlot* f : {&a, &b}) {
                const uint8_t st = style(*f); const float fy = f->y + f->h * .5f;
                c.HLine(ex, xm, fy, thick, linkColor(st));
                float endY = ty;
                if (overlap) endY = fy < ty ? tgt.y : tgt.y + tgt.h;
                c.VLine(xm, fy, endY + (fy < endY ? thick * .5f : -thick * .5f), thick, linkColor(st));
            }
            if (!overlap) c.HLine(xm, right ? tgt.x + tgt.w : tgt.x, ty, thick, linkColor(decided ? 1 : 0));
            if (x.series && x.state == tour::StatePending) { // series score badge at the junction
                const float bw = 64 / std::max(1.f, S >= 32 ? 1.6f : 1.f), bh = 26 / (S >= 32 ? 1.6f : 1.f);
                c.Panel(xm - bw * .5f, ty - bh * .5f, bw, bh, 0xFF101C48, true, 6);
                c.TextFit(std::to_string(x.winsA) + "-" + std::to_string(x.winsB), xm, ty - bh * .32f, bh / 40.f, bw - 8, kGoldBright, Center);
            }
        }
    }
    // highlight next match: pulsing glow plus an arrow on the outer side of each panel
    if (o.highlight >= 0)
        for (int col = 0; col < R; ++col)
            for (const auto& sl : L.col[col]) if (sl.match == o.highlight && sl.entrant >= 0) {
                c.Focus(sl.x, sl.y, sl.w, sl.h, std::min(10.f, sl.h * .25f));
                const float aw = std::max(14.f, std::min(28.f, sl.h * .6f)), bob = 3.f * std::sin(float(c.tick % 40) * (6.2831853f / 40.f));
                if (sl.right) c.Sprite(SpArrow, sl.x + sl.w + 2 - bob, sl.y + (sl.h - aw) * .5f, aw, aw, 0xFFFFFFFF, 1, 0, 0, 1);
                else c.Sprite(SpArrow, sl.x - aw - 2 + bob, sl.y + (sl.h - aw) * .5f, aw, aw);
            }
    for (int col = 0; col < R; ++col)
        for (const auto& sl : L.col[col]) entrantPanel(c, t, n, sl.entrant, sl.x, sl.y, sl.w, sl.h, sl.state);
    // champion panel
    if (o.champion && L.winner.entrant >= 0) {
        float ww = std::max(300.f, L.pw * 1.5f), wh = std::max(84.f, std::min(110.f, L.ph * 1.4f));
        float wy = std::min(areaBottom - wh - 6, midY + L.ph * .5f + 46), wx = 640 - ww * .5f;
        if (S >= 16) { // no free space below the finalists: celebrate over a veiled bracket
            c.NoView(); c.Rect(0, areaTop - 6, 1280, areaBottom - areaTop + 12, 0xB0060C28);
            ww = 420; wh = 120; wx = 640 - ww * .5f; wy = midY + 20;
            const float th = 190, tw = th * 192 / 224.f;
            c.Sprite(SpBurstBlue, 640 - th * 1.2f, wy - th - 40, th * 2.4f, th * 1.4f, 0x90FFFFFF);
            c.Sprite(SpTrophy, 640 - tw * .5f, wy - th - 16, tw, th);
        }
        c.Sprite(SpBurstGold, wx - 60, wy - 70, ww + 120, wh + 140, 0xD0FFFFFF);
        const float lh = wh * 1.25f, lw = lh * .5f;
        c.Sprite(SpLaurel, wx - lw + 6, wy - wh * .12f, lw, lh);
        c.Sprite(SpLaurel, wx + ww - 6, wy - wh * .12f, lw, lh, 0xFFFFFFFF, 1, 0, 0, 1);
        c.Panel(wx, wy, ww, wh, EntrantColor(t, L.winner.entrant), true, 12);
        const auto& ent = t.ent[L.winner.entrant]; const float ps = wh - 8; const float px = Portraits(c, t, ent, wx + 6, wy + 4, ps, .6f);
        c.TextFit("WINNER", wx + ww - 14, wy + 8, std::min(1.1f, wh / 70.f), ww - (px - wx) - 24, kGold, Right);
        c.TextFit(EntrantName(t, L.winner.entrant, n), wx + ww - 14, wy + wh - 32, .55f, ww - (px - wx) - 24, kGoldBright, Right);
    }
    c.NoView(); c.NoClip();
}

// ------------------------------------------------------------------ league champion
// The League's victory screen, in the style of the Elimination final: the cup in a
// gold burst with laurels, the champion's panel, the final points and the podium.
void DrawLeagueChampion(Canvas& c, const tour::State& t, const Names& n, float top, float bottom) {
    if (!t.complete || t.champion < 0) return;
    const auto rows = tour::Standings(t);
    const float th = std::min(190.f, (bottom - top) * .36f), tw = th * 192 / 224.f, ty = top + 6;
    c.Sprite(SpBurstGold, 640 - th * 1.25f, ty - th * .3f, th * 2.5f, th * 1.6f, 0xE0FFFFFF);
    c.Sprite(SpTrophy, 640 - tw * .5f, ty, tw, th);
    { const float lh = th * .82f, lw = lh * .5f;
      c.Sprite(SpLaurel, 640 - tw * .5f - lw - 8, ty + th * .1f, lw, lh);
      c.Sprite(SpLaurel, 640 + tw * .5f + 8, ty + th * .1f, lw, lh, 0xFFFFFFFF, 1, 0, 0, 1); }
    // champion panel
    const float ww = 560, wh = 118, wx = 640 - ww * .5f, wy = ty + th + 22;
    c.Sprite(SpBurstGold, wx - 50, wy - 50, ww + 100, wh + 100, 0x90FFFFFF);
    { const float lh = wh * 1.2f, lw = lh * .5f;
      c.Sprite(SpLaurel, wx - lw + 4, wy - wh * .1f, lw, lh);
      c.Sprite(SpLaurel, wx + ww - 4, wy - wh * .1f, lw, lh, 0xFFFFFFFF, 1, 0, 0, 1); }
    c.Focus(wx, wy, ww, wh, 12);
    c.Panel(wx, wy, ww, wh, EntrantColor(t, t.champion), true, 12);
    const auto& ent = t.ent[t.champion]; const float ps = wh - 10;
    const float px = Portraits(c, t, ent, wx + 8, wy + 5, ps, .6f);
    const float room = ww - (px - wx) - 26;
    c.TextFit("CHAMPION", wx + ww - 16, wy + 10, .8f, room, kGold, Right);
    c.TextFit(EntrantName(t, t.champion, n), wx + ww - 16, wy + 52, .62f, room, kGoldBright, Right);
    c.TextFit(EntrantTag(t, t.champion), wx + ww - 16, wy + 86, .44f, room, kCream, Right);
    // the champion's final line
    const tour::Standing* champ = nullptr;
    for (const auto& r : rows) if (r.entrant == t.champion) champ = &r;
    float y = wy + wh + 16;
    if (champ) {
        const std::string line = std::to_string(champ->pts) + " PTS   -   KO " + std::to_string(champ->ko) + "   TW " + std::to_string(champ->tw) +
                                 "   D " + std::to_string(champ->d) + "   P " + std::to_string(champ->p) + "   L " + std::to_string(champ->l);
        c.TextFit(line, 640, y, .52f, 900, kCream, Center); y += 34;
    }
    // podium: second and third place
    std::vector<const tour::Standing*> podium;
    for (const auto& r : rows) if (r.entrant != t.champion && podium.size() < 2) podium.push_back(&r);
    const float pw = 400, ph = std::min(64.f, bottom - y - 4);
    if (ph < 40 || podium.empty()) return;
    const float gap = 28, total = podium.size() * pw + (podium.size() - 1) * gap;
    float x = 640 - total * .5f;
    for (size_t i = 0; i < podium.size(); ++i, x += pw + gap) {
        const auto& r = *podium[i];
        c.Panel(x, y, pw, ph, EntrantColor(t, r.entrant), true, 10);
        const unsigned place = (unsigned)std::min<int>(3, std::max<int>(2, r.rank));
        c.Sprite((uint16_t)(SpMedal1 + place - 1), x + 8, y + 3, (ph - 6) * .5f, ph - 6);
        const float qx = Portraits(c, t, t.ent[r.entrant], x + 8 + (ph - 6) * .5f + 6, y + 3, ph - 6, .6f);
        const float ts = std::min(.5f, ph / 90.f);
        c.TextFit(EntrantName(t, r.entrant, n), qx + 8, y + ph * .5f - 17 * ts, ts, x + pw - 90 - (qx + 8), kGold);
        c.Text(std::to_string(r.pts) + " PTS", x + pw - 12, y + ph * .5f - 17 * ts, ts, kCream, Right);
    }
}

// ------------------------------------------------------------------ standings
int StandingsPages(const tour::State& t) { return std::max(1, (t.entrants + 7) / 8); }

void DrawStandings(Canvas& c, const tour::State& t, const Names& n, const StandingsOptions& o, float top, float bottom) {
    const auto rows = tour::Standings(t);
    const int pages = StandingsPages(t), page = std::clamp(o.page, 0, pages - 1);
    const float x0 = 52, x1 = 1228; const float headH = 30;
    const float rowH = std::min(56.f, (bottom - top - headH - 8) / 8.f - 6), gap = 6;
    // columns: PLAYER/TEAM | KO | TW | D | P | L | PTS
    const float colX[6] = {760, 840, 920, 1000, 1080, 1170};
    const char* heads[6] = {"KO", "TW", "D", "P", "L", "PTS"};
    c.Text("PLAYER / TEAM", x0 + 96, top + 2, .52f, kGold);
    for (int i = 0; i < 6; ++i) c.Text(heads[i], colX[i], top + 2, .52f, kGold, Center);
    std::vector<int> tied;
    if (t.playoff == tour::PlayoffFfa || t.playoff == tour::PlayoffBracket)
        for (unsigned m = t.regular; m < t.match.size(); ++m) { const auto& x = t.match[m]; if (x.group != t.playoffGroup) continue;
            for (unsigned k = 0; k < tour::SideCount(x); ++k) if (x.side[k] >= 0) tied.push_back(x.side[k]); }
    for (int i = page * 8; i < std::min<int>((int)rows.size(), page * 8 + 8); ++i) {
        const auto& r = rows[i]; const float y = top + headH + (i - page * 8) * (rowH + gap);
        const bool champ = o.champion && t.complete && r.entrant == t.champion;
        if (champ || r.entrant == o.highlightEntrant) c.Focus(x0, y, x1 - x0, rowH, 10);
        c.Panel(x0, y, x1 - x0, rowH, EntrantColor(t, r.entrant), true, 10);
        // rank: medal for the podium, number otherwise
        const float rs = std::min(.8f, rowH / 54.f);
        // Medals mark the podium once points exist (not a field of shared zeros).
        if (r.rank >= 1 && r.rank <= 3 && (r.pts > 0 || t.complete)) c.Sprite((uint16_t)(SpMedal1 + r.rank - 1), x0 + 14, y + 2, (rowH - 4) * .5f, rowH - 4);
        else c.Text(std::to_string(r.rank), x0 + 30, y + rowH * .5f - 17 * rs, rs, kGold, Center);
        const auto& ent = t.ent[r.entrant]; const float ps = rowH - 6; const float px = Portraits(c, t, ent, x0 + 56, y + 3, ps, .62f);
        std::string name = EntrantName(t, r.entrant, n);
        const float ts = std::min(.62f, rowH / 70.f);
        const float tagX = colX[0] - 52;
        c.TextFit(name, px + 10, y + rowH * .5f - 17 * ts, ts, tagX - (px + 10) - 90, kGold);
        std::string tag = EntrantTag(t, r.entrant);
        if (champ) tag = "CHAMPION"; else if (std::find(tied.begin(), tied.end(), r.entrant) != tied.end() && !t.complete) tag = "PLAYOFF";
        c.TextFit(tag, tagX, y + rowH * .5f - 17 * ts * .85f, ts * .85f, 150, champ ? kGoldBright : kCream, Right);
        const unsigned v[6] = {r.ko, r.tw, r.d, r.p, r.l, r.pts};
        for (int k = 0; k < 6; ++k) c.Text(std::to_string(v[k]), colX[k], y + rowH * .5f - 17 * ts * (k == 5 ? 1.1f : 1.f), ts * (k == 5 ? 1.1f : 1.f), k == 5 ? kGoldBright : kGold, Center);
    }
    if (pages > 1) c.Text("PAGE " + std::to_string(page + 1) + " OF " + std::to_string(pages), x1, bottom - 26, .48f, kCream, Right);
}

// ------------------------------------------------------------------ option rows
void DrawRows(Canvas& c, const std::vector<Row>& rows, int selected, float top, float width, float height, float gap) {
    const float x = 640 - width * .5f;
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i]; const float y = top + i * (height + gap); const bool sel = (int)i == selected;
        if (sel) c.Focus(x, y, width, height, 10);
        uint32_t fill = sel ? 0xFF3A56C8 : 0xFF1C2C7C; if (!r.enabled) fill = 0xFF161E44;
        c.Panel(x, y, width, height, fill, true, 10);
        const float ts = std::min(.66f, height / 66.f), ty = y + height * .5f - 17 * ts;
        const uint32_t ink = r.enabled ? (sel ? kGoldBright : kGold) : kDim;
        if (r.button || r.value.empty()) { c.TextFit(r.label, 640, ty, ts, width - 40, ink, Center, !r.enabled); continue; }
        c.TextFit(r.label, x + 22, ty, ts, width * .48f, ink, Left, !r.enabled);
        const float vx = x + width - 22 - (r.arrows && sel ? 30 : 0);
        c.TextFit(r.value, vx, ty, ts, width * .44f, !r.enabled ? kDim : r.valueInk ? r.valueInk : kCream, Right, !r.enabled);
        if (r.arrows && sel && r.enabled) {
            const float aw = height * .46f, vw = std::min(c.TextWidth(r.value, ts), width * .44f);
            c.Sprite(SpArrow, vx - vw - aw - 8, y + (height - aw) * .5f, aw, aw, 0xFFFFFFFF, 1, 0, 0, 1);
            c.Sprite(SpArrow, x + width - 22 - aw + 4, y + (height - aw) * .5f, aw, aw);
        }
    }
}

// ------------------------------------------------------------------ roster card
void DrawCard(Canvas& c, const tour::State& d, unsigned p, const Names& n, float x, float y, float w, float h,
              bool focusedCard, int focusField, const std::vector<CardField>& fields) {
    if (p >= d.participants) return;
    const auto& part = d.part[p];
    if (focusedCard) c.Focus(x, y, w, h, 12);
    c.Panel(x, y, w, h, tour::PaletteColor(part.color), true, 12);
    // header: name + human/CPU tag
    c.TextFit(ParticipantName(d, p, n), x + w * .5f, y + 12, .66f, w - 24, kGold, Center);
    const float ps = std::min(w - 70, 150.f);
    c.Sprite(SpShadow, x + (w - ps) * .5f - 6, y + 48, ps + 12, ps + 12, 0x80FFFFFF);
    c.Sprite(portraitOf(d, p), x + (w - ps) * .5f, y + 50, ps, ps);
    c.Text(ParticipantTag(d, p), x + 14, y + 52, .62f, part.human ? kGoldBright : kCream);
    float fy = y + 58 + ps;
    const float fh = std::min(50.f, (y + h - 12 - fy) / std::max<size_t>(1, fields.size()));
    for (size_t i = 0; i < fields.size(); ++i) {
        const auto& f = fields[i]; const float ry = fy + i * fh; const bool sel = focusedCard && (int)i == focusField;
        if (sel) { c.Panel(x + 8, ry + 1, w - 16, fh - 2, 0xC0FFFFFF & 0xFF3A56C8, false, 8); c.Nine(SpFrame, x + 8, ry + 1, w - 16, fh - 2, 10, 0xFFFFFFFF); }
        else c.Rect(x + 12, ry + fh - 2, w - 24, 1.5f, 0x50000000);
        // Locked values (e.g. random CPU picks) stay gold but dimmer: the grey font is
        // hard to read on light panels at 720p.
        const uint32_t ink = f.locked ? 0xC8F0C878 : (sel ? kGoldBright : kGold);
        c.Text(f.label, x + 16, ry + fh * .5f - 17 * .46f, .46f, f.locked ? 0xC8FFE9B8 : kCream, Left);
        const bool arrows = sel && !f.locked && f.cycle;
        float vx = x + w - 16 - (arrows ? 22 : 0);
        float vw = c.TextWidth(f.value, .54f); const float maxW = w * .5f; if (vw > maxW) vw = maxW;
        c.TextFit(f.value, vx, ry + fh * .5f - 17 * .54f, .54f, maxW, ink, Right);
        float left = vx - vw - 6;
        if (f.icon >= 0) { const float is = fh - 8; c.Sprite((uint16_t)f.icon, left - is, ry + 4, is, is, f.locked ? 0xD0FFFFFF : 0xFFFFFFFF); left -= is + 4; }
        if (f.swatch) { const float is = fh - 14; c.Sprite(SpCircle, left - is, ry + 7, is, is, f.swatch); c.Sprite(SpRing, left - is - 1, ry + 6, is + 2, is + 2, 0xFFF2C640); left -= is + 4; }
        if (arrows) {
            const float aw = fh * .42f;
            c.Sprite(SpArrow, left - aw - 2, ry + (fh - aw) * .5f, aw, aw, 0xFFFFFFFF, 1, 0, 0, 1);
            c.Sprite(SpArrow, x + w - 14 - aw, ry + (fh - aw) * .5f, aw, aw);
        }
    }
}

// ------------------------------------------------------------------ match intro
void DrawMatchIntro(Canvas& c, const tour::State& t, int m, const Names& n, const MatchIntro& mi, float top) {
    if (m < 0 || m >= (int)t.match.size()) return;
    const auto& x = t.match[m]; const unsigned sides = tour::SideCount(x);
    if (!mi.title.empty()) { c.TextFit(mi.title, 640, top, .9f, 1100, kGold, Center); top += 52; }
    const float pw = sides > 2 ? 270 : 330, ph = 370, gapX = sides > 2 ? 26 : 150;
    const float total = sides * pw + (sides - 1) * gapX, x0 = 640 - total * .5f, y = top;
    for (unsigned s = 0; s < sides; ++s) {
        const int e = x.side[s]; const float px = x0 + s * (pw + gapX);
        c.Panel(px, y, pw, ph, EntrantColor(t, e), true, 14);
        if (e < 0) continue;
        const auto& ent = t.ent[e];
        const float size = ent.members > 1 ? pw * .46f : std::min(pw - 70, 180.f);
        float sx = px + (pw - size * ent.members) * .5f;
        for (unsigned k = 0; k < ent.members && k < 2; ++k) { c.Sprite(portraitOf(t, ent.member[k]), sx, y + 18, size, size); sx += size; }
        c.TextFit(EntrantName(t, e, n), px + pw * .5f, y + 34 + size, .7f, pw - 24, kGold, Center);
        if (ent.members > 1) {
            std::string who; for (unsigned k = 0; k < ent.members; ++k) { if (k) who += " + "; who += ParticipantName(t, ent.member[k], n); }
            c.TextFit(who, px + pw * .5f, y + 74 + size, .42f, pw - 20, kCream, Center);
        } else c.Text(EntrantTag(t, e), px + pw * .5f, y + 74 + size, .5f, kCream, Center);
        if (s < mi.controller.size() && !mi.controller[s].empty() && mi.controller[s] != "CPU") {
            c.Panel(px + 16, y + ph - 52, pw - 32, 40, 0xFF101C48, true, 8);
            c.TextFit(mi.controller[s], px + pw * .5f, y + ph - 44, .48f, pw - 52, kGoldBright, Center);
        }
        if (s + 1 < sides) {
            const float vs = sides > 2 ? 54 : 120;
            c.Sprite(SpVersus, px + pw + (gapX - vs) * .5f, y + ph * .5f - vs * .5f, vs, vs);
        }
    }
    float iy = y + ph + 18;
    if (!mi.series.empty()) { c.TextFit(mi.series, 640, iy, .62f, 1100, kGoldBright, Center); iy += 34; }
    if (!mi.arena.empty()) { c.TextFit(mi.arena, 640, iy, .56f, 1100, kCream, Center); iy += 30; }
    if (!mi.rules.empty()) c.TextFit(mi.rules, 640, iy, .5f, 1100, kCream, Center);
}
} // namespace tj::platform::tui
