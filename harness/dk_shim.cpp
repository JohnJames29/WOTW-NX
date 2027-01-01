// WOTW-NX deterministic host harness: the deko3d API subset used by the v0.90
// backend, executed by a reference software GPU.
//
// Memory blocks are real host allocations with fake GPU addresses; images live
// INSIDE their memory blocks (linear RGBA8 / float depth per mip level), so
// descriptor sets, push constants, inline data writes and buffer-to-image copies
// all go through the same GPU addresses the backend computes. Command lists are
// recorded by the command buffer and executed in order at submission (the
// software GPU is synchronous, so fences and barriers are trivially satisfied).
//
// Shaders are identified by the backend's harness tag and executed by C++ ports
// of mesh_vsh.glsl / rv_vsh.glsl / tex_fsh.glsl that follow the GLSL statement by
// statement. Every draw is folded into a per-frame stream hash; capture frames (or
// --raster-all) are fully rasterized and the presented swapchain image is written.
#include <deko3d.h>
#include <switch.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "harness.h"

namespace {
constexpr uint32_t kMagicLayout = 0x4C594F54, kMagicImage = 0x494D4147, kMagicImgDesc = 0x49444553, kMagicSampDesc = 0x53444553;

struct MemBlock { uint8_t* cpu = nullptr; uint32_t size = 0; uint64_t gpu = 0; uint32_t flags = 0; };
std::map<uint64_t, MemBlock*> g_blocks;
uint64_t g_nextGpu = 0x1000000000ull;

uint8_t* gpuPtr(uint64_t addr, size_t n) {
    auto it = g_blocks.upper_bound(addr);
    if (it == g_blocks.begin()) return nullptr;
    --it;
    MemBlock* b = it->second;
    if (addr < b->gpu || addr + n > b->gpu + b->size) return nullptr;
    return b->cpu + (addr - b->gpu);
}

bool isDepth(uint32_t fmt) { return fmt == DkImageFormat_Z16 || fmt == DkImageFormat_Z24S8 || fmt == DkImageFormat_Z24X8 || fmt == DkImageFormat_ZF32; }
uint64_t levelOffset(uint32_t w, uint32_t h, uint32_t level) {
    uint64_t off = 0;
    for (uint32_t l = 0; l < level; ++l) off += (uint64_t)std::max(1u, w >> l) * std::max(1u, h >> l) * 4;
    return off;
}

struct LayoutData { uint32_t magic, w, h, levels, format, flags; uint64_t size; uint32_t align; uint32_t gob, tileH; };
struct ImageData { uint32_t magic, w, h, levels, format, flags; uint64_t gpu; uint32_t gob, tileH; };
struct ImgDesc { uint64_t gpu; uint16_t w, h; uint8_t levels, format, mipOff, mipCount; uint32_t magic; uint32_t gob, tileH, pad; };

// ---- HARNESS_DK_GOB=1: block-linear memory model for sampled RGBA8 images.
// deko3d 0.5.0 rules (source/dk_image.cpp): the layout picks a block height from
// 1.5x the image height (pickTileSize) unless DkImageFlags_CustomTileSize; level
// sizes/offsets shrink the block per level (calcLevelOffset/adjustTileSize); the copy
// engine is programmed with the unshrunk block for level 0 and the shrunk one for
// levels > 0 (ImageInfo::fromImageView). The model's texture unit reads every level
// with the shrunk block, as the Maxwell texture unit does. Copies and sampling go
// through real GOB addresses, so any disagreement shows up as on hardware.
static bool g_gob = false;
uint32_t gobPick(uint32_t h) { const uint32_t g = (h + h / 2 + 7) / 8; return g >= 16 ? 4 : g >= 8 ? 3 : g >= 4 ? 2 : g >= 2 ? 1 : 0; }
uint32_t gobAdjust(uint32_t shift, uint32_t dim) { if (!shift) return 0; uint32_t x = 8u << (shift - 1); if (x >= dim) { while (--shift) { x >>= 1; if (x < dim) break; } } return shift; }
uint64_t gobLevelSize(uint32_t w, uint32_t h, uint32_t tileH, uint32_t l) {
    const uint32_t lw = std::max(1u, w >> l), lh = std::max(1u, h >> l), t = gobAdjust(tileH, lh);
    const uint64_t wg = (lw * 4 + 63) / 64, hg = (lh + 7) / 8, tiles = (hg + (1u << t) - 1) >> t;
    return (wg * tiles) << (9 + t);
}
uint64_t gobLevelOffset(uint32_t w, uint32_t h, uint32_t tileH, uint32_t level) { uint64_t o = 0; for (uint32_t l = 0; l < level; ++l) o += gobLevelSize(w, h, tileH, l); return o; }
// Byte address of texel (x, y) in a level `lw` texels wide stored with block height 2^t GOBs.
inline uint64_t gobAddr(uint32_t x, uint32_t y, uint32_t lw, uint32_t t) {
    const uint32_t xb = x * 4, wg = (lw * 4 + 63) / 64, gx = xb / 64, gy = y / 8;
    const uint64_t block = (uint64_t)(gy >> t) * wg + gx;
    const uint32_t in = xb % 64, iy = y % 8;
    return ((block << t) + (gy & ((1u << t) - 1))) * 512 + (in / 32) * 256 + (iy / 2) * 64 + ((in % 32) / 16) * 32 + (iy % 2) * 16 + (in % 16);
}
struct SampDesc { uint8_t minF, magF, mipF, wrapU, wrapV, wrapW; uint16_t pad; float lodMin, lodMax; uint32_t magic; uint32_t pad2[3]; };
static_assert(sizeof(ImgDesc) == 32 && sizeof(SampDesc) == 32, "descriptor sizes");

const LayoutData* asLayout(const DkImageLayout* l) { return (const LayoutData*)l; }
const ImageData* asImage(const DkImage* i) { return (const ImageData*)i; }

// Image content hashes, keyed by image GPU address (updated by copies and rendering).
std::map<uint64_t, uint64_t> g_imageHash;

enum Op : uint32_t {
    OpShaders, OpUbo, OpTextures, OpImgSet, OpSampSet, OpTargets, OpRaster, OpColor, OpColorWrite, OpBlend,
    OpDepthStencil, OpAttribs, OpBufState, OpVtxBufs, OpIdxBuf, OpViewport, OpScissor, OpClearColor,
    OpClearDS, OpDraw, OpDrawIndexed, OpPushConst, OpPushData, OpCopyBufToImg, OpSignal, OpBarrier
};
struct Cmd { Op op; uint64_t a = 0, b = 0, c = 0, d = 0, e = 0; std::vector<uint8_t> data; uint32_t tag[4]{}; };
static uint32_t g_drawTag[4];
extern "C" void harness_dk_draw_tag(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { g_drawTag[0] = a; g_drawTag[1] = b; g_drawTag[2] = c; g_drawTag[3] = d; }
// Harness diagnostics: HARNESS_DK_Z24 quantizes depth like the Z24S8 hardware target;
// HARNESS_DK_DRAWSTATS prints per-draw depth-test statistics on rasterized frames.
static bool g_z24 = false, g_drawStats = false, g_lodArea = false;
static uint64_t g_dsTested, g_dsPassed, g_dsNear, g_dsNearFail;
static uint32_t g_curTag[4];
static int g_probeFrame = -1, g_probeX = -1, g_probeY = -1; // HARNESS_DK_PROBE=frame,x,y (scene pixel)

struct List { std::vector<Cmd> cmds; };

int g_shaderTag[64];
struct ShaderData { uint32_t magic; int tag; };

struct CmdBuf {
    DkCmdBufAddMemFunc cb = nullptr; void* user = nullptr;
    uint64_t memLeft = 0;
    std::vector<Cmd> cur;
    std::vector<List*> lists;
    void consume(size_t bytes) {
        if (memLeft < bytes) {
            if (cb) cb(user, (DkCmdBuf)this, bytes);
            if (memLeft < bytes) { harness_note("[dk-shim] FATAL command memory exhausted (need %zu)\n", bytes); abort(); }
        }
        memLeft -= bytes;
    }
    Cmd& add(Op op, size_t extra = 0) { consume(32 + extra); cur.emplace_back(); cur.back().op = op; return cur.back(); }
};

struct Swapchain { std::vector<DkImage> images; unsigned next = 0; };

// ------------------------------------------------------------------ GPU state
struct Gpu {
    int vsTag = 0, fsTag = 0;
    DkBufExtents ubo[2]{};
    uint32_t tex0 = 0;
    uint64_t imgSet = 0, sampSet = 0; uint32_t imgCount = 0, sampCount = 0;
    ImageData color{}, depth{}; bool hasColor = false, hasDepth = false;
    DkViewport vp{0, 0, 1, 1, 0, 1}; DkScissor sc{0, 0, 1, 1};
    DkRasterizerState rs{}; DkColorState cs{}; DkColorWriteState cw{}; DkBlendState bs{}; DkDepthStencilState ds{};
    DkVtxAttribState attr[32]{}; uint32_t nAttr = 0;
    DkVtxBufferState vbs[16]{}; uint32_t nVbs = 0;
    DkBufExtents vb[16]{};
    uint64_t ibo = 0; uint32_t ifmt = 1;
} G;

bool g_rasterAll = false, g_raster = false, g_noHash = false;
uint64_t g_frameHash = 1469598103934665603ull, g_frameDraws = 0, g_frameTris = 0;
FILE* g_frameLog = nullptr;
std::string g_captureDir = "captures";

inline uint64_t mix(uint64_t h, uint64_t v) { h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); return h * 0x100000001B3ull; }
uint64_t hashBytes(const void* p, size_t n) {
    const uint8_t* b = (const uint8_t*)p; uint64_t h = 1469598103934665603ull; size_t i = 0;
    for (; i + 8 <= n; i += 8) { uint64_t v; memcpy(&v, b + i, 8); h = (h ^ v) * 0x100000001B3ull; h ^= h >> 29; }
    for (; i < n; ++i) h = (h ^ b[i]) * 0x100000001B3ull;
    return h;
}

// ------------------------------------------------------------------ shaders (C++ ports)
struct VOut { float pos[4]; float uv[2]; float col[4]; };
struct VIn { float f[7][4]; int32_t i[7][4]; };

// mesh_vsh.glsl
void meshVS(const VIn& in, const float* ubo0, const float* pal, VOut& o) {
    const float* m = ubo0;            // m[4] at 0..15
    const float* origin = ubo0 + 16;
    const float* uvScale = ubo0 + 20;
    const float* L1 = ubo0 + 24; const float* C1 = ubo0 + 28; const float* L2 = ubo0 + 32;
    const float* C2 = ubo0 + 36; const float* A = ubo0 + 40;
    int32_t flags; memcpy(&flags, ubo0 + 44, 4);
    const int f = flags;
    float p[3] = {in.f[0][0], in.f[0][1], in.f[0][2]};
    float n[3] = {in.f[3][0], in.f[3][1], in.f[3][2]};
    if (f & 1) {
        float s[3] = {0, 0, 0}, mn[3] = {0, 0, 0}, tw = 0;
        for (int b = 0; b < 4; ++b) {
            const int raw = in.i[4][b];
            const float w = in.f[5][b];
            if (raw == -12851 || w == 0.0f) continue;
            const int hw = raw + 96;
            if (hw < 0 || hw + 2 >= 304) continue;
            const float* r0 = pal + hw * 4; const float* r1 = r0 + 4; const float* r2 = r0 + 8;
            tw += w;
            s[0] += w * (r0[0] * p[0] + r0[1] * p[1] + r0[2] * p[2] + r0[3]);
            s[1] += w * (r1[0] * p[0] + r1[1] * p[1] + r1[2] * p[2] + r1[3]);
            s[2] += w * (r2[0] * p[0] + r2[1] * p[1] + r2[2] * p[2] + r2[3]);
            mn[0] += w * (r0[0] * n[0] + r0[1] * n[1] + r0[2] * n[2]);
            mn[1] += w * (r1[0] * n[0] + r1[1] * n[1] + r1[2] * n[2]);
            mn[2] += w * (r2[0] * n[0] + r2[1] * n[1] + r2[2] * n[2]);
        }
        if (tw > 0.05f) {
            const float inv = 1.0f / tw;
            for (int k = 0; k < 3; ++k) { p[k] = s[k] * inv; n[k] = mn[k] * inv; }
        }
    }
    float col[4] = {1, 1, 1, 1};
    if (f & 16) memcpy(col, in.f[2], 16);
    if (f & 2) {
        const float d1 = std::max(0.0f, n[0] * L1[0] + n[1] * L1[1] + n[2] * L1[2]);
        const float d2 = std::max(0.0f, n[0] * L2[0] + n[1] * L2[1] + n[2] * L2[2]);
        for (int k = 0; k < 3; ++k) {
            const float c = d1 * C1[k] + d2 * C2[k] + A[k];
            col[k] = std::min(255.0f, std::max(0.0f, std::floor(c * 255.0f + 0.5f))) / 255.0f;
        }
        col[3] = 1.0f;
    }
    memcpy(o.col, col, 16);
    if (f & 8) { o.uv[0] = in.f[1][0] * uvScale[0]; o.uv[1] = in.f[1][1] * uvScale[1]; } else o.uv[0] = o.uv[1] = 0;
    if (f & 4) {
        float clip[4];
        for (int r = 0; r < 4; ++r) clip[r] = m[r * 4] * p[0] + m[r * 4 + 1] * p[1] + m[r * 4 + 2] * p[2] + m[r * 4 + 3];
        if (f & 32) { clip[0] += in.f[6][0] * uvScale[2]; clip[1] += in.f[6][1] * uvScale[3]; }
        const float w = clip[3] != 0.0f ? clip[3] : 1.0f;
        o.pos[0] = clip[0] / w; o.pos[1] = clip[1] / w; o.pos[2] = clip[2] / w; o.pos[3] = 1.0f;
    } else {
        const float q[4] = {p[0] - origin[0], p[1] - origin[1], p[2] - origin[2], 1.0f};
        for (int r = 0; r < 4; ++r) o.pos[r] = m[r * 4] * q[0] + m[r * 4 + 1] * q[1] + m[r * 4 + 2] * q[2] + m[r * 4 + 3] * q[3];
    }
}
// rv_vsh.glsl
void rvVS(const VIn& in, VOut& o) {
    o.pos[0] = in.f[0][0]; o.pos[1] = in.f[0][1]; o.pos[2] = (in.f[0][2] + in.f[0][3]) * 0.5f; o.pos[3] = in.f[0][3];
    o.uv[0] = in.f[1][0]; o.uv[1] = in.f[1][1];
    memcpy(o.col, in.f[2], 16);
}

// ------------------------------------------------------------------ attribute fetch
int compCount(uint32_t size) {
    switch (size) {
    case DkVtxAttribSize_1x32: case DkVtxAttribSize_1x16: case DkVtxAttribSize_1x8: return 1;
    case DkVtxAttribSize_2x32: case DkVtxAttribSize_2x16: case DkVtxAttribSize_2x8: return 2;
    case DkVtxAttribSize_3x32: case DkVtxAttribSize_3x16: case DkVtxAttribSize_3x8: return 3;
    default: return 4;
    }
}
int compBytes(uint32_t size) {
    switch (size) {
    case DkVtxAttribSize_1x32: case DkVtxAttribSize_2x32: case DkVtxAttribSize_3x32: case DkVtxAttribSize_4x32: return 4;
    case DkVtxAttribSize_1x16: case DkVtxAttribSize_2x16: case DkVtxAttribSize_3x16: case DkVtxAttribSize_4x16: return 2;
    default: return 1;
    }
}
void fetchVertex(uint32_t index, VIn& in) {
    for (int a = 0; a < 7; ++a) {
        in.f[a][0] = in.f[a][1] = in.f[a][2] = 0; in.f[a][3] = 1;
        in.i[a][0] = in.i[a][1] = in.i[a][2] = 0; in.i[a][3] = 1;
        if ((uint32_t)a >= G.nAttr) continue;
        const DkVtxAttribState& s = G.attr[a];
        if (s.isFixed) continue;
        const uint32_t bufId = s.bufferId;
        if (bufId >= G.nVbs) continue;
        const uint32_t stride = G.vbs[bufId].stride;
        const int n = compCount(s.size), cb = compBytes(s.size);
        const uint64_t at = G.vb[bufId].addr + (uint64_t)index * stride + s.offset;
        if (at + (uint64_t)n * cb > G.vb[bufId].addr + G.vb[bufId].size) continue; // out of bounds reads 0
        const uint8_t* p = gpuPtr(at, (size_t)n * cb);
        if (!p) continue;
        for (int k = 0; k < n; ++k) {
            float fv = 0; int32_t iv = 0;
            if (s.type == DkVtxAttribType_Float && cb == 4) { memcpy(&fv, p + 4 * k, 4); memcpy(&iv, &fv, 4); }
            else if (cb == 1) { const uint8_t u = p[k]; iv = u; fv = s.type == DkVtxAttribType_Unorm ? u / 255.0f : (float)u;
                if (s.type == DkVtxAttribType_Sint || s.type == DkVtxAttribType_Snorm) { iv = (int8_t)u; fv = s.type == DkVtxAttribType_Snorm ? std::max(-1.0f, (int8_t)u / 127.0f) : (float)(int8_t)u; } }
            else if (cb == 2) { uint16_t u; memcpy(&u, p + 2 * k, 2); iv = s.type == DkVtxAttribType_Sint ? (int32_t)(int16_t)u : (int32_t)u;
                fv = s.type == DkVtxAttribType_Unorm ? u / 65535.0f : (float)iv; }
            else { memcpy(&iv, p + 4 * k, 4); fv = (float)iv; }
            in.f[a][k] = fv; in.i[a][k] = iv;
        }
        if (s.isBgra) { std::swap(in.f[a][0], in.f[a][2]); std::swap(in.i[a][0], in.i[a][2]); }
    }
}

// ------------------------------------------------------------------ texture sampling
struct TexView { const uint8_t* base = nullptr; uint32_t w = 0, h = 0, levels = 0; SampDesc s{}; bool ok = false; uint32_t gob = 0, tileH = 0; };
TexView resolveTex(uint32_t handle) {
    TexView t;
    const uint32_t img = handle & 0xFFFFF, smp = handle >> 20;
    if (img >= G.imgCount || smp >= G.sampCount) return t;
    const ImgDesc* d = (const ImgDesc*)gpuPtr(G.imgSet + img * 32, 32);
    const SampDesc* s = (const SampDesc*)gpuPtr(G.sampSet + smp * 32, 32);
    if (!d || !s || d->magic != kMagicImgDesc || s->magic != kMagicSampDesc) return t;
    t.w = d->w; t.h = d->h; t.levels = d->levels; t.s = *s; t.gob = d->gob; t.tileH = d->tileH;
    t.base = gpuPtr(d->gpu, t.gob ? gobLevelOffset(t.w, t.h, t.tileH, t.levels) : levelOffset(t.w, t.h, t.levels));
    t.ok = t.base != nullptr;
    return t;
}
inline void unpack(uint32_t c, float o[4]) { o[0] = (c & 255) / 255.f; o[1] = ((c >> 8) & 255) / 255.f; o[2] = ((c >> 16) & 255) / 255.f; o[3] = (c >> 24) / 255.f; }
inline uint32_t pack(const float c[4]) {
    auto q = [](float f) { int v = (int)(f * 255.f + 0.5f); return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v); };
    return q(c[0]) | (q(c[1]) << 8) | (q(c[2]) << 16) | (q(c[3]) << 24);
}
inline int wrapCoord(int i, int n, uint8_t mode) {
    if (mode == DkWrapMode_Repeat) { i %= n; if (i < 0) i += n; return i; }
    return i < 0 ? 0 : i >= n ? n - 1 : i;
}
void sampleLevel(const TexView& t, uint32_t level, float u, float v, float out[4]) {
    const int w = (int)std::max(1u, t.w >> level), h = (int)std::max(1u, t.h >> level);
    float x = u * w - 0.5f, y = v * h - 0.5f; int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
    float fx = x - x0, fy = y - y0;
    float c00[4], c10[4], c01[4], c11[4];
    if (t.gob) { // texture unit: block height shrunk for the level (also level 0)
        const uint8_t* lb = t.base + gobLevelOffset(t.w, t.h, t.tileH, level); const uint32_t sh = gobAdjust(t.tileH, (uint32_t)h);
        auto at = [&](int X, int Y) { uint32_t v; memcpy(&v, lb + gobAddr((uint32_t)wrapCoord(X, w, t.s.wrapU), (uint32_t)wrapCoord(Y, h, t.s.wrapV), (uint32_t)w, sh), 4); return v; };
        unpack(at(x0, y0), c00); unpack(at(x0 + 1, y0), c10); unpack(at(x0, y0 + 1), c01); unpack(at(x0 + 1, y0 + 1), c11);
        for (int k = 0; k < 4; ++k) out[k] = (c00[k] * (1 - fx) + c10[k] * fx) * (1 - fy) + (c01[k] * (1 - fx) + c11[k] * fx) * fy;
        return;
    }
    const uint32_t* px = (const uint32_t*)(t.base + levelOffset(t.w, t.h, level));
    unpack(px[(size_t)wrapCoord(y0, h, t.s.wrapV) * w + wrapCoord(x0, w, t.s.wrapU)], c00);
    unpack(px[(size_t)wrapCoord(y0, h, t.s.wrapV) * w + wrapCoord(x0 + 1, w, t.s.wrapU)], c10);
    unpack(px[(size_t)wrapCoord(y0 + 1, h, t.s.wrapV) * w + wrapCoord(x0, w, t.s.wrapU)], c01);
    unpack(px[(size_t)wrapCoord(y0 + 1, h, t.s.wrapV) * w + wrapCoord(x0 + 1, w, t.s.wrapU)], c11);
    for (int k = 0; k < 4; ++k) out[k] = (c00[k] * (1 - fx) + c10[k] * fx) * (1 - fy) + (c01[k] * (1 - fx) + c11[k] * fx) * fy;
}
void sample(const TexView& t, float u, float v, float lod, float out[4]) {
    if (!t.ok) { out[0] = out[1] = out[2] = out[3] = 0; return; }
    const bool mip = t.levels > 1 && t.s.mipF != DkMipFilter_None;
    if (!mip || lod <= 0) { sampleLevel(t, 0, u, v, out); return; }
    const float maxL = (float)(t.levels - 1); if (lod > maxL) lod = maxL;
    int l0 = (int)lod; float f = lod - l0; int l1 = std::min(l0 + 1, (int)maxL);
    float a[4], b[4]; sampleLevel(t, (uint32_t)l0, u, v, a); sampleLevel(t, (uint32_t)l1, u, v, b);
    for (int k = 0; k < 4; ++k) out[k] = a[k] * (1 - f) + b[k] * f;
}

