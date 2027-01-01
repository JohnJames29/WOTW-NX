// v0.93: in-match player identification in the tournament colours (included by main.cpp
// before tournament_guest.inc).
//
// The original game identifies a fighter by its team setting (fighter+0x7022, the slot
// index in Melee, the side in Team/Tag):
//   - overhead number markers: SHADOW model vertex colours set at match build
//     (0x3D960 -> 0x7DB00) from the RGB table at 0x174C74 (3 bytes per team);
//   - the 1P..4P labels: tint table 0x178A38 (r, g, b, a, 0..128 scale, 16 bytes per team);
//   - portrait rings, health frames and berserk frames: per-team OSD.xmf textures
//     (BRNG/RRNG/YRNG/GRNG, BLUH/REDH/YELH/GRNH, BBRZ/RBRZ/YBRZ/GBRZ).
// For a tournament match the tables are set before the match is built and the three
// texture families are rewritten in guest memory once the match is running: a team
// whose tournament colour is one of the four originals gets that original's art, any
// other colour is recoloured from the art itself (only the pixels that differ between
// the four originals change). Everything is put back when the game returns to the
// front end, and only where the bytes are still the ones written here.
// (dxt_recolor.h and tournament2.h are included at the top of main.cpp)

namespace {
constexpr uint32_t kMarkerTable = 0x174C74, kTintTable = 0x178A38;
constexpr uint8_t kMarkerOriginal[12] = {0x20, 0x20, 0x9E, 0x9E, 0x20, 0x20, 0xC8, 0xA0, 0x0C, 0x20, 0x96, 0x20};
constexpr uint32_t kTintOriginal[16] = {32, 32, 128, 128, 128, 32, 32, 128, 128, 120, 32, 128, 32, 128, 32, 128};
struct ColorFamily { const char* name[4]; int w = 0, h = 0, levels = 0; uint32_t fileOffset[4]{}; size_t bytes = 0; };
struct ColorWrite { uint32_t addr = 0; std::vector<uint8_t> original, written; };
struct PlayerColors {
    bool loaded = false, loadFailed = false, tables = false, textures = false;
    int8_t colorOfTeam[4] = {-1, -1, -1, -1};
    uint8_t markerWritten[12]{}; uint32_t tintWritten[16]{};
    std::vector<uint8_t> osd; uint32_t pixelBase = 0;
    ColorFamily family[3] = {{{"BRNG", "RRNG", "YRNG", "GRNG"}}, {{"BLUH", "REDH", "YELH", "GRNH"}}, {{"BBRZ", "RBRZ", "YBRZ", "GBRZ"}}};
    int64_t guestDelta = 0; bool haveDelta = false;      // guest address - file offset of the loaded OSD pixels
    std::vector<ColorWrite> writes; unsigned tries = 0; uint32_t nextTry = 0;
} gPlayerColors;

uint32_t pcRead32(const std::vector<uint8_t>& p, size_t o) { uint32_t v = 0; if (o + 4 <= p.size()) std::memcpy(&v, p.data() + o, 4); return v; }
bool pcLoadOsd() {
    auto& c = gPlayerColors; if (c.loaded) return true; if (c.loadFailed) return false;
    c.loadFailed = true;
    FILE* f = std::fopen((std::string(gAssetRoot) + "/GFX/OSD/OSD.xmf").c_str(), "rb"); if (!f) { std::printf("[player-colors] OSD.xmf not found\n"); return false; }
    std::fseek(f, 0, SEEK_END); const long n = std::ftell(f); std::rewind(f);
    if (n < 64 || n > (8 << 20)) { std::fclose(f); return false; }
    c.osd.resize((size_t)n); const bool ok = std::fread(c.osd.data(), 1, c.osd.size(), f) == c.osd.size(); std::fclose(f); if (!ok || std::memcmp(c.osd.data(), "XMF1", 4)) return false;
    const auto& p = c.osd; const uint32_t count = pcRead32(p, 12); const size_t tx = 56 + pcRead32(p, 36), ids = tx + pcRead32(p, 40), pixels = ids + 4 + count * 8ull;
    if (!count || count > 4096 || tx + 4 + count * 16ull > p.size() || pixels > p.size()) return false;
    c.pixelBase = (uint32_t)pixels;
    for (auto& fam : c.family) for (int v = 0; v < 4; ++v) {
        bool found = false;
        for (uint32_t i = 0; i < count && !found; ++i) { const size_t e = tx + 4 + i * 16ull; if (std::memcmp(&p[e + 12], fam.name[v], 4)) continue;
            const size_t hdr = tx + pcRead32(p, e + 4); const uint32_t fmt = pcRead32(p, hdr + 12);
            const int w = 1 << ((fmt >> 20) & 15), h = 1 << ((fmt >> 24) & 15), levels = (int)((fmt >> 16) & 15);
            if (((fmt >> 8) & 255) != 0x0F || !levels) return false;
            if (v == 0) { fam.w = w; fam.h = h; fam.levels = levels; fam.bytes = ::tj::platform::recolor::chainBytes(w, h, levels); }
            else if (w != fam.w || h != fam.h || levels != fam.levels) return false;
            fam.fileOffset[v] = (uint32_t)(pixels + pcRead32(p, hdr + 4)); if (fam.fileOffset[v] + fam.bytes > p.size()) return false; found = true; }
        if (!found) { std::printf("[player-colors] OSD.xmf has no %.4s\n", fam.name[v]); return false; }
    }
    c.loaded = true; c.loadFailed = false; return true;
}
const uint8_t* pcVariant(const ColorFamily& f, int v) { return gPlayerColors.osd.data() + f.fileOffset[v]; }
// Finds where the game loaded OSD.xmf's pixel data (one block, file order): the first
// ring is looked for at 128-byte steps over guest memory, then every texture of the
// three families must match at the same offset.
bool pcLocate() {
    auto& c = gPlayerColors; const auto& ring = c.family[0];
    auto matchesAt = [&](int64_t delta) {
        for (const auto& f : c.family) for (int v = 0; v < 4; ++v) {
            const int64_t at = (int64_t)f.fileOffset[v] + delta; if (at <= 0 || at > 0x0FFFFFFF) return false;
            const void* g = ::tj::engine::GuestPtrRawConst((uint32_t)at, f.bytes); if (::tj::engine::GuestMemoryFaultPending() || !g) return false;
            if (std::memcmp(g, pcVariant(f, v), f.bytes)) return false; }
        return true; };
    if (c.haveDelta && matchesAt(c.guestDelta)) return true;
    // needle: the ring's middle 64 bytes (opaque, unlike the transparent corners)
    const uint32_t needleOff = (uint32_t)(ring.bytes / 2) & ~15u; const uint8_t* needle = pcVariant(ring, 0) + needleOff; uint64_t first; std::memcpy(&first, needle, 8);
    const uint32_t base = ::tj::engine::g_gmFastBase, size = ::tj::engine::g_gmFastSize; const uint8_t* host = ::tj::engine::g_gmFastHost;
    if (!host || size < 0x100000) return false;
    const uint32_t lead = (ring.fileOffset[0] - c.pixelBase + needleOff) & 0x7F;   // the block's position within a 128-byte step
    for (uint32_t off = lead; off + 64 <= size; off += 0x80) {
        uint64_t v; std::memcpy(&v, host + off, 8); if (v != first || std::memcmp(host + off, needle, 64)) continue;
        const int64_t delta = (int64_t)(base + off) - (int64_t)(ring.fileOffset[0] + needleOff);
        if (matchesAt(delta)) { c.guestDelta = delta; c.haveDelta = true; return true; }
    }
    return false;
}
void pcMarker(unsigned color, uint8_t out[3]) {
    if (color < 4) { std::memcpy(out, kMarkerOriginal + color * 3, 3); return; }
    const uint32_t rgb = ::tj::platform::tour::PaletteColor(color); out[0] = (uint8_t)(rgb >> 16); out[1] = (uint8_t)(rgb >> 8); out[2] = (uint8_t)rgb;
}
void pcTint(unsigned color, uint32_t out[4]) {
    if (color < 4) { std::memcpy(out, kTintOriginal + color * 4, 16); return; }
    const uint32_t rgb = ::tj::platform::tour::PaletteColor(color);
    for (int k = 0; k < 3; ++k) out[k] = 16 + ((rgb >> (16 - 8 * k)) & 255) * 112 / 255;
    out[3] = 128;
}
}  // namespace

