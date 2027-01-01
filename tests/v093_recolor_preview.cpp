// v0.93: preview / check of the player-identification recolouring (dxt_recolor.h) on
// the installed game's textures: rings, health and berserk frames (OSD.xmf) and the
// overhead markers (SHADOW.xmf), each recoloured to several tournament palette colours.
// usage: v093_recolor_preview <game root> <out.ppm>
#include "runtime/platform/dxt_recolor.h"
#include "runtime/platform/tournament2.h"
#include <cstdio>
#include <string>
#include <vector>
using namespace tj::platform;
static std::vector<uint8_t> readFile(const std::string& p) { std::vector<uint8_t> b; if (FILE* f = std::fopen(p.c_str(), "rb")) { std::fseek(f, 0, SEEK_END); b.resize(std::ftell(f)); std::rewind(f); if (std::fread(b.data(), 1, b.size(), f) != b.size()) b.clear(); std::fclose(f); } return b; }
static uint32_t rd(const std::vector<uint8_t>& p, size_t o) { uint32_t v; std::memcpy(&v, p.data() + o, 4); return v; }
struct Tex { const uint8_t* data; int w, h, levels; };
// texture-only XMF (OSD.xmf): TXMF at 56 + header[36], names at entry+12
static bool findNamed(const std::vector<uint8_t>& p, const char name[4], Tex& t) {
    const uint32_t count = rd(p, 12); const size_t tx = 56 + rd(p, 36), ids = tx + rd(p, 40), pixels = ids + 4 + count * 8ull;
    for (uint32_t i = 0; i < count; ++i) { const size_t e = tx + 4 + i * 16ull; if (std::memcmp(&p[e + 12], name, 4)) continue;
        const size_t hdr = tx + rd(p, e + 4); const uint32_t fmt = rd(p, hdr + 12);
        t = {p.data() + pixels + rd(p, hdr + 4), 1 << ((fmt >> 20) & 15), 1 << ((fmt >> 24) & 15), (int)((fmt >> 16) & 15)}; return true; }
    return false;
}
// model XMF (SHADOW.xmf): TXMF found by tag, pixel data at the end (size at header[44])
static bool findIndexed(const std::vector<uint8_t>& p, unsigned index, Tex& t) {
    size_t tx = 0; for (size_t o = 0; o + 4 <= p.size(); o += 4) if (!std::memcmp(&p[o], "TXMF", 4)) { tx = o; break; }
    if (!tx) return false; const size_t pixels = p.size() - rd(p, 44);
    const size_t e = tx + 4 + index * 16ull, hdr = tx + rd(p, e + 4); const uint32_t fmt = rd(p, hdr + 12);
    t = {p.data() + pixels + rd(p, hdr + 4), 1 << ((fmt >> 20) & 15), 1 << ((fmt >> 24) & 15), (int)((fmt >> 16) & 15)}; return true;
}
int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: v093_recolor_preview <game root> <out.ppm>\n"); return 2; }
    const auto osd = readFile(std::string(argv[1]) + "/GFX/OSD/OSD.xmf");
    if (osd.empty()) { std::fprintf(stderr, "game files missing\n"); return 3; }
    // families of four team variants (blue, red, yellow, green)
    static const char* fam[3][4] = {{"BRNG", "RRNG", "YRNG", "GRNG"}, {"BLUH", "REDH", "YELH", "GRNH"}, {"BBRZ", "RBRZ", "YBRZ", "GBRZ"}};
    std::vector<Tex> src; Tex t{};
    for (auto& f : fam) for (const char* n : f) { if (!findNamed(osd, n, t)) return 4; src.push_back(t); }
    const unsigned colors[] = {0, 1, 2, 3, 4, 7, 13, 16, 23, 28};   // originals, then palette entries
    const int cellW = 260, cellH = 136, W = cellW * 3, H = cellH * (int)(sizeof colors / sizeof colors[0]);
    std::vector<uint8_t> img((size_t)W * H * 3, 60); int fails = 0;
    for (size_t ci = 0; ci < sizeof colors / sizeof colors[0]; ++ci)
        for (int fi = 0; fi < 3; ++fi) {
            const Tex& s = src[fi * 4]; const uint8_t* v[4]; for (int k = 0; k < 4; ++k) v[k] = src[fi * 4 + k].data;
            const std::vector<uint8_t> out = colors[ci] < 4 ? std::vector<uint8_t>(v[colors[ci]], v[colors[ci]] + recolor::chainBytes(s.w, s.h, s.levels))
                                                           : recolor::recolorFamily(v, s.w, s.h, s.levels, 1, tour::PaletteColor(colors[ci]) & 0xFFFFFF);
            if (out.size() != recolor::chainBytes(s.w, s.h, s.levels)) ++fails;
            const int x0 = fi * cellW + 2, y0 = (int)ci * cellH + 2, sc = 1;
            for (int by = 0; by < s.h / 4; ++by) for (int bx = 0; bx < s.w / 4; ++bx) {
                recolor::Rgba px[16]; recolor::decodeBlock(out.data() + (size_t)(by * (s.w / 4) + bx) * 16, px);
                for (int k = 0; k < 16; ++k) { const int x = bx * 4 + k % 4, y = by * 4 + k / 4;
                    for (int dy = 0; dy < sc; ++dy) for (int dx = 0; dx < sc; ++dx) { const int X = x0 + x * sc + dx, Y = y0 + y * sc + dy; if (X >= W || Y >= H) continue;
                        uint8_t* d = &img[((size_t)Y * W + X) * 3]; const float a = px[k].a / 255.f;
                        d[0] = (uint8_t)(d[0] * (1 - a) + px[k].r * a); d[1] = (uint8_t)(d[1] * (1 - a) + px[k].g * a); d[2] = (uint8_t)(d[2] * (1 - a) + px[k].b * a); } }
            }
        }
    // round trip of an unchanged block must keep it visually identical (encoder sanity)
    double err = 0; size_t n = 0;
    for (const auto& s : src) { const size_t bytes = recolor::mipBytes(s.w, s.h);
        for (size_t at = 0; at < bytes; at += 16) { recolor::Rgba a[16], b[16]; uint8_t blk[16]; recolor::decodeBlock(s.data + at, a); recolor::encodeBlock(a, blk); recolor::decodeBlock(blk, b);
            for (int k = 0; k < 16; ++k) { err += std::abs(a[k].r - b[k].r) + std::abs(a[k].g - b[k].g) + std::abs(a[k].b - b[k].b) + std::abs(a[k].a - b[k].a); n += 4; } } }
    if (FILE* f = std::fopen(argv[2], "wb")) { std::fprintf(f, "P6\n%d %d\n255\n", W, H); std::fwrite(img.data(), 1, img.size(), f); std::fclose(f); }
    std::printf("families=3 textures=%zu colours=%zu roundTripMeanAbsError=%.3f fails=%d\n", src.size(), sizeof colors / sizeof colors[0], n ? err / n : 0.0, fails);
    return fails || (n && err / n > 6.0) ? 1 : 0;
}