// ------------------------------------------------------------------ rasterizer
struct RV { float x, y, z, w, u, v, c[4]; };
RV lerpV(const RV& a, const RV& b, float t) {
    RV r; r.x = a.x + (b.x - a.x) * t; r.y = a.y + (b.y - a.y) * t; r.z = a.z + (b.z - a.z) * t; r.w = a.w + (b.w - a.w) * t;
    r.u = a.u + (b.u - a.u) * t; r.v = a.v + (b.v - a.v) * t; for (int k = 0; k < 4; ++k) r.c[k] = a.c[k] + (b.c[k] - a.c[k]) * t; return r;
}
int clipPoly(RV* in, int n, RV* out, int plane) {
    // deko3d DepthZeroToOne: 0 <= z <= w.
    auto d = [&](const RV& p) { switch (plane) { case 0: return p.z; case 1: return p.w - p.z; default: return p.w - 1e-5f; } };
    int m = 0;
    for (int i = 0; i < n; ++i) {
        const RV& a = in[i]; const RV& b = in[(i + 1) % n]; float da = d(a), db = d(b);
        if (da >= 0) out[m++] = a;
        if ((da >= 0) != (db >= 0)) out[m++] = lerpV(a, b, da / (da - db));
    }
    return m;
}
bool depthPass(uint32_t op, float z, float d) {
    switch (op) {
    case DkCompareOp_Never: return false; case DkCompareOp_Less: return z < d; case DkCompareOp_Equal: return z == d;
    case DkCompareOp_Lequal: return z <= d; case DkCompareOp_Greater: return z > d; case DkCompareOp_NotEqual: return z != d;
    case DkCompareOp_Gequal: return z >= d; default: return true;
    }
}
void blendFactor(uint32_t f, const float s[4], const float d[4], float o[4]) {
    switch (f) {
    case DkBlendFactor_Zero: o[0] = o[1] = o[2] = o[3] = 0; break; case DkBlendFactor_One: o[0] = o[1] = o[2] = o[3] = 1; break;
    case DkBlendFactor_SrcAlpha: o[0] = o[1] = o[2] = o[3] = s[3]; break; case DkBlendFactor_InvSrcAlpha: o[0] = o[1] = o[2] = o[3] = 1 - s[3]; break;
    case DkBlendFactor_DstAlpha: o[0] = o[1] = o[2] = o[3] = d[3]; break; case DkBlendFactor_InvDstAlpha: o[0] = o[1] = o[2] = o[3] = 1 - d[3]; break;
    default: o[0] = o[1] = o[2] = o[3] = 1;
    }
}
void rasterTriangle(const TexView& tex, RV v0, RV v1, RV v2) {
    uint32_t* color = G.hasColor ? (uint32_t*)gpuPtr(G.color.gpu, (size_t)G.color.w * G.color.h * 4) : nullptr;
    float* depth = G.hasDepth ? (float*)gpuPtr(G.depth.gpu, (size_t)G.depth.w * G.depth.h * 4) : nullptr;
    const int sw = G.hasColor ? (int)G.color.w : (int)G.depth.w, sh = G.hasColor ? (int)G.color.h : (int)G.depth.h;
    if (!color && !depth) return;
    RV poly[12], tmp[12]; poly[0] = v0; poly[1] = v1; poly[2] = v2; int n = 3;
    n = clipPoly(poly, n, tmp, 2); if (n < 3) return;
    n = clipPoly(tmp, n, poly, 0); if (n < 3) return;
    n = clipPoly(poly, n, tmp, 1); if (n < 3) return;
    struct P { float x, y, z, iw, u, v, c[4]; } p[12];
    for (int i = 0; i < n; ++i) {
        const RV& q = tmp[i]; float iw = 1.0f / q.w;
        // OriginUpperLeft, Y up: NDC +1 is the top row.
        p[i].x = (q.x * iw + 1) * 0.5f * G.vp.width + G.vp.x; p[i].y = (1 - q.y * iw) * 0.5f * G.vp.height + G.vp.y;
        p[i].z = G.vp.near + q.z * iw * (G.vp.far - G.vp.near); p[i].iw = iw; p[i].u = q.u * iw; p[i].v = q.v * iw;
        for (int k = 0; k < 4; ++k) p[i].c[k] = q.c[k] * iw;
    }
    const bool depthTest = G.ds.depthTestEnable && depth, depthWrite = G.ds.depthWriteEnable && depthTest;
    const bool blend = (G.cs.blendEnableMask & 1) != 0;
    const uint32_t wmask = G.cw.masks & 0xF;
    for (int t = 1; t + 1 < n; ++t) {
        const P& a = p[0]; const P& b = p[t]; const P& c = p[t + 1];
        float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (std::fabs(area) < 1e-12f) continue;
        int minx = std::max(0, (int)std::floor(std::min({a.x, b.x, c.x}))), maxx = std::min(sw - 1, (int)std::ceil(std::max({a.x, b.x, c.x})));
        int miny = std::max(0, (int)std::floor(std::min({a.y, b.y, c.y}))), maxy = std::min(sh - 1, (int)std::ceil(std::max({a.y, b.y, c.y})));
        minx = std::max(minx, (int)G.sc.x); miny = std::max(miny, (int)G.sc.y);
        maxx = std::min(maxx, (int)(G.sc.x + G.sc.width) - 1); maxy = std::min(maxy, (int)(G.sc.y + G.sc.height) - 1);
        float lod = 0;
        if (tex.ok && tex.levels > 1) {
            float ua = a.u / a.iw * tex.w, va = a.v / a.iw * tex.h, ub = b.u / b.iw * tex.w, vb = b.v / b.iw * tex.h, uc = c.u / c.iw * tex.w, vc = c.v / c.iw * tex.h;
            if (g_lodArea) {
                float tarea = std::fabs((ub - ua) * (vc - va) - (uc - ua) * (vb - va));
                if (tarea > 0) lod = 0.5f * std::log2(tarea / std::fabs(area));
            } else {
                // Hardware-like isotropic LOD: log2 of the longer screen-axis texel gradient
                // (what Maxwell/NV2A select), per triangle from its affine UV plane.
                const float e1x = b.x - a.x, e1y = b.y - a.y, e2x = c.x - a.x, e2y = c.y - a.y;
                const float du1 = ub - ua, du2 = uc - ua, dv1 = vb - va, dv2 = vc - va;
                const float dudx = (du1 * e2y - du2 * e1y) / area, dudy = (du2 * e1x - du1 * e2x) / area;
                const float dvdx = (dv1 * e2y - dv2 * e1y) / area, dvdy = (dv2 * e1x - dv1 * e2x) / area;
                const float rho = std::max(std::sqrt(dudx * dudx + dvdx * dvdx), std::sqrt(dudy * dudy + dvdy * dvdy));
                if (rho > 0) lod = std::log2(rho);
            }
        }
        const float inv = 1.0f / area;
        for (int y = miny; y <= maxy; ++y) for (int x = minx; x <= maxx; ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((b.x - px) * (c.y - py) - (c.x - px) * (b.y - py)) * inv;
            float w1 = ((c.x - px) * (a.y - py) - (a.x - px) * (c.y - py)) * inv;
            float w2 = 1 - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            float z = w0 * a.z + w1 * b.z + w2 * c.z;
            size_t idx = (size_t)y * sw + x;
            if (g_z24) z = std::floor(std::min(1.0f, std::max(0.0f, z)) * 16777215.0f + 0.5f) / 16777215.0f;
            const bool probe = (int)harness_frame == g_probeFrame && x == g_probeX && y == g_probeY && sw >= 320;
            if (probe) harness_note("[probe] f=%u d=%llu tag=%08X,%08X,%08X,%08X z=%.8f stored=%.8f zt=%u zw=%u blend=%u\n", harness_frame, (unsigned long long)g_frameDraws,
                                    g_curTag[0], g_curTag[1], g_curTag[2], g_curTag[3], z, depth ? depth[idx] : -1.f, (unsigned)depthTest, (unsigned)depthWrite, (unsigned)blend);
            if (depthTest) {
                const bool pass = depthPass(G.ds.depthCompareOp, z, depth[idx]);
                if (g_drawStats) { ++g_dsTested; if (pass) ++g_dsPassed; if (std::fabs(z - depth[idx]) < 8.0f / 16777216.0f) { ++g_dsNear; if (!pass) ++g_dsNearFail; } }
                if (!pass) continue;
            }
            float iw = w0 * a.iw + w1 * b.iw + w2 * c.iw; float rw = 1.0f / iw;
            float u = (w0 * a.u + w1 * b.u + w2 * c.u) * rw, v = (w0 * a.v + w1 * b.v + w2 * c.v) * rw;
            float col[4]; for (int k = 0; k < 4; ++k) col[k] = (w0 * a.c[k] + w1 * b.c[k] + w2 * c.c[k]) * rw;
            float tc[4]; sample(tex, u, v, lod, tc);                       // tex_fsh.glsl
            float src[4]; for (int k = 0; k < 4; ++k) src[k] = tc[k] * col[k];
            if (probe) harness_note("[probe]   src=%.3f,%.3f,%.3f,%.3f uv=%.4f,%.4f lod=%.2f levels=%u\n", src[0], src[1], src[2], src[3], u, v, lod, tex.levels);
            if (depthWrite) depth[idx] = z;
            if (!color) continue;
            float dst[4]; unpack(color[idx], dst);
            float out[4];
            if (blend) { float fs[4], fd[4]; blendFactor(G.bs.srcColorBlendFactor, src, dst, fs); blendFactor(G.bs.dstColorBlendFactor, src, dst, fd);
                float fsa[4], fda[4]; blendFactor(G.bs.srcAlphaBlendFactor, src, dst, fsa); blendFactor(G.bs.dstAlphaBlendFactor, src, dst, fda);
                for (int k = 0; k < 3; ++k) out[k] = std::min(1.0f, src[k] * fs[k] + dst[k] * fd[k]);
                out[3] = std::min(1.0f, src[3] * fsa[3] + dst[3] * fda[3]); }
            else for (int k = 0; k < 4; ++k) out[k] = src[k];
            for (int k = 0; k < 4; ++k) if (!(wmask & (1u << k))) out[k] = dst[k];
            color[idx] = pack(out);
        }
    }
}

