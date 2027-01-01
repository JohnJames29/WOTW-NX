// v0.92 host tests: block-linear tile agreement (power bar), tournament randomness,
// arena choice without back-to-back repeats, and log checkpoints.
#include "runtime/gfx/dk_tiles.h"
#include "runtime/platform/tournament2.h"
#include "runtime/platform/deferred_log.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
using namespace tj::platform::tour;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// Byte address of texel (x, y) in a block-linear level `w` texels wide (RGBA8),
// block height 2^t GOBs (GOB = 64 bytes x 8 rows).
static uint64_t gob(uint32_t x, uint32_t y, uint32_t w, uint32_t t) {
    const uint32_t xb = x * 4, wg = (w * 4 + 63) / 64, gx = xb / 64, gy = y / 8;
    const uint64_t block = (uint64_t)(gy >> t) * wg + gx;
    const uint32_t in = xb % 64, iy = y % 8;
    return ((block << t) + (gy & ((1u << t) - 1))) * 512 + (in / 32) * 256 + (iy / 2) * 64 + ((in % 32) / 16) * 32 + (iy % 2) * 16 + (in % 16);
}
// Writes a w x h image with the copy engine's block height (deko3d: the layout's
// tile for level 0) and reads it with the texture unit's (shrunk for the level).
// Returns the number of texels that read back wrong.
static unsigned roundTrip(uint32_t w, uint32_t h, uint32_t layoutTile) {
    std::vector<uint32_t> mem(1u << 20, 0xDEADBEEF);
    const uint32_t copyTile = layoutTile, readTile = tj::gfx::ShrinkTileH(layoutTile, h);
    for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w; ++x) mem[gob(x, y, w, copyTile) / 4] = y * 4096 + x;
    unsigned bad = 0;
    for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w; ++x) bad += mem[gob(x, y, w, readTile) / 4] != y * 4096 + x;
    return bad;
}
static void testTiles() {
    std::set<uint32_t> changed;
    for (uint32_t h = 1; h <= 4096; ++h) {
        const uint32_t t = tj::gfx::Level0TileH(h), d = tj::gfx::DekoDefaultTileH(h);
        CHECK(tj::gfx::ShrinkTileH(t, h) == t);              // self-consistent
        if (tj::gfx::ShrinkTileH(d, h) == d) CHECK(t == d);  // deko3d's choice wherever it was already consistent
        if (t != d) changed.insert(h);
    }
    CHECK((changed == std::set<uint32_t>{6, 7, 8}));
    // The power bar (64x8), old layout: of its four 16-texel columns only the first reads
    // back right; the second and fourth read unwritten memory, the third shows texels
    // 16..31 (the screenshot's [ok][garbage][continuation][garbage]). New layout: none.
    CHECK(roundTrip(64, 8, tj::gfx::DekoDefaultTileH(8)) == 64 * 8 * 3 / 4);
    CHECK(roundTrip(64, 8, tj::gfx::Level0TileH(8)) == 0);
    for (uint32_t h : {1u, 2u, 4u, 6u, 7u, 8u, 9u, 12u, 16u, 24u, 32u, 64u, 100u, 128u, 256u})
        for (uint32_t w : {16u, 64u, 128u, 256u}) CHECK(roundTrip(w, h, tj::gfx::Level0TileH(h)) == 0);
    std::printf("tiles: heights changed by the fix = 6, 7, 8; 64x8 old layout wrong texels = %u, new = %u\n",
                roundTrip(64, 8, tj::gfx::DekoDefaultTileH(8)), roundTrip(64, 8, tj::gfx::Level0TileH(8)));
}

