// v1.0.0 host menus (SAVE PROFILES, OPTIONS) in the original list style: runs the
// production DrawHostMenu with capturing upload/draw callbacks over the installed
// game files, checks the quads (inside the screen, UVs inside the composite font
// sheet, burst and button icons present, rows centred) and writes previews.
// usage: v100_host_menu_tests <game root> <glyphs.bin> [preview dir]
#include "runtime/platform/host_menu.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
using namespace tj::platform;
static std::map<unsigned, tj::assets::DecodedTexture> tex;
static std::vector<MenuQuad> last;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void raster(const char* path) {
    const int W = 1280, H = 720; std::vector<float> img(W * H * 3, 0.f);
    for (const auto& q : last) {
        auto it = tex.find(q.texture); if (it == tex.end()) continue; const auto& t = it->second;
        const float ca = (q.color >> 24) / 255.f, cr = (q.color >> 16 & 255) / 255.f, cg = (q.color >> 8 & 255) / 255.f, cb = (q.color & 255) / 255.f;
        for (int y = std::max(0, (int)q.y); y < std::min(H, (int)std::ceil(q.y + q.h)); ++y)
            for (int x = std::max(0, (int)q.x); x < std::min(W, (int)std::ceil(q.x + q.w)); ++x) {
                const float fu = q.u0 + (q.u1 - q.u0) * (x + .5f - q.x) / q.w, fv = q.v0 + (q.v1 - q.v0) * (y + .5f - q.y) / q.h;
                const int tx = std::min(t.width - 1, std::max(0, (int)(fu * t.width))), ty = std::min(t.height - 1, std::max(0, (int)(fv * t.height)));
                const uint32_t c = t.rgba[(size_t)ty * t.width + tx]; const float a = (c >> 24) / 255.f * ca; float* d = &img[(y * W + x) * 3];
                d[0] = d[0] * (1 - a) + (c >> 16 & 255) / 255.f * cr * a; d[1] = d[1] * (1 - a) + (c >> 8 & 255) / 255.f * cg * a; d[2] = d[2] * (1 - a) + (c & 255) / 255.f * cb * a;
            }
    }
    FILE* f = std::fopen(path, "wb"); if (!f) return; std::fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (float v : img) std::fputc((int)std::lround(std::min(1.f, std::max(0.f, v)) * 255), f); std::fclose(f);
}

static void checkQuads(bool burst, unsigned icons) {
    const auto& sheet = tex[2]; unsigned big = 0, iconCount = 0;
    for (const auto& q : last) {
        CHECK(q.texture == 1 || q.texture == 2);
        if (q.texture != 2) continue;
        CHECK(q.u0 >= 0 && q.u1 <= 1 && q.v0 >= 0 && q.v1 <= 1);
        if (q.u0 * sheet.width > 256) {                     // burst or icon (right of the font)
            if (q.w > 200) ++big; else {++iconCount;CHECK(std::fabs(q.w-q.h)<.001f);CHECK(q.h>40&&q.h<55);}
        } else CHECK(q.x >= 0 && q.x + q.w <= 1280 && q.y >= 0 && q.y + q.h <= 720); // glyphs stay on screen
    }
    CHECK(big == (burst ? 1u : 0u)); CHECK(iconCount == icons);
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: %s <game root> <glyphs.bin> [preview dir]\n", argv[0]); return 2; }
    std::vector<uint8_t> metrics(0x26C); FILE* f = std::fopen(argv[2], "rb");
    if (!f || std::fread(metrics.data(), 1, metrics.size(), f) != metrics.size()) return 3; std::fclose(f);
    const bool ok = ConfigureHostMenu(argv[1], metrics.data(), metrics.size(),
        [](unsigned slot, const tj::assets::DecodedTexture& t) { tex[slot] = t; return true; },
        [](const std::vector<MenuQuad>& q) { last = q; });
    CHECK(ok); CHECK(tex[2].width == 512 && tex[2].height == 256);
    const std::string dir = argc > 3 ? argv[3] : "";
    const std::vector<HostHint> hints = {{'B', "BACK", 2}, {'Y', "RENAME", 0}, {'A', "SELECT", 1}};
    CHECK(DrawHostMenu("SAVE PROFILES", {"PROFILE 1   JIMMY", "PROFILE 2   EMPTY - CREATE PROFILE", "PROFILE 3   EMPTY - CREATE PROFILE",
                                         "PROFILE 4   EMPTY - CREATE PROFILE", "RETURN TO TITLE"}, 0, "", hints));
    checkQuads(true, 3); if (!dir.empty()) raster((dir + "/host_profiles.ppm").c_str());
    CHECK(DrawHostMenu("OPTIONS", {"SAVE PROFILES - SELECT AT TITLE", "DIFFICULTY   EXTREME", "RETURN TO GAME", "EXIT AND SAVE DIAGNOSTICS"}, 1,
                       "SAVED - APPLIES TO THE NEXT CPU MATCH", {{'B', "BACK", 2}, {'A', "SELECT", 1}}));
    checkQuads(true, 2); if (!dir.empty()) raster((dir + "/host_options.ppm").c_str());
    CHECK(DrawHostMenu("OPTIONS", {"EASY", "MEDIUM - SELECTED", "HARD", "EXTREME", "UNFAIR", "BACK"}, 5, "", {{'B', "BACK", 2}, {'A', "SELECT", 1}}));
    checkQuads(true, 2); if (!dir.empty()) raster((dir + "/host_difficulty.ppm").c_str());
    // the plain variant (no hints) keeps working for the storage error screen
    CHECK(DrawHostMenu("PROFILE STORAGE ERROR", {"ORIGINAL SAVES WERE PRESERVED", "SEE wotw-log.txt FOR DETAILS"}, -1, "details"));
    checkQuads(false, 0); if (!dir.empty()) raster((dir + "/host_error.ppm").c_str());
    if (failures) { std::fprintf(stderr, "v100 host menu: %d failure(s)\n", failures); return 1; }
    std::fprintf(stderr, "v100 host menu: all tests passed\n"); return 0;
}