// ------------------------------------------------------------------ draw execution
void execDraw(uint32_t prim, uint32_t count, bool indexed, uint32_t first, int32_t vertexOffset) {
    ++g_frameDraws;
    std::vector<uint32_t> verts(count);
    if (indexed) {
        const uint8_t* ib = gpuPtr(G.ibo, (size_t)count * 2);
        if (!ib) { harness_note("[dk-shim] index buffer out of range\n"); return; }
        for (uint32_t i = 0; i < count; ++i) { uint16_t v; memcpy(&v, ib + 2 * i, 2); verts[i] = (uint32_t)((int64_t)v + vertexOffset); }
    } else for (uint32_t i = 0; i < count; ++i) verts[i] = first + i;
    const float* ubo0 = G.ubo[0].size ? (const float*)gpuPtr(G.ubo[0].addr, 192) : nullptr;
    const float* pal = G.ubo[1].size ? (const float*)gpuPtr(G.ubo[1].addr, 304 * 16) : nullptr;
    int32_t meshFlags = 0; if (ubo0) memcpy(&meshFlags, ubo0 + 44, 4);
    if (!g_noHash || g_raster) {
        uint64_t h = g_frameHash;
        h = mix(h, (uint64_t)G.vsTag | ((uint64_t)G.fsTag << 8) | ((uint64_t)prim << 16) | ((uint64_t)indexed << 24));
        h = mix(h, hashBytes(G.attr, sizeof(DkVtxAttribState) * G.nAttr));
        uint32_t lo = 0xFFFFFFFFu, hi = 0;
        for (uint32_t v : verts) { lo = std::min(lo, v); hi = std::max(hi, v); }
        h = mix(h, hashBytes(verts.data(), verts.size() * 4) ^ ((uint64_t)lo << 32));
        for (uint32_t b = 0; b < G.nVbs && count; ++b) {
            const uint64_t a0 = G.vb[b].addr + (uint64_t)lo * G.vbs[b].stride, a1 = G.vb[b].addr + (uint64_t)(hi + 1) * G.vbs[b].stride;
            const uint64_t end = std::min(a1, G.vb[b].addr + G.vb[b].size);
            if (end > a0) if (const uint8_t* p = gpuPtr(a0, end - a0)) h = mix(h, hashBytes(p, end - a0) ^ G.vbs[b].stride);
        }
        if (G.vsTag == 1 && ubo0) { h = mix(h, hashBytes(ubo0, 192)); if ((meshFlags & 1) && pal) h = mix(h, hashBytes(pal, 304 * 16)); }
        const uint32_t img = G.tex0 & 0xFFFFF, smp = G.tex0 >> 20;
        if (const ImgDesc* d = (const ImgDesc*)gpuPtr(G.imgSet + img * 32, 32)) { h = mix(h, d->gpu ^ ((uint64_t)d->w << 40)); auto it = g_imageHash.find(d->gpu); if (it != g_imageHash.end()) h = mix(h, it->second); }
        if (const SampDesc* s = (const SampDesc*)gpuPtr(G.sampSet + smp * 32, 32)) h = mix(h, hashBytes(s, 12));
        h = mix(h, (uint64_t)G.cs.blendEnableMask | ((uint64_t)G.bs.dstColorBlendFactor << 8) | ((uint64_t)G.ds.depthTestEnable << 16) |
                   ((uint64_t)G.ds.depthWriteEnable << 17) | ((uint64_t)G.ds.depthCompareOp << 20) | (G.color.gpu << 24));
        g_frameHash = h;
    }
    if (!g_raster) return;
    std::vector<RV> out(count);
    VIn in{};
    for (uint32_t i = 0; i < count; ++i) {
        fetchVertex(verts[i], in);
        VOut o{};
        if (G.vsTag == 1 && ubo0) meshVS(in, ubo0, pal ? pal : ubo0, o); else rvVS(in, o);
        out[i] = RV{o.pos[0], o.pos[1], o.pos[2], o.pos[3], o.uv[0], o.uv[1], {o.col[0], o.col[1], o.col[2], o.col[3]}};
    }
    const TexView tex = resolveTex(G.tex0);
    g_dsTested = g_dsPassed = g_dsNear = g_dsNearFail = 0;
    float zmin = 1e30f, zmax = -1e30f;
    for (const RV& r : out) if (r.w > 0) { zmin = std::min(zmin, r.z / r.w); zmax = std::max(zmax, r.z / r.w); }
    auto tri = [&](uint32_t a, uint32_t b, uint32_t c) { ++g_frameTris; rasterTriangle(tex, out[a], out[b], out[c]); };
    switch (prim) {
    case DkPrimitive_Triangles: for (uint32_t i = 0; i + 2 < count; i += 3) tri(i, i + 1, i + 2); break;
    case DkPrimitive_TriangleStrip: for (uint32_t i = 0; i + 2 < count; ++i) { if (i & 1) tri(i + 1, i, i + 2); else tri(i, i + 1, i + 2); } break;
    case DkPrimitive_TriangleFan: for (uint32_t i = 1; i + 1 < count; ++i) tri(0, i, i + 1); break;
    default: harness_note("[dk-shim] unsupported primitive %u\n", prim); break;
    }
    if (g_drawStats)
        harness_note("[drawstat] f=%u d=%llu tag=%08X,%08X,%08X,%08X prim=%u n=%u tex=%ux%u blend=%u zt=%u zw=%u z=[%.7f,%.7f] tested=%llu passed=%llu near=%llu nearFail=%llu\n",
                     harness_frame, (unsigned long long)g_frameDraws, g_curTag[0], g_curTag[1], g_curTag[2], g_curTag[3], prim, count, tex.ok ? tex.w : 0, tex.ok ? tex.h : 0,
                     (unsigned)(G.cs.blendEnableMask & 1), (unsigned)G.ds.depthTestEnable, (unsigned)G.ds.depthWriteEnable, zmin, zmax,
                     (unsigned long long)g_dsTested, (unsigned long long)g_dsPassed, (unsigned long long)g_dsNear, (unsigned long long)g_dsNearFail);
    if (G.hasColor) g_imageHash[G.color.gpu] = mix(g_imageHash[G.color.gpu], g_frameHash);
}

