// Host-side preview of the v0.91 tournament screens: builds the UI atlas from the
// installed game data, lays out a scene and rasterises its MenuQuads (bilinear,
// straight alpha) to a PAM image. Development aid only; not part of the NRO.
#include "runtime/platform/tour_ui.h"
#include "runtime/platform/host_menu.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>

using namespace tj::platform;
struct Tex { int w = 0, h = 0; const uint32_t* px = nullptr; };
static void raster(std::vector<float>& img, int W, int H, const std::vector<MenuQuad>& qs, const std::map<unsigned, Tex>& tex) {
    const float sx = W / 1280.f, sy = H / 720.f;
    for (const auto& q : qs) {
        auto it = tex.find(q.texture); if (it == tex.end()) continue; const Tex& t = it->second;
        const int x0 = (int)std::floor(q.x * sx), y0 = (int)std::floor(q.y * sy), x1 = (int)std::ceil((q.x + q.w) * sx), y1 = (int)std::ceil((q.y + q.h) * sy);
        const float ca = (q.color >> 24) / 255.f, cr = (q.color >> 16 & 255) / 255.f, cg = (q.color >> 8 & 255) / 255.f, cb = (q.color & 255) / 255.f;
        // texel footprint -> crude mip selection by box-averaging
        const float du = std::fabs(q.u1 - q.u0) * t.w / std::max(1.f, q.w * sx), dv = std::fabs(q.v1 - q.v0) * t.h / std::max(1.f, q.h * sy);
        const int fp = std::max(1, (int)std::floor(std::max(du, dv)));
        for (int y = std::max(0, y0); y < std::min(H, y1); ++y) for (int x = std::max(0, x0); x < std::min(W, x1); ++x) {
            const float px = (x + .5f) / sx, py = (y + .5f) / sy;
            if (px < q.x || px >= q.x + q.w || py < q.y || py >= q.y + q.h) continue;
            const float fu = q.u0 + (q.u1 - q.u0) * (px - q.x) / q.w, fv = q.v0 + (q.v1 - q.v0) * (py - q.y) / q.h;
            float acc[4] = {0, 0, 0, 0}; int n = 0;
            for (int j = 0; j < fp; ++j) for (int i = 0; i < fp; ++i) {
                const float tx = fu * t.w - .5f + (i - (fp - 1) * .5f), ty = fv * t.h - .5f + (j - (fp - 1) * .5f);
                const int ix = (int)std::floor(tx), iy = (int)std::floor(ty); const float ax = tx - ix, ay = ty - iy;
                auto texel = [&](int X, int Y, float* o) { X = std::max(0, std::min(t.w - 1, X)); Y = std::max(0, std::min(t.h - 1, Y));
                    const uint32_t c = t.px[(size_t)Y * t.w + X]; o[0] = (c >> 16 & 255) / 255.f; o[1] = (c >> 8 & 255) / 255.f; o[2] = (c & 255) / 255.f; o[3] = (c >> 24) / 255.f; };
                float a[4], b[4], c[4], d[4]; texel(ix, iy, a); texel(ix + 1, iy, b); texel(ix, iy + 1, c); texel(ix + 1, iy + 1, d);
                for (int k = 0; k < 4; ++k) acc[k] += (a[k] * (1 - ax) + b[k] * ax) * (1 - ay) + (c[k] * (1 - ax) + d[k] * ax) * ay;
                ++n;
            }
            for (float& v : acc) v /= n;
            const float alpha = acc[3] * ca; float* dst = &img[((size_t)y * W + x) * 3];
            dst[0] = dst[0] * (1 - alpha) + acc[0] * cr * alpha; dst[1] = dst[1] * (1 - alpha) + acc[1] * cg * alpha; dst[2] = dst[2] * (1 - alpha) + acc[2] * cb * alpha;
        }
    }
}
int main(int argc, char** argv) {
    if (argc < 5) { std::fprintf(stderr, "usage: preview <gameroot> <glyphs.bin> <scene> <out.pam> [width]\n"); return 2; }
    const std::string root = argv[1]; std::vector<uint8_t> metrics(0x26C);
    FILE* f = std::fopen(argv[2], "rb"); if (!f || std::fread(metrics.data(), 1, metrics.size(), f) != metrics.size()) return 3; std::fclose(f);
    tui::Atlas atlas; if (!tui::BuildAtlas(root, metrics.data(), metrics.size(), atlas)) { std::fprintf(stderr, "atlas failed\n"); return 4; }
    auto bg = LoadNamedMenuTexture(root + "/GFX/FE/BG1.xmf", "BG10");
    std::map<unsigned, Tex> tex; tex[1] = {bg.width, bg.height, bg.rgba.data()}; tex[3] = {atlas.w, atlas.h, atlas.argb.data()};
    const int W = argc > 5 ? std::atoi(argv[5]) : 1280, H = W * 9 / 16;
    tui::Canvas c(&atlas); c.tick = 20;
    extern void PreviewScene(tui::Canvas&, const std::string&);
    PreviewScene(c, argv[3]);
    std::vector<float> img((size_t)W * H * 3, 0.f);
    raster(img, W, H, c.q, tex);
    FILE* o = std::fopen(argv[4], "wb"); std::fprintf(o, "P6\n%d %d\n255\n", W, H);
    for (float v : img) { const int b = (int)std::lround(std::max(0.f, std::min(1.f, v)) * 255); std::fputc(b, o); }
    std::fclose(o);
    std::printf("quads=%zu atlas=%dx%d\n", c.q.size(), atlas.w, atlas.h);
    if (argc > 6) { FILE* a = std::fopen(argv[6], "wb"); std::fprintf(a, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", atlas.w, atlas.h);
        for (uint32_t px : atlas.argb) { unsigned char b[4] = {(unsigned char)(px >> 16), (unsigned char)(px >> 8), (unsigned char)px, (unsigned char)(px >> 24)}; std::fwrite(b, 1, 4, a); } std::fclose(a); }
}