static State league(uint32_t seed, unsigned n) {
    Settings s; s.format = FormatPoints; s.difficulty = 1; s.timeLimit = 2;
    std::vector<Participant> r(n);
    for (unsigned i = 0; i < n; ++i) { r[i].character = (uint8_t)(i % 11); r[i].color = (uint8_t)i; }
    State t; Create(t, s, r.data(), n, seed); return t;
}
static void testRandomness() {
    // Simulated results of different tournaments must be independent: with the old
    // linear xorshift seeding, two seeds gave identical or exactly inverted winner
    // patterns for every match.
    unsigned extreme = 0, pairs = 0;
    for (uint32_t k = 1; k <= 60; ++k) {
        State a = league(0x1234567u * k + 17, 16), b = league(0x9E3779B9u * k + 5, 16);
        if (a.match.size() != b.match.size()) continue;
        unsigned same = 0, total = 0;
        for (unsigned m = 0; m < a.match.size(); ++m) {
            const Result ra = SimulateResult(a, (int)m), rb = SimulateResult(b, (int)m);
            same += ra.winnerSide == rb.winnerSide; ++total;
        }
        ++pairs; if (same == 0 || same == total) ++extreme;
    }
    CHECK(pairs == 60 && extreme == 0);
    // Arena choice: uniform over the allowed arenas and never the previous one again.
    std::map<int, unsigned> count; unsigned repeats = 0, picks = 0;
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        State t = league(seed * 2654435761u, 12); t.set.arenaMode = ArenaRandom;
        uint8_t last = kNone;
        for (unsigned m = 0; m < t.match.size(); ++m) {
            const uint8_t a = ChooseArena(t, (int)m, 0x0FFFu & ~(1u << 10), last);
            CHECK(a < kArenas && a != 10);
            repeats += a == last; last = a; ++count[a]; ++picks;
        }
    }
    CHECK(repeats == 0);
    for (auto& kv : count) CHECK(kv.second > picks / 11 / 2 && kv.second < picks / 11 * 2);
    CHECK(count.size() == 11);
    // A single allowed arena is still allowed (nothing else to choose).
    State one = league(7, 4); one.set.arenaMode = ArenaRandom;
    CHECK(ChooseArena(one, 0, 1u << 4, 4) == 4);
    std::printf("randomness: %u seed pairs independent, %u arena picks, 0 back-to-back repeats\n", pairs, picks);
}

static void testCheckpoint() {
    char path[] = "/tmp/v092_logXXXXXX"; const int fd = mkstemp(path); CHECK(fd >= 0);
    FILE* disk = fdopen(fd, "w+");
    {
        tj::platform::DeferredLog log; static char storage[4096];
        CHECK(log.Attach(disk, sizeof storage, storage));
        std::printf("boot line\n"); log.Defer();
        std::printf("gameplay 1\n"); CHECK(log.Checkpoint("menu"));
        for (int i = 0; i < 400; ++i) std::printf("overflow line %03d\n", i); // > capacity: newest kept
        CHECK(log.Checkpoint("home-button"));
        std::printf("after\n"); CHECK(log.Finish());
    }
    std::fflush(disk); std::rewind(disk); std::string text; char buf[4096]; size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, disk)) > 0) text.append(buf, n);
    std::fclose(disk); std::remove(path);
    const size_t boot = text.find("boot line"), g1 = text.find("gameplay 1"), c1 = text.find("checkpoint 1 reason=menu"),
                 last = text.find("overflow line 399"), c2 = text.find("checkpoint 2 reason=home-button"), after = text.find("after"),
                 saved = text.find("[log] RAM saved");
    CHECK(boot != std::string::npos && g1 != std::string::npos && c1 != std::string::npos && last != std::string::npos);
    CHECK(c2 != std::string::npos && after != std::string::npos && saved != std::string::npos);
    CHECK(boot < g1 && g1 < c1 && c1 < last && last < c2 && c2 < after && after < saved);
    CHECK(text.find("RAM overflow: omitted") != std::string::npos);
    CHECK(text.find("checkpoints=2") != std::string::npos);
}

int main() {
    testTiles(); testRandomness(); testCheckpoint();
    if (failures) { std::fprintf(stderr, "v092: %d failure(s)\n", failures); return 1; }
    std::fprintf(stderr, "v092: all tests passed\n"); return 0;
}