void execClearColor(const float* c) {
    if (!G.hasColor) return;
    g_frameHash = mix(g_frameHash, 0xC1EA0000ull ^ pack(c) ^ (G.color.gpu << 8));
    if (!g_raster) return;
    uint32_t* px = (uint32_t*)gpuPtr(G.color.gpu, (size_t)G.color.w * G.color.h * 4);
    if (!px) return;
    const uint32_t v = pack(c);
    for (uint32_t y = G.sc.y; y < std::min(G.color.h, G.sc.y + G.sc.height); ++y)
        for (uint32_t x = G.sc.x; x < std::min(G.color.w, G.sc.x + G.sc.width); ++x) px[(size_t)y * G.color.w + x] = v;
}
void execClearDepth(float z) {
    if (!G.hasDepth) return;
    g_frameHash = mix(g_frameHash, 0xD0000000ull ^ (uint64_t)(z * 65536.0f));
    if (!g_raster) return;
    float* d = (float*)gpuPtr(G.depth.gpu, (size_t)G.depth.w * G.depth.h * 4);
    if (d) std::fill(d, d + (size_t)G.depth.w * G.depth.h, z);
}

void execute(const List& l) {
    for (const Cmd& c : l.cmds) {
        switch (c.op) {
        case OpShaders: G.vsTag = (int)c.a; G.fsTag = (int)c.b; break;
        case OpUbo: if (c.a == DkStage_Vertex && c.b < 2) G.ubo[c.b] = DkBufExtents{c.c, (uint32_t)c.d}; break;
        case OpTextures: if (c.a == DkStage_Fragment && c.b == 0) G.tex0 = (uint32_t)c.c; break;
        case OpImgSet: G.imgSet = c.a; G.imgCount = (uint32_t)c.b; break;
        case OpSampSet: G.sampSet = c.a; G.sampCount = (uint32_t)c.b; break;
        case OpTargets: memcpy(&G.color, c.data.data(), sizeof G.color); memcpy(&G.depth, c.data.data() + sizeof G.color, sizeof G.depth);
            G.hasColor = c.a != 0; G.hasDepth = c.b != 0; break;
        case OpRaster: memcpy(&G.rs, c.data.data(), sizeof G.rs); break;
        case OpColor: memcpy(&G.cs, c.data.data(), sizeof G.cs); break;
        case OpColorWrite: memcpy(&G.cw, c.data.data(), sizeof G.cw); break;
        case OpBlend: if (c.a == 0) memcpy(&G.bs, c.data.data(), sizeof G.bs); break;
        case OpDepthStencil: memcpy(&G.ds, c.data.data(), sizeof G.ds); break;
        case OpAttribs: G.nAttr = (uint32_t)c.a; memcpy(G.attr, c.data.data(), c.data.size()); break;
        case OpBufState: G.nVbs = (uint32_t)c.a; memcpy(G.vbs, c.data.data(), c.data.size()); break;
        case OpVtxBufs: memcpy(&G.vb[c.a], c.data.data(), c.data.size()); break;
        case OpIdxBuf: G.ibo = c.a; G.ifmt = (uint32_t)c.b; break;
        case OpViewport: memcpy(&G.vp, c.data.data(), sizeof G.vp); break;
        case OpScissor: memcpy(&G.sc, c.data.data(), sizeof G.sc); break;
        case OpClearColor: execClearColor((const float*)c.data.data()); break;
        case OpClearDS: if (c.a) { float z; memcpy(&z, &c.b, 4); execClearDepth(z); } break;
        case OpDraw: memcpy(g_curTag, c.tag, sizeof g_curTag); execDraw((uint32_t)c.a, (uint32_t)c.b, false, (uint32_t)c.c, 0); break;
        case OpDrawIndexed: memcpy(g_curTag, c.tag, sizeof g_curTag); execDraw((uint32_t)c.a, (uint32_t)c.b, true, 0, (int32_t)(int64_t)c.c); break;
        case OpPushConst: case OpPushData: {
            uint8_t* dst = gpuPtr(c.a, c.data.size());
            if (!dst) { harness_note("[dk-shim] FATAL push to unmapped %llx size=%zu\n", (unsigned long long)c.a, c.data.size()); abort(); }
            memcpy(dst, c.data.data(), c.data.size());
            break;
        }
        case OpCopyBufToImg: {
            ImageData img; memcpy(&img, c.data.data(), sizeof img);
            const uint32_t level = (uint32_t)c.d, rowLen = (uint32_t)c.e;
            const uint32_t w = std::max(1u, img.w >> level), h = std::max(1u, img.h >> level);
            if (img.gob) { // copy engine: deko3d's block height for this level (level 0 unshrunk)
                const uint32_t sh = level ? gobAdjust(img.tileH, h) : img.tileH, wg = (w * 4 + 63) / 64, hb = ((h + 7) / 8 + (1u << sh) - 1) >> sh;
                const uint64_t span = (uint64_t)(wg * hb) << (9 + sh);
                uint8_t* dst = gpuPtr(img.gpu + gobLevelOffset(img.w, img.h, img.tileH, level), (size_t)span);
                const uint8_t* src = gpuPtr(c.a, (size_t)rowLen * h);
                if (!dst || !src) { harness_note("[dk-shim] FATAL copy out of range\n"); abort(); }
                for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w; ++x) memcpy(dst + gobAddr(x, y, w, sh), src + (size_t)y * rowLen + x * 4, 4);
                if (level == 0) g_imageHash[img.gpu] = hashBytes(dst, (size_t)gobLevelSize(img.w, img.h, img.tileH, 0));
                break;
            }
            uint8_t* dst = gpuPtr(img.gpu + levelOffset(img.w, img.h, level), (size_t)w * h * 4);
            const uint8_t* src = gpuPtr(c.a, (size_t)rowLen * h);
            if (!dst || !src) { harness_note("[dk-shim] FATAL copy out of range\n"); abort(); }
            for (uint32_t y = 0; y < h; ++y) memcpy(dst + (size_t)y * w * 4, src + (size_t)y * rowLen, (size_t)w * 4);
            if (level == 0) g_imageHash[img.gpu] = hashBytes(dst, (size_t)w * h * 4);
            break;
        }
        case OpSignal: if (c.a) ((uint32_t*)c.a)[0] = 1; break;
        case OpBarrier: break;
        }
    }
}