// Before the match is built: which tournament colour each team setting shows.
static void playerColorsBegin(const int8_t colorOfTeam[4]) {
    auto& c = gPlayerColors; std::memcpy(c.colorOfTeam, colorOfTeam, 4); c.textures = false; c.tries = 0; c.nextTry = 0; c.writes.clear();
    uint8_t marker[12]; uint32_t tint[16];
    const bool original = probeGuest(kMarkerTable, marker, 12) && probeGuest(kTintTable, tint, 64) && !std::memcmp(marker, kMarkerOriginal, 12) && !std::memcmp(tint, kTintOriginal, 64);
    if (!original) { std::printf("[player-colors] tables are not the original ones; colours left unchanged\n"); c.tables = false; return; }
    for (unsigned t = 0; t < 4; ++t) { const unsigned color = colorOfTeam[t] >= 0 ? (unsigned)colorOfTeam[t] : t; pcMarker(color, marker + t * 3); pcTint(color, tint + t * 4); }
    c.tables = guestWrite(kMarkerTable, marker, 12) && guestWrite(kTintTable, tint, 64);
    std::memcpy(c.markerWritten, marker, 12); std::memcpy(c.tintWritten, tint, 64);
    std::printf("[player-colors] f=%u tables set colours=%d/%d/%d/%d ok=%u\n", gSwapCount, colorOfTeam[0], colorOfTeam[1], colorOfTeam[2], colorOfTeam[3], c.tables);
}
// While the match runs: rewrite the HUD art once it is in guest memory.
static void playerColorsFrame() {
    auto& c = gPlayerColors; if (c.textures || !c.tables || gSwapCount < c.nextTry || c.tries >= 40) return;
    bool needed = false; for (unsigned t = 0; t < 4; ++t) needed |= c.colorOfTeam[t] >= 0 && (unsigned)c.colorOfTeam[t] != t;
    if (!needed) { c.textures = true; return; }
    ++c.tries; c.nextTry = gSwapCount + 15;
    if (!pcLoadOsd()) { c.tries = 40; return; }
    const uint64_t t0 = armGetSystemTick();
    if (!pcLocate()) { if (c.tries == 40) std::printf("[player-colors] HUD art not found in guest memory; HUD keeps the original colours\n"); return; }
    unsigned written = 0;
    for (const auto& f : c.family) {
        const uint8_t* v[4] = {pcVariant(f, 0), pcVariant(f, 1), pcVariant(f, 2), pcVariant(f, 3)};
        for (unsigned t = 0; t < 4; ++t) {
            const int color = c.colorOfTeam[t]; if (color < 0 || (unsigned)color == t) continue;
            ColorWrite w; w.addr = (uint32_t)((int64_t)f.fileOffset[t] + c.guestDelta); w.original.assign(v[t], v[t] + f.bytes);
            w.written = color < 4 ? std::vector<uint8_t>(v[color], v[color] + f.bytes)
                                  : ::tj::platform::recolor::recolorFamily(v, f.w, f.h, f.levels, 1, ::tj::platform::tour::PaletteColor((unsigned)color) & 0xFFFFFF);
            if (w.written.size() != f.bytes || !guestWrite(w.addr, w.written.data(), w.written.size())) continue;
            c.writes.push_back(std::move(w)); ++written;
        }
    }
    ++gTextureMutationEpoch; c.textures = true;
    std::printf("[player-colors] f=%u HUD art recoloured textures=%u delta=%llX ms=%.1f\n", gSwapCount, written, (unsigned long long)c.guestDelta,
                (armGetSystemTick() - t0) * 1000.0 / armGetSystemTickFreq());
}
// Back in the front end (or the match was cancelled): the originals again.
static void playerColorsRestore(const char* why) {
    auto& c = gPlayerColors; unsigned restored = 0, skipped = 0;
    for (auto& w : c.writes) {
        const void* g = ::tj::engine::GuestPtrRawConst(w.addr, w.written.size());
        if (!::tj::engine::GuestMemoryFaultPending() && g && !std::memcmp(g, w.written.data(), w.written.size()) && guestWrite(w.addr, w.original.data(), w.original.size())) ++restored;
        else ++skipped;   // the game has reused that memory: nothing to put back
    }
    if (!c.writes.empty()) ++gTextureMutationEpoch;
    c.writes.clear(); c.textures = false;
    if (c.tables) {
        uint8_t marker[12]; uint32_t tint[16];
        if (probeGuest(kMarkerTable, marker, 12) && !std::memcmp(marker, c.markerWritten, 12)) guestWrite(kMarkerTable, kMarkerOriginal, 12);
        if (probeGuest(kTintTable, tint, 64) && !std::memcmp(tint, c.tintWritten, 64)) guestWrite(kTintTable, kTintOriginal, 64);
        c.tables = false;
        std::printf("[player-colors] f=%u original colours back (%s) textures=%u skipped=%u\n", gSwapCount, why, restored, skipped);
    }
    for (auto& v : c.colorOfTeam) v = -1;
}