void writePpm(const char* path, const uint32_t* px, int w, int h) {
    FILE* f = fopen(path, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    std::vector<uint8_t> row((size_t)w * 3);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) { uint32_t c = px[(size_t)y * w + x]; row[x * 3] = c & 255; row[x * 3 + 1] = (c >> 8) & 255; row[x * 3 + 2] = (c >> 16) & 255; }
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
}
} // namespace

extern "C" void harness_dk_configure(int rasterAll, const char* captureDir, const char* frameLog) {
    g_z24 = getenv("HARNESS_DK_Z24") != nullptr; g_drawStats = getenv("HARNESS_DK_DRAWSTATS") != nullptr; g_gob = getenv("HARNESS_DK_GOB") != nullptr;
    if (const char* l = getenv("HARNESS_DK_LOD")) g_lodArea = !strcmp(l, "area");
    if (const char* pr = getenv("HARNESS_DK_PROBE")) sscanf(pr, "%d,%d,%d", &g_probeFrame, &g_probeX, &g_probeY);
    g_rasterAll = rasterAll > 0; g_raster = g_rasterAll || getenv("HARNESS_DK_PREGAME"); g_noHash = rasterAll < 0;
    if (captureDir) g_captureDir = captureDir;
    if (frameLog && !g_frameLog) g_frameLog = fopen(frameLog, "ab");
}
extern "C" void harness_dk_shader_tag(const void* shader, int id) {
    ShaderData* s = (ShaderData*)shader; s->magic = 0x53484452; s->tag = id;
}

extern "C" {
// ------------------------------------------------------------------ device / memory
DkDevice dkDeviceCreate(DkDeviceMaker const*) { return (DkDevice)new int(1); }
void dkDeviceDestroy(DkDevice obj) { delete (int*)obj; }
DkMemBlock dkMemBlockCreate(DkMemBlockMaker const* m) {
    if (!m->size || (m->size & 0xFFF)) return nullptr;
    MemBlock* b = new MemBlock;
    b->size = m->size; b->flags = m->flags;
    b->cpu = (uint8_t*)aligned_alloc(4096, m->size);
    if (!b->cpu) { delete b; return nullptr; }
    memset(b->cpu, 0, m->size);
    b->gpu = g_nextGpu; g_nextGpu += ((uint64_t)m->size + 0xFFFFF) & ~0xFFFFFull;
    g_blocks[b->gpu] = b;
    return (DkMemBlock)b;
}
void dkMemBlockDestroy(DkMemBlock obj) {
    MemBlock* b = (MemBlock*)obj; if (!b) return;
    g_blocks.erase(b->gpu); free(b->cpu); delete b;
}
void* dkMemBlockGetCpuAddr(DkMemBlock obj) { MemBlock* b = (MemBlock*)obj; return (b->flags & DkMemBlockFlags_CpuAccessMask) ? b->cpu : nullptr; }
DkGpuAddr dkMemBlockGetGpuAddr(DkMemBlock obj) { return ((MemBlock*)obj)->gpu; }
uint32_t dkMemBlockGetSize(DkMemBlock obj) { return ((MemBlock*)obj)->size; }
DkResult dkMemBlockFlushCpuCache(DkMemBlock, uint32_t, uint32_t) { return DkResult_Success; }
DkResult dkFenceWait(DkFence*, int64_t) { return DkResult_Success; }

// ------------------------------------------------------------------ command buffers
DkCmdBuf dkCmdBufCreate(DkCmdBufMaker const* m) { CmdBuf* c = new CmdBuf; c->cb = m->cbAddMem; c->user = m->userData; return (DkCmdBuf)c; }
void dkCmdBufDestroy(DkCmdBuf obj) { CmdBuf* c = (CmdBuf*)obj; for (List* l : c->lists) delete l; delete c; }
void dkCmdBufAddMemory(DkCmdBuf obj, DkMemBlock mem, uint32_t offset, uint32_t size) {
    CmdBuf* c = (CmdBuf*)obj; MemBlock* b = (MemBlock*)mem;
    if (!b || (uint64_t)offset + size > b->size) { harness_note("[dk-shim] FATAL dkCmdBufAddMemory out of range\n"); abort(); }
    c->memLeft += size;
}
DkCmdList dkCmdBufFinishList(DkCmdBuf obj) {
    CmdBuf* c = (CmdBuf*)obj; List* l = new List; l->cmds.swap(c->cur); c->lists.push_back(l); return (DkCmdList)l;
}
void dkCmdBufClear(DkCmdBuf obj) { CmdBuf* c = (CmdBuf*)obj; for (List* l : c->lists) delete l; c->lists.clear(); c->cur.clear(); c->memLeft = 0; }
void dkCmdBufSignalFence(DkCmdBuf obj, DkFence* fence, bool) { ((CmdBuf*)obj)->add(OpSignal).a = (uint64_t)(uintptr_t)fence; }
void dkCmdBufBarrier(DkCmdBuf obj, DkBarrier mode, uint32_t inv) { Cmd& c = ((CmdBuf*)obj)->add(OpBarrier); c.a = mode; c.b = inv; }
void dkCmdBufBindShaders(DkCmdBuf obj, uint32_t, DkShader const* const shaders[], uint32_t n) {
    Cmd& c = ((CmdBuf*)obj)->add(OpShaders);
    for (uint32_t i = 0; i < n; ++i) {
        const ShaderData* s = (const ShaderData*)shaders[i];
        if (s->magic != 0x53484452) { harness_note("[dk-shim] FATAL untagged shader\n"); abort(); }
        if (s->tag == 3) c.b = 3; else c.a = (uint64_t)s->tag;
    }
}
void dkCmdBufBindUniformBuffers(DkCmdBuf obj, DkStage stage, uint32_t firstId, DkBufExtents const buffers[], uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) {
        if (buffers[i].addr % DK_UNIFORM_BUF_ALIGNMENT) { harness_note("[dk-shim] FATAL misaligned UBO\n"); abort(); }
        Cmd& c = ((CmdBuf*)obj)->add(OpUbo); c.a = stage; c.b = firstId + i; c.c = buffers[i].addr; c.d = buffers[i].size;
    }
}
void dkCmdBufBindTextures(DkCmdBuf obj, DkStage stage, uint32_t firstId, DkResHandle const handles[], uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) { Cmd& c = ((CmdBuf*)obj)->add(OpTextures); c.a = stage; c.b = firstId + i; c.c = handles[i]; }
}
void dkCmdBufBindImageDescriptorSet(DkCmdBuf obj, DkGpuAddr addr, uint32_t n) { Cmd& c = ((CmdBuf*)obj)->add(OpImgSet); c.a = addr; c.b = n; }
void dkCmdBufBindSamplerDescriptorSet(DkCmdBuf obj, DkGpuAddr addr, uint32_t n) { Cmd& c = ((CmdBuf*)obj)->add(OpSampSet); c.a = addr; c.b = n; }
void dkCmdBufBindRenderTargets(DkCmdBuf obj, DkImageView const* const colors[], uint32_t numColors, DkImageView const* depth) {
    Cmd& c = ((CmdBuf*)obj)->add(OpTargets);
    c.data.resize(2 * sizeof(ImageData));
    ImageData col{}, dep{};
    if (numColors && colors[0]) { col = *asImage(colors[0]->pImage); if (col.magic != kMagicImage || !(col.flags & DkImageFlags_UsageRender)) { harness_note("[dk-shim] FATAL bad color target\n"); abort(); } }
    if (depth) { dep = *asImage(depth->pImage); if (dep.magic != kMagicImage || !isDepth(dep.format)) { harness_note("[dk-shim] FATAL bad depth target\n"); abort(); } }
    memcpy(c.data.data(), &col, sizeof col); memcpy(c.data.data() + sizeof col, &dep, sizeof dep);
    c.a = numColors && colors[0]; c.b = depth != nullptr;
}
#define SHIM_STATE(fn, T, op) void fn(DkCmdBuf obj, T const* s) { Cmd& c = ((CmdBuf*)obj)->add(op); c.data.resize(sizeof(T)); memcpy(c.data.data(), s, sizeof(T)); }
SHIM_STATE(dkCmdBufBindRasterizerState, DkRasterizerState, OpRaster)
SHIM_STATE(dkCmdBufBindColorState, DkColorState, OpColor)
SHIM_STATE(dkCmdBufBindColorWriteState, DkColorWriteState, OpColorWrite)
SHIM_STATE(dkCmdBufBindDepthStencilState, DkDepthStencilState, OpDepthStencil)
void dkCmdBufBindBlendStates(DkCmdBuf obj, uint32_t firstId, DkBlendState const states[], uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) { Cmd& c = ((CmdBuf*)obj)->add(OpBlend); c.a = firstId + i; c.data.resize(sizeof(DkBlendState)); memcpy(c.data.data(), &states[i], sizeof(DkBlendState)); }
}
void dkCmdBufBindVtxAttribState(DkCmdBuf obj, DkVtxAttribState const attribs[], uint32_t n) {
    Cmd& c = ((CmdBuf*)obj)->add(OpAttribs); c.a = n; c.data.resize(n * sizeof(DkVtxAttribState)); memcpy(c.data.data(), attribs, c.data.size());
}
void dkCmdBufBindVtxBufferState(DkCmdBuf obj, DkVtxBufferState const buffers[], uint32_t n) {
    Cmd& c = ((CmdBuf*)obj)->add(OpBufState); c.a = n; c.data.resize(n * sizeof(DkVtxBufferState)); memcpy(c.data.data(), buffers, c.data.size());
}
void dkCmdBufBindVtxBuffers(DkCmdBuf obj, uint32_t firstId, DkBufExtents const buffers[], uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) {
        if (buffers[i].size && !gpuPtr(buffers[i].addr, buffers[i].size)) { harness_note("[dk-shim] FATAL vertex buffer unmapped\n"); abort(); }
        Cmd& c = ((CmdBuf*)obj)->add(OpVtxBufs); c.a = firstId + i; c.data.resize(sizeof(DkBufExtents)); memcpy(c.data.data(), &buffers[i], sizeof(DkBufExtents));
    }
}
void dkCmdBufSetPrimitiveRestart(DkCmdBuf obj, bool enable, uint32_t) { if (enable) { harness_note("[dk-shim] FATAL primitive restart unsupported\n"); abort(); } ((CmdBuf*)obj)->consume(8); }
void dkCmdBufBindIdxBuffer(DkCmdBuf obj, DkIdxFormat format, DkGpuAddr address) { Cmd& c = ((CmdBuf*)obj)->add(OpIdxBuf); c.a = address; c.b = format; }
void dkCmdBufSetViewports(DkCmdBuf obj, uint32_t firstId, DkViewport const vps[], uint32_t n) {
    if (firstId == 0 && n) { Cmd& c = ((CmdBuf*)obj)->add(OpViewport); c.data.resize(sizeof(DkViewport)); memcpy(c.data.data(), &vps[0], sizeof(DkViewport)); }
}
void dkCmdBufSetScissors(DkCmdBuf obj, uint32_t firstId, DkScissor const scs[], uint32_t n) {
    if (firstId == 0 && n) { Cmd& c = ((CmdBuf*)obj)->add(OpScissor); c.data.resize(sizeof(DkScissor)); memcpy(c.data.data(), &scs[0], sizeof(DkScissor)); }
}
void dkCmdBufClearColor(DkCmdBuf obj, uint32_t targetId, uint32_t, const void* data) {
    if (targetId != 0) return;
    Cmd& c = ((CmdBuf*)obj)->add(OpClearColor); c.data.resize(16); memcpy(c.data.data(), data, 16);
}
void dkCmdBufClearDepthStencil(DkCmdBuf obj, bool clearDepth, float depthValue, uint8_t, uint8_t) {
    Cmd& c = ((CmdBuf*)obj)->add(OpClearDS); c.a = clearDepth; memcpy(&c.b, &depthValue, 4);
}
void dkCmdBufDraw(DkCmdBuf obj, DkPrimitive prim, uint32_t vertexCount, uint32_t, uint32_t firstVertex, uint32_t) {
    Cmd& c = ((CmdBuf*)obj)->add(OpDraw); c.a = prim; c.b = vertexCount; c.c = firstVertex; memcpy(c.tag, g_drawTag, sizeof c.tag);
}
void dkCmdBufDrawIndexed(DkCmdBuf obj, DkPrimitive prim, uint32_t indexCount, uint32_t, uint32_t firstIndex, int32_t vertexOffset, uint32_t) {
    if (firstIndex) { harness_note("[dk-shim] FATAL firstIndex unsupported\n"); abort(); }
    Cmd& c = ((CmdBuf*)obj)->add(OpDrawIndexed); c.a = prim; c.b = indexCount; c.c = (uint64_t)(int64_t)vertexOffset; memcpy(c.tag, g_drawTag, sizeof c.tag);
}
void dkCmdBufPushConstants(DkCmdBuf obj, DkGpuAddr uboAddr, uint32_t uboSize, uint32_t offset, uint32_t size, const void* data) {
    if ((uboAddr % DK_UNIFORM_BUF_ALIGNMENT) || (uboSize % DK_UNIFORM_BUF_ALIGNMENT) || offset + size > uboSize || (size & 3)) {
        harness_note("[dk-shim] FATAL bad push constants\n"); abort();
    }
    Cmd& c = ((CmdBuf*)obj)->add(OpPushConst, size); c.a = uboAddr + offset; c.data.assign((const uint8_t*)data, (const uint8_t*)data + size);
}
void dkCmdBufPushData(DkCmdBuf obj, DkGpuAddr addr, const void* data, uint32_t size) {
    if ((size & 3) || size > 0x7FFC) { harness_note("[dk-shim] FATAL bad push data\n"); abort(); }
    Cmd& c = ((CmdBuf*)obj)->add(OpPushData, size); c.a = addr; c.data.assign((const uint8_t*)data, (const uint8_t*)data + size);
}
void dkCmdBufCopyBufferToImage(DkCmdBuf obj, DkCopyBuf const* src, DkImageView const* dstView, DkImageRect const* rect, uint32_t flags) {
    const ImageData* img = asImage(dstView->pImage);
    const uint32_t level = dstView->mipLevelOffset;
    const uint32_t w = std::max(1u, img->w >> level), h = std::max(1u, img->h >> level);
    if (img->magic != kMagicImage || flags || rect->x || rect->y || rect->width != w || rect->height != h || level >= img->levels) {
        harness_note("[dk-shim] FATAL unsupported copy (level=%u rect=%ux%u img=%ux%u)\n", level, rect->width, rect->height, w, h); abort();
    }
    Cmd& c = ((CmdBuf*)obj)->add(OpCopyBufToImg);
    c.a = src->addr; c.d = level; c.e = src->rowLength ? src->rowLength : w * 4;
    c.data.resize(sizeof(ImageData)); memcpy(c.data.data(), img, sizeof(ImageData));
}

// ------------------------------------------------------------------ queue / swapchain
DkQueue dkQueueCreate(DkQueueMaker const*) { return (DkQueue)new int(2); }
void dkQueueDestroy(DkQueue obj) { delete (int*)obj; }
bool dkQueueIsInErrorState(DkQueue) { return false; }
void dkQueueSubmitCommands(DkQueue, DkCmdList cmds) { execute(*(const List*)cmds); }
void dkQueueFlush(DkQueue) {}
void dkQueueWaitIdle(DkQueue) {}
DkSwapchain dkSwapchainCreate(DkSwapchainMaker const* m) {
    Swapchain* s = new Swapchain;
    for (uint32_t i = 0; i < m->numImages; ++i) {
        const ImageData* d = asImage(m->pImages[i]);
        if (d->magic != kMagicImage || !(d->flags & DkImageFlags_UsagePresent)) { harness_note("[dk-shim] FATAL bad swapchain image\n"); abort(); }
        s->images.push_back(*m->pImages[i]);
    }
    return (DkSwapchain)s;
}
void dkSwapchainDestroy(DkSwapchain obj) { delete (Swapchain*)obj; }
void dkSwapchainSetSwapInterval(DkSwapchain obj, uint32_t interval) { (void)obj; (void)interval; }
int dkQueueAcquireImage(DkQueue, DkSwapchain sc) { Swapchain* s = (Swapchain*)sc; const int slot = (int)(s->next % s->images.size()); ++s->next; return slot; }
void dkQueuePresentImage(DkQueue, DkSwapchain sc, int slot) {
    Swapchain* s = (Swapchain*)sc;
    const ImageData* img = asImage(&s->images[(size_t)slot]);
    if (g_frameLog) fprintf(g_frameLog, "%u %016llx %llu %llu\n", harness_frame + 1, (unsigned long long)g_frameHash,
                            (unsigned long long)g_frameDraws, (unsigned long long)g_frameTris);
    if (g_raster && harness_capture_requested()) {
        char path[1024]; snprintf(path, sizeof path, "%s/%s.ppm", g_captureDir.c_str(), harness_capture_name());
        if (const uint32_t* px = (const uint32_t*)gpuPtr(img->gpu, (size_t)img->w * img->h * 4)) writePpm(path, px, (int)img->w, (int)img->h);
        harness_note("[harness] captured %s at frame %u hash=%016llx\n", path, harness_frame, (unsigned long long)g_frameHash);
    }
    // HARNESS_DK_PREGAME=1: also save the presents made before the game's first frame
    // (the v0.93 startup warning and loading screen) as pregame_<n>.ppm
    static unsigned pregame = 0;
    if (harness_frame == 0 && getenv("HARNESS_DK_PREGAME") && pregame < 8) {
        char path[1024]; snprintf(path, sizeof path, "%s/pregame_%u.ppm", g_captureDir.c_str(), pregame++);
        if (const uint32_t* px = (const uint32_t*)gpuPtr(img->gpu, (size_t)img->w * img->h * 4)) writePpm(path, px, (int)img->w, (int)img->h);
    }
    g_frameHash = 1469598103934665603ull; g_frameDraws = g_frameTris = 0;
    harness_on_present();
    g_raster = g_rasterAll || harness_capture_requested() || (harness_frame == 0 && getenv("HARNESS_DK_PREGAME"));
}

// ------------------------------------------------------------------ shaders / images
void dkShaderInitialize(DkShader* obj, DkShaderMaker const*) { memset(obj, 0, sizeof *obj); }
bool dkShaderIsValid(DkShader const* obj) { return ((const ShaderData*)obj)->magic == 0x53484452; }
void dkImageLayoutInitialize(DkImageLayout* obj, DkImageLayoutMaker const* m) {
    memset(obj, 0, sizeof *obj);
    LayoutData* l = (LayoutData*)obj;
    l->magic = kMagicLayout; l->w = m->dimensions[0]; l->h = m->dimensions[1]; l->levels = m->mipLevels ? m->mipLevels : 1;
    l->format = m->format; l->flags = m->flags;
    if (m->format != DkImageFormat_RGBA8_Unorm && !isDepth(m->format)) { harness_note("[dk-shim] FATAL unsupported format %u\n", m->format); abort(); }
    l->size = (levelOffset(l->w, l->h, l->levels) + 511) & ~511ull;
    if (g_gob && m->format == DkImageFormat_RGBA8_Unorm && !(m->flags & (DkImageFlags_UsageRender | DkImageFlags_PitchLinear))) {
        l->gob = 1; l->tileH = (m->flags & DkImageFlags_CustomTileSize) ? (uint32_t)m->tileSize : gobPick(l->h);
        l->size = (gobLevelOffset(l->w, l->h, l->tileH, l->levels) + 511) & ~511ull;
    }
    l->align = (m->flags & DkImageFlags_UsageRender) ? 0x2000 : 512;
}
uint64_t dkImageLayoutGetSize(DkImageLayout const* obj) { return asLayout(obj)->size; }
uint32_t dkImageLayoutGetAlignment(DkImageLayout const* obj) { return asLayout(obj)->align; }
void dkImageInitialize(DkImage* obj, DkImageLayout const* layout, DkMemBlock mem, uint32_t offset) {
    const LayoutData* l = asLayout(layout); MemBlock* b = (MemBlock*)mem;
    if (l->magic != kMagicLayout || !(b->flags & DkMemBlockFlags_Image) || (uint64_t)offset + l->size > b->size || (offset % l->align)) {
        harness_note("[dk-shim] FATAL bad dkImageInitialize\n"); abort();
    }
    memset(obj, 0, sizeof *obj);
    ImageData* d = (ImageData*)obj;
    d->magic = kMagicImage; d->w = l->w; d->h = l->h; d->levels = l->levels; d->format = l->format; d->flags = l->flags; d->gpu = b->gpu + offset;
    d->gob = l->gob; d->tileH = l->tileH;
}
DkGpuAddr dkImageGetGpuAddr(DkImage const* obj) { return asImage(obj)->gpu; }
void dkImageDescriptorInitialize(DkImageDescriptor* obj, DkImageView const* view, bool, bool) {
    memset(obj, 0, sizeof *obj);
    const ImageData* img = asImage(view->pImage);
    ImgDesc* d = (ImgDesc*)obj;
    d->gpu = img->gpu; d->w = (uint16_t)img->w; d->h = (uint16_t)img->h; d->levels = (uint8_t)img->levels; d->format = (uint8_t)img->format;
    d->mipOff = view->mipLevelOffset; d->mipCount = view->mipLevelCount; d->magic = kMagicImgDesc; d->gob = img->gob; d->tileH = img->tileH;
}
void dkSamplerDescriptorInitialize(DkSamplerDescriptor* obj, DkSampler const* s) {
    memset(obj, 0, sizeof *obj);
    SampDesc* d = (SampDesc*)obj;
    d->minF = (uint8_t)s->minFilter; d->magF = (uint8_t)s->magFilter; d->mipF = (uint8_t)s->mipFilter;
    d->wrapU = (uint8_t)s->wrapMode[0]; d->wrapV = (uint8_t)s->wrapMode[1]; d->wrapW = (uint8_t)s->wrapMode[2];
    d->lodMin = s->lodClampMin; d->lodMax = s->lodClampMax; d->magic = kMagicSampDesc;
}
} // extern "C"
