// WOTW-NX v0.90 deko3d graphics backend. See dk_backend.h for the design.
#include "runtime/gfx/dk_backend.h"
#include "runtime/gfx/dk_tiles.h"

#include <switch.h>
#include <deko3d.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#if defined(TJ_HARNESS)
extern "C" void harness_dk_shader_tag(const void* shader, int id);
#endif

namespace tj::gfx {
namespace {
#include "runtime/gfx/dk_shaders.inc"

constexpr unsigned kFrames = 2;            // CPU frames in flight
constexpr unsigned kSwapImages = 3;        // presentation queue depth
constexpr uint32_t kRingChunk = 16u << 20; // per-frame upload/command memory chunk
constexpr uint32_t kCmdGrain = 128u << 10; // command memory handed to the cmdbuf at a time
constexpr uint32_t kImageDescriptors = 4096;
constexpr uint32_t kSamplerDescriptors = 16;
constexpr uint32_t kUboSize = 256;         // DkMeshUniforms rounded to the UBO alignment
constexpr uint32_t kPaletteSize = 304 * 16;
constexpr uint32_t kDrawsPerSubmit = 192;  // let the GPU start while the CPU keeps emulating

// Sampler slots: bit0 = mip filtering, bit1 = clamp U, bit2 = clamp V.
uint32_t SamplerFor(bool mips, bool clampU, bool clampV) {
    return (mips ? 1u : 0u) | (clampU ? 2u : 0u) | (clampV ? 4u : 0u);
}
constexpr uint32_t kPresentSampler = 8;    // linear, clamp, no mips

// --------------------------------------------------------------- GPU memory pool
// First-fit allocator over one Image memblock (textures and render targets).
class Pool {
    struct Span { uint32_t off, size; };
    std::vector<Span> free_;
    uint32_t size_ = 0, used_ = 0, peak_ = 0;
public:
    void Reset(uint32_t size) { size_ = size; used_ = 0; free_.assign(1, Span{0, size}); }
    bool Alloc(uint32_t bytes, uint32_t align, uint32_t* out) {
        bytes = (bytes + 0xFFFu) & ~0xFFFu;
        if (align < 0x1000) align = 0x1000;
        for (size_t i = 0; i < free_.size(); ++i) {
            const Span s = free_[i];
            const uint32_t a = (s.off + align - 1) & ~(align - 1);
            if (a < s.off || (uint64_t)a + bytes > (uint64_t)s.off + s.size) continue;
            const uint32_t end = a + bytes, sEnd = s.off + s.size;
            free_.erase(free_.begin() + i);
            if (end < sEnd) free_.insert(free_.begin() + i, Span{end, sEnd - end});
            if (a > s.off) free_.insert(free_.begin() + i, Span{s.off, a - s.off});
            used_ += bytes; peak_ = std::max(peak_, used_);
            *out = a; return true;
        }
        return false;
    }
    void Free(uint32_t off, uint32_t bytes) {
        bytes = (bytes + 0xFFFu) & ~0xFFFu;
        size_t at = 0;
        while (at < free_.size() && free_[at].off < off) ++at;
        free_.insert(free_.begin() + at, Span{off, bytes});
        used_ -= bytes;
        if (at + 1 < free_.size() && free_[at].off + free_[at].size == free_[at + 1].off) {
            free_[at].size += free_[at + 1].size; free_.erase(free_.begin() + at + 1);
        }
        if (at > 0 && free_[at - 1].off + free_[at - 1].size == free_[at].off) {
            free_[at - 1].size += free_[at].size; free_.erase(free_.begin() + at);
        }
    }
    uint32_t Used() const { return used_; }
    uint32_t Peak() const { return peak_; }
    uint32_t Size() const { return size_; }
};

struct Chunk { DkMemBlock mem = nullptr; uint32_t size = 0; uint8_t* cpu = nullptr; uint64_t gpu = 0; };
struct FrameSlot {
    std::vector<Chunk> chunks;
    unsigned cur = 0;
    uint32_t off = 0;
    uint64_t used = 0;
    DkFence fence{};
    bool pending = false;
    uint64_t serial = 0;
};

struct Texture {
    bool used = false, target = false;
    int w = 0, h = 0;
    uint32_t levels = 1, poolOff = 0, poolSize = 0;
    DkImage image{};
    uint64_t lastSerial = 0;
};
struct Target {
    bool used = false;
    uint32_t tex = 0;            // color image (a Texture with target=true)
    DkImage depth{};
    uint32_t depthOff = 0, depthSize = 0;
    int w = 0, h = 0;
};
struct Deferred { uint64_t serial; uint32_t texId; uint32_t off, size; };

struct State {
    bool ready = false;
    char error[192] = "not initialized";
    DkDevice device = nullptr;
    DkQueue queue = nullptr;
    DkCmdBuf cmd = nullptr;
    DkMemBlock codeMem = nullptr, dataMem = nullptr, poolMem = nullptr, outputMem = nullptr;
    uint8_t* dataCpu = nullptr;
    uint64_t dataGpu = 0;
    DkShader vsMesh{}, vsRv{}, fsTex{};
    uint64_t descImages = 0, descSamplers = 0, uboMesh = 0;
    Pool pool;
    FrameSlot frames[kFrames];
    unsigned frame = 0;
    uint64_t serial = 1;         // serial of the frame being recorded
    // presentation
    DkSwapchain swapchain = nullptr;
    DkImage swap[kSwapImages]{};
    int outW = 1280, outH = 720;
    int mode = -1;
    // scene
    unsigned scale = 100;
    int sceneW = 1280, sceneH = 720;
    uint32_t sceneTex = 0;       // color image (Texture slot) of the scene
    DkImage sceneDepth{};
    uint32_t sceneDepthOff = 0, sceneDepthSize = 0;
    // objects
    std::vector<Texture> tex;    // id == image descriptor slot; 0 = white
    std::vector<uint32_t> freeTex;
    std::vector<Target> targets; // id 0 = scene
    std::vector<Deferred> deferred;
    // recording state cache (invalidated at every list boundary)
    int boundTarget = -1;
    int vs = -1;
    uint32_t texHandle = ~0u;
    int blend = -1, depth = -1;
    uint64_t paletteAddr = ~0ull;
    bool uniformsValid = false;
    DkMeshUniforms lastUniforms{};
    uint32_t attrKey[AttrCount + 1]{};
    bool attrValid = false;
    int layout = -1;             // 0 = RenderVertex, 1 = mesh (attrKey)
    uint32_t strideKey[3]{};
    uint32_t strideCount = ~0u;
    bool descDirty = false;
    uint32_t drawsInList = 0;
    DkStats stats;
} g;

void SetError(const char* what) {
    std::snprintf(g.error, sizeof g.error, "%s", what);
    std::printf("[dk] ERROR %s\n", what);
}

// -------------------------------------------------------------- per-frame ring
bool AddChunk(FrameSlot& f, uint32_t minSize) {
    Chunk c;
    c.size = std::max(kRingChunk, (minSize + 0xFFFFu) & ~0xFFFFu);
    DkMemBlockMaker mm;
    dkMemBlockMakerDefaults(&mm, g.device, c.size);
    mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
    c.mem = dkMemBlockCreate(&mm);
    if (!c.mem) return false;
    c.cpu = (uint8_t*)dkMemBlockGetCpuAddr(c.mem);
    c.gpu = dkMemBlockGetGpuAddr(c.mem);
    f.chunks.push_back(c);
    return true;
}

DkSpan RingAlloc(size_t bytes, size_t align) {
    FrameSlot& f = g.frames[g.frame];
    if (!align) align = 4;
    for (;;) {
        if (f.cur < f.chunks.size()) {
            Chunk& c = f.chunks[f.cur];
            const uint64_t at = (f.off + align - 1) & ~(uint64_t)(align - 1);
            if (at + bytes <= c.size) {
                f.off = (uint32_t)(at + bytes);
                f.used += bytes;
                return DkSpan{c.cpu + at, c.gpu + at};
            }
            ++f.cur; f.off = 0;
            continue;
        }
        if (!AddChunk(f, (uint32_t)std::min<size_t>(bytes + align, 0x7FFFFFFF))) {
            SetError("upload ring allocation failed");
            return DkSpan{};
        }
    }
}

void CmdAddMem(void*, DkCmdBuf cmdbuf, size_t minReqSize) {
    const uint32_t size = (uint32_t)std::max<size_t>(kCmdGrain, (minReqSize + 0xFFF) & ~0xFFFull);
    FrameSlot& f = g.frames[g.frame];
    // Command memory must come from a memblock the cmdbuf can address by offset.
    DkSpan s = RingAlloc(size, DK_CMDMEM_ALIGNMENT);
    if (!s.cpu) return;
    Chunk& c = f.chunks[f.cur];
    dkCmdBufAddMemory(cmdbuf, c.mem, (uint32_t)((uint8_t*)s.cpu - c.cpu), size);
}

// --------------------------------------------------------------- state helpers
void InvalidateCache() {
    g.vs = -1; g.texHandle = ~0u; g.blend = -1; g.depth = -1; g.layout = -1;
    g.paletteAddr = ~0ull; g.uniformsValid = false; g.attrValid = false; g.strideCount = ~0u;
    g.boundTarget = -1;
}

void ApplyViewport(int w, int h) {
    DkViewport vp{0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f};
    DkScissor sc{0, 0, (uint32_t)w, (uint32_t)h};
    dkCmdBufSetViewports(g.cmd, 0, &vp, 1);
    dkCmdBufSetScissors(g.cmd, 0, &sc, 1);
}

void BindPersistent() {
    dkCmdBufBindImageDescriptorSet(g.cmd, g.descImages, kImageDescriptors);
    dkCmdBufBindSamplerDescriptorSet(g.cmd, g.descSamplers, kSamplerDescriptors);
    DkRasterizerState rs;
    dkRasterizerStateDefaults(&rs);
    rs.cullMode = DkFace_None;                 // v0.81 disables culling
    dkCmdBufBindRasterizerState(g.cmd, &rs);
    DkColorWriteState cw;
    dkColorWriteStateDefaults(&cw);
    dkCmdBufBindColorWriteState(g.cmd, &cw);
    dkCmdBufSetPrimitiveRestart(g.cmd, false, 0);   // guest strips may legitimately use index 0xFFFF
    dkCmdBufBindUniformBuffer(g.cmd, DkStage_Vertex, 0, g.uboMesh, kUboSize);
}

// Bind a render target id (0 = scene). Viewport covers the whole target.
void BindTarget(uint32_t id) {
    if (g.boundTarget == (int)id) return;
    Target& t = g.targets[id];
    DkImageView color, depth;
    dkImageViewDefaults(&color, &g.tex[t.tex].image);
    dkImageViewDefaults(&depth, &t.depth);
    const DkImageView* colors[] = {&color};
    dkCmdBufBindRenderTargets(g.cmd, colors, 1, &depth);
    ApplyViewport(t.w, t.h);
    g.boundTarget = (int)id;
}

void SubmitList(bool flush) {
    DkCmdList list = dkCmdBufFinishList(g.cmd);
    dkQueueSubmitCommands(g.queue, list);
    if (flush) dkQueueFlush(g.queue);
    g.drawsInList = 0;
}

void BeginFrame() {
    FrameSlot& f = g.frames[g.frame];
    if (f.pending) { dkFenceWait(&f.fence, -1); f.pending = false; }
    // Everything recorded in or before the frame that last used this slot has executed.
    const uint64_t completed = f.serial;
    f.cur = 0; f.off = 0; f.used = 0;
    if (f.chunks.size() > 2) {          // a heavy load frame grew the ring; give it back
        for (size_t i = 2; i < f.chunks.size(); ++i) dkMemBlockDestroy(f.chunks[i].mem);
        f.chunks.resize(2);
    }
    f.serial = g.serial;
    for (size_t i = 0; i < g.deferred.size();) {
        const Deferred d = g.deferred[i];
        if (d.serial <= completed) {
            if (d.size) g.pool.Free(d.off, d.size);
            if (d.texId) { g.tex[d.texId] = Texture{}; g.freeTex.push_back(d.texId); }
            g.deferred[i] = g.deferred.back(); g.deferred.pop_back();
        } else ++i;
    }
    dkCmdBufClear(g.cmd);
    CmdAddMem(nullptr, g.cmd, kCmdGrain);
    InvalidateCache();
    BindPersistent();
    BindTarget(0);
}

// ------------------------------------------------------------ texture helpers
uint32_t AllocTexId() {
    if (!g.freeTex.empty()) { const uint32_t id = g.freeTex.back(); g.freeTex.pop_back(); return id; }
    if (g.tex.size() >= kImageDescriptors) return 0;
    g.tex.emplace_back();
    return (uint32_t)g.tex.size() - 1;
}

// v0.92: see dk_tiles.h (64x8 power bar fix).
bool CreateImage(uint32_t id, int w, int h, uint32_t levels, DkImageFormat fmt, uint32_t flags) {
    DkImageLayoutMaker lm;
    dkImageLayoutMakerDefaults(&lm, g.device);
    bool tileFix = !(flags & DkImageFlags_PitchLinear);
#if defined(TJ_HARNESS)
    if (getenv("HARNESS_DK_NO_TILEFIX")) tileFix = false; // reproduce the v0.91 layout in the block-linear model
#endif
    if (tileFix) { flags |= DkImageFlags_CustomTileSize; lm.tileSize = (DkTileSize)Level0TileH((uint32_t)h); }
    lm.flags = flags;
    lm.format = fmt;
    lm.dimensions[0] = (uint32_t)w; lm.dimensions[1] = (uint32_t)h;
    lm.mipLevels = levels;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &lm);
    const uint64_t size = dkImageLayoutGetSize(&layout);
    const uint32_t align = dkImageLayoutGetAlignment(&layout);
    uint32_t off = 0;
    if (size > 0x7FFFFFFF || !g.pool.Alloc((uint32_t)size, align, &off)) return false;
    Texture& t = g.tex[id];
    t.used = true; t.w = w; t.h = h; t.levels = levels; t.poolOff = off; t.poolSize = (uint32_t)size;
    dkImageInitialize(&t.image, &layout, g.poolMem, off);
    DkImageView view;
    dkImageViewDefaults(&view, &t.image);
    DkImageDescriptor desc;
    dkImageDescriptorInitialize(&desc, &view, false, false);
    dkCmdBufPushData(g.cmd, g.descImages + (uint64_t)id * sizeof(DkImageDescriptor), &desc, sizeof desc);
    g.descDirty = true;
    return true;
}

bool CreateDepth(DkImage* image, uint32_t* off, uint32_t* size, int w, int h, DkImageFormat fmt) {
    DkImageLayoutMaker lm;
    dkImageLayoutMakerDefaults(&lm, g.device);
    lm.flags = DkImageFlags_UsageRender | DkImageFlags_HwCompression;
    lm.format = fmt;
    lm.dimensions[0] = (uint32_t)w; lm.dimensions[1] = (uint32_t)h;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &lm);
    const uint64_t bytes = dkImageLayoutGetSize(&layout);
    if (bytes > 0x7FFFFFFF || !g.pool.Alloc((uint32_t)bytes, dkImageLayoutGetAlignment(&layout), off)) return false;
    *size = (uint32_t)bytes;
    dkImageInitialize(image, &layout, g.poolMem, *off);
    return true;
}

void ReleaseTexId(uint32_t id) {
    Texture& t = g.tex[id];
    if (!t.used) return;
    g.deferred.push_back(Deferred{g.serial, id, t.poolOff, t.poolSize});
    t.used = false;
}

uint32_t LevelsFor(int w, int h) {
    if ((w & (w - 1)) || (h & (h - 1))) return 1;
    uint32_t levels = 1;
    int m = std::max(w, h);
    while (m > 1) { m >>= 1; ++levels; }
    return levels;
}

// ----------------------------------------------------------- output / scene
void ChooseOutput(int* w, int* h) {
#if defined(TJ_HARNESS)
    // Harness: compare with the GLES path's fixed 1280x720 window independently of
    // the simulated console mode (which also changes controller handling).
    if (const char* forced = getenv("HARNESS_DK_OUTPUT")) {
        if (!strcmp(forced, "720")) { *w = 1280; *h = 720; return; }
        if (!strcmp(forced, "1080")) { *w = 1920; *h = 1080; return; }
    }
#endif
    const AppletOperationMode m = appletGetOperationMode();
    if (m == AppletOperationMode_Console) { *w = 1920; *h = 1080; }
    else { *w = 1280; *h = 720; }
}

void DestroyOutput() {
    if (g.swapchain) { dkSwapchainDestroy(g.swapchain); g.swapchain = nullptr; }
    if (g.outputMem) { dkMemBlockDestroy(g.outputMem); g.outputMem = nullptr; }
}

bool CreateOutput() {
    DkImageLayoutMaker lm;
    dkImageLayoutMakerDefaults(&lm, g.device);
    lm.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_HwCompression;
    lm.format = DkImageFormat_RGBA8_Unorm;
    lm.dimensions[0] = (uint32_t)g.outW; lm.dimensions[1] = (uint32_t)g.outH;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &lm);
    uint32_t size = (uint32_t)dkImageLayoutGetSize(&layout);
    const uint32_t align = dkImageLayoutGetAlignment(&layout);
    size = (size + align - 1) & ~(align - 1);
    DkMemBlockMaker mm;
    dkMemBlockMakerDefaults(&mm, g.device, (kSwapImages * size + 0xFFF) & ~0xFFFu);
    mm.flags = DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image;
    g.outputMem = dkMemBlockCreate(&mm);
    if (!g.outputMem) { SetError("swapchain memory"); return false; }
    DkImage const* images[kSwapImages];
    for (unsigned i = 0; i < kSwapImages; ++i) {
        dkImageInitialize(&g.swap[i], &layout, g.outputMem, i * size);
        images[i] = &g.swap[i];
    }
    DkSwapchainMaker sm;
    dkSwapchainMakerDefaults(&sm, g.device, nwindowGetDefault(), images, kSwapImages);
    g.swapchain = dkSwapchainCreate(&sm);
    if (!g.swapchain) { SetError("swapchain"); return false; }
    // Present once per display refresh (60 Hz in both modes). The game's own frame
    // rate is measured separately ([perf] fps); this is the presentation interval.
    dkSwapchainSetSwapInterval(g.swapchain, 1);
    std::printf("[display] mode=%s output=%dx%d swapInterval=1 (vsync to the 60 Hz display refresh; game frame rate is [perf] fps)\n",
                appletGetOperationMode() == AppletOperationMode_Console ? "docked" : "handheld", g.outW, g.outH);
    return true;
}

void DestroyScene() {
    if (g.sceneTex) {
        Texture& t = g.tex[g.sceneTex];
        if (t.used) { g.pool.Free(t.poolOff, t.poolSize); t = Texture{}; g.freeTex.push_back(g.sceneTex); }
        g.sceneTex = 0;
    }
    if (g.sceneDepthSize) { g.pool.Free(g.sceneDepthOff, g.sceneDepthSize); g.sceneDepthSize = 0; }
}

bool CreateScene() {
    g.sceneW = std::max(1, (g.outW * (int)g.scale + 50) / 100);
    g.sceneH = std::max(1, (g.outH * (int)g.scale + 50) / 100);
    g.sceneTex = AllocTexId();
    if (!g.sceneTex || !CreateImage(g.sceneTex, g.sceneW, g.sceneH, 1, DkImageFormat_RGBA8_Unorm,
                                    DkImageFlags_UsageRender)) { SetError("scene color"); return false; }
    g.tex[g.sceneTex].target = true;
    if (!CreateDepth(&g.sceneDepth, &g.sceneDepthOff, &g.sceneDepthSize, g.sceneW, g.sceneH, DkImageFormat_Z24S8)) {
        SetError("scene depth"); return false;
    }
    if (g.targets.empty()) g.targets.emplace_back();
    Target& t = g.targets[0];
    t.used = true; t.tex = g.sceneTex; t.depth = g.sceneDepth; t.w = g.sceneW; t.h = g.sceneH;
    g.stats.sceneW = (uint32_t)g.sceneW; g.stats.sceneH = (uint32_t)g.sceneH;
    g.stats.outputW = (uint32_t)g.outW; g.stats.outputH = (uint32_t)g.outH;
    return true;
}

// ------------------------------------------------------------------- shaders
bool LoadShaders() {
    DkMemBlockMaker mm;
    const uint32_t codeSize = (sizeof kMeshVsh + sizeof kRvVsh + sizeof kTexFsh + DK_SHADER_CODE_UNUSABLE_SIZE + 0xFFF) & ~0xFFFu;
    dkMemBlockMakerDefaults(&mm, g.device, codeSize);
    mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code;
    g.codeMem = dkMemBlockCreate(&mm);
    if (!g.codeMem) return false;
    uint8_t* code = (uint8_t*)dkMemBlockGetCpuAddr(g.codeMem);
    uint32_t off = 0;
    auto load = [&](DkShader* s, const uint8_t* blob, size_t size, int tag) {
        std::memcpy(code + off, blob, size);
        DkShaderMaker sm;
        dkShaderMakerDefaults(&sm, g.codeMem, off);
        dkShaderInitialize(s, &sm);
#if defined(TJ_HARNESS)
        harness_dk_shader_tag(s, tag);
#else
        (void)tag;
#endif
        off += (uint32_t)((size + DK_SHADER_CODE_ALIGNMENT - 1) & ~(size_t)(DK_SHADER_CODE_ALIGNMENT - 1));
        return dkShaderIsValid(s);
    };
    return load(&g.vsMesh, kMeshVsh, sizeof kMeshVsh, 1) && load(&g.vsRv, kRvVsh, sizeof kRvVsh, 2) &&
           load(&g.fsTex, kTexFsh, sizeof kTexFsh, 3);
}

void WriteSamplers() {
    DkSamplerDescriptor sd[kSamplerDescriptors];
    for (uint32_t i = 0; i < kSamplerDescriptors; ++i) {
        DkSampler s;
        dkSamplerDefaults(&s);
        s.minFilter = DkFilter_Linear;
        s.magFilter = DkFilter_Linear;
        if (i < 8) {
            s.mipFilter = (i & 1) ? DkMipFilter_Linear : DkMipFilter_None;
            s.wrapMode[0] = (i & 2) ? DkWrapMode_ClampToEdge : DkWrapMode_Repeat;
            s.wrapMode[1] = (i & 4) ? DkWrapMode_ClampToEdge : DkWrapMode_Repeat;
            s.wrapMode[2] = DkWrapMode_Repeat;
        } else {
            s.mipFilter = DkMipFilter_None;
            s.wrapMode[0] = s.wrapMode[1] = s.wrapMode[2] = DkWrapMode_ClampToEdge;
        }
        dkSamplerDescriptorInitialize(&sd[i], &s);
    }
    std::memcpy(g.dataCpu + (g.descSamplers - g.dataGpu), sd, sizeof sd);
}

// ------------------------------------------------------------------- drawing
void BindProgram(Vs vs) {
    if (g.vs == (int)vs) return;
    DkShader const* shaders[] = {vs == Vs::Mesh ? &g.vsMesh : &g.vsRv, &g.fsTex};
    dkCmdBufBindShaders(g.cmd, DkStageFlag_GraphicsMask, shaders, 2);
    g.vs = (int)vs;
    ++g.stats.stateBinds;
}

void BindBlend(int mode) { // 0 off, 1 alpha, 2 additive
    if (g.blend == mode) return;
    DkColorState cs;
    dkColorStateDefaults(&cs);
    dkColorStateSetBlendEnable(&cs, 0, mode != 0);
    dkCmdBufBindColorState(g.cmd, &cs);
    if (mode) {
        DkBlendState bs;
        dkBlendStateDefaults(&bs);
        // v0.81: glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA)
        // applies to color and alpha alike.
        const DkBlendFactor dst = mode == 2 ? DkBlendFactor_One : DkBlendFactor_InvSrcAlpha;
        dkBlendStateSetFactors(&bs, DkBlendFactor_SrcAlpha, dst, DkBlendFactor_SrcAlpha, dst);
        dkCmdBufBindBlendState(g.cmd, 0, &bs);
    }
    g.blend = mode;
    ++g.stats.stateBinds;
}

void BindDepth(bool test, bool write) {
    const int key = (test ? 1 : 0) | (write ? 2 : 0);
    if (g.depth == key) return;
    DkDepthStencilState ds;
    dkDepthStencilStateDefaults(&ds);
    ds.depthTestEnable = test;
    // GL ignores the depth mask when the depth test is disabled; so does Maxwell.
    ds.depthWriteEnable = write;
    ds.depthCompareOp = DkCompareOp_Lequal;
    dkCmdBufBindDepthStencilState(g.cmd, &ds);
    g.depth = key;
    ++g.stats.stateBinds;
}

void BindTexture(uint32_t handle) {
    if (g.texHandle == handle) return;
    dkCmdBufBindTexture(g.cmd, DkStage_Fragment, 0, handle);
    g.texHandle = handle;
}

void BindRvLayout() {
    static const DkVtxAttribState attribs[] = {
        DkVtxAttribState{0, 0, 0, DkVtxAttribSize_4x32, DkVtxAttribType_Float, 0},
        DkVtxAttribState{0, 0, 16, DkVtxAttribSize_2x32, DkVtxAttribType_Float, 0},
        DkVtxAttribState{0, 0, 24, DkVtxAttribSize_4x8, DkVtxAttribType_Unorm, 0},
    };
    if (g.layout != 0) {
        dkCmdBufBindVtxAttribState(g.cmd, attribs, 3);
        g.layout = 0;
        ++g.stats.stateBinds;
    }
}

void BindMeshLayout(const DkDrawCall& d) {
    static const DkVtxAttribSize sizes[AttrCount] = {
        DkVtxAttribSize_3x32, DkVtxAttribSize_2x32, DkVtxAttribSize_4x8, DkVtxAttribSize_3x32,
        DkVtxAttribSize_4x16, DkVtxAttribSize_4x8, DkVtxAttribSize_2x32};
    static const DkVtxAttribType types[AttrCount] = {
        DkVtxAttribType_Float, DkVtxAttribType_Float, DkVtxAttribType_Unorm, DkVtxAttribType_Float,
        DkVtxAttribType_Sint, DkVtxAttribType_Unorm, DkVtxAttribType_Float};
    uint32_t key[AttrCount + 1];
    for (unsigned i = 0; i < AttrCount; ++i)
        key[i] = d.attr[i].present ? (1u | ((uint32_t)d.attr[i].buffer << 1) | ((uint32_t)d.attr[i].offset << 8)) : 0u;
    key[AttrCount] = 1;
    if (g.layout == 1 && std::memcmp(key, g.attrKey, sizeof key) == 0) return;
    DkVtxAttribState attribs[AttrCount];
    for (unsigned i = 0; i < AttrCount; ++i) {
        DkVtxAttribState a{};
        if (d.attr[i].present) {
            a.bufferId = d.attr[i].buffer;
            a.isFixed = 0;
            a.offset = d.attr[i].offset;
            a.size = sizes[i];
            a.type = types[i];
            a.isBgra = i == AttrColor ? 1 : 0;   // D3DCOLOR bytes are B,G,R,A
        } else {
            a.bufferId = 0; a.isFixed = 1; a.offset = 0;
            a.size = DkVtxAttribSize_1x32; a.type = DkVtxAttribType_Float; a.isBgra = 0;
        }
        attribs[i] = a;
    }
    dkCmdBufBindVtxAttribState(g.cmd, attribs, AttrCount);
    std::memcpy(g.attrKey, key, sizeof key);
    g.layout = 1;
    ++g.stats.stateBinds;
}

void BindBuffers(const DkDrawCall& d) {
    bool same = g.strideCount == d.numBuffers;
    for (uint32_t i = 0; same && i < d.numBuffers; ++i) same = g.strideKey[i] == d.bufStride[i];
    if (!same) {
        DkVtxBufferState bs[3];
        for (uint32_t i = 0; i < d.numBuffers; ++i) bs[i] = DkVtxBufferState{d.bufStride[i], 0};
        dkCmdBufBindVtxBufferState(g.cmd, bs, d.numBuffers);
        for (uint32_t i = 0; i < d.numBuffers; ++i) g.strideKey[i] = d.bufStride[i];
        g.strideCount = d.numBuffers;
    }
    DkBufExtents ext[3];
    for (uint32_t i = 0; i < d.numBuffers; ++i) ext[i] = DkBufExtents{d.bufAddr[i], d.bufSize[i]};
    dkCmdBufBindVtxBuffers(g.cmd, 0, ext, d.numBuffers);
}

} // namespace

// =================================================================== public API
bool DkReady() { return g.ready; }
const char* DkLastError() { return g.error; }

bool DkInit(unsigned renderScale) {
    if (g.ready) return true;
    g.scale = std::max(20u, std::min(100u, renderScale));
    DkDeviceMaker dm;
    dkDeviceMakerDefaults(&dm);
    dm.flags = DkDeviceFlags_DepthZeroToOne | DkDeviceFlags_OriginUpperLeft;
    // Only the debug deko3d library reports through this (the release library aborts
    // with a result code instead); the harness validation build links the debug one.
    dm.cbDebug = [](void*, const char* context, DkResult result, const char* message) {
        std::printf("[dk] %s in %s (%d): %s\n", result == DkResult_Success ? "warning" : "ERROR",
                    context ? context : "?", (int)result, message ? message : "");
        std::fflush(stdout);
    };
    g.device = dkDeviceCreate(&dm);
    if (!g.device) { SetError("device"); return false; }

    DkQueueMaker qm;
    dkQueueMakerDefaults(&qm, g.device);
    qm.flags = DkQueueFlags_Graphics;
    qm.commandMemorySize = 0x40000;
    qm.flushThreshold = 0x8000;
    g.queue = dkQueueCreate(&qm);
    if (!g.queue) { SetError("queue"); return false; }

    if (!LoadShaders()) { SetError("shaders"); return false; }

    // Persistent data: image descriptors, sampler descriptors, mesh uniform block.
    const uint32_t dataSize = (kImageDescriptors * 32 + kSamplerDescriptors * 32 + 0x1000 + 0xFFF) & ~0xFFFu;
    DkMemBlockMaker mm;
    dkMemBlockMakerDefaults(&mm, g.device, dataSize);
    mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
    g.dataMem = dkMemBlockCreate(&mm);
    if (!g.dataMem) { SetError("data memory"); return false; }
    g.dataCpu = (uint8_t*)dkMemBlockGetCpuAddr(g.dataMem);
    g.dataGpu = dkMemBlockGetGpuAddr(g.dataMem);
    std::memset(g.dataCpu, 0, dataSize);
    g.descImages = g.dataGpu;
    g.descSamplers = g.dataGpu + kImageDescriptors * 32;
    g.uboMesh = (g.descSamplers + kSamplerDescriptors * 32 + 0xFF) & ~0xFFull;
    WriteSamplers();

    // Textures, render targets and the scene share one image pool. The game's own
    // texture budget (96 MiB in main.cpp) and render-target budget (64 MiB) bound it.
    uint32_t poolSize = 224u << 20;
    for (;;) {
        dkMemBlockMakerDefaults(&mm, g.device, poolSize);
        mm.flags = DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image;
        g.poolMem = dkMemBlockCreate(&mm);
        if (g.poolMem || poolSize <= (96u << 20)) break;
        poolSize -= 32u << 20;
    }
    if (!g.poolMem) { SetError("image pool"); return false; }
    g.pool.Reset(poolSize);
    std::printf("[dk] image pool %u MiB\n", poolSize >> 20);

    DkCmdBufMaker cm;
    dkCmdBufMakerDefaults(&cm, g.device);
    cm.cbAddMem = CmdAddMem;
    g.cmd = dkCmdBufCreate(&cm);
    if (!g.cmd) { SetError("command buffer"); return false; }
    for (auto& f : g.frames) if (!AddChunk(f, kRingChunk)) { SetError("ring"); return false; }

    g.tex.clear(); g.tex.emplace_back(); // slot 0: white texture
    g.frame = 0;
    dkCmdBufClear(g.cmd);
    CmdAddMem(nullptr, g.cmd, kCmdGrain);

    // White 1x1 texture (slot 0), used for untextured draws exactly like gWhiteTex.
    if (!CreateImage(0, 1, 1, 1, DkImageFormat_RGBA8_Unorm, 0)) { SetError("white texture"); return false; }
    {
        DkSpan s = RingAlloc(4, 256);
        std::memset(s.cpu, 0xFF, 4);
        DkImageView v; dkImageViewDefaults(&v, &g.tex[0].image);
        DkCopyBuf src{s.gpu, 4, 0};
        DkImageRect rect{0, 0, 0, 1, 1, 1};
        dkCmdBufCopyBufferToImage(g.cmd, &src, &v, &rect, 0);
    }
    ChooseOutput(&g.outW, &g.outH);
    g.mode = (int)appletGetOperationMode();
    if (!CreateOutput() || !CreateScene()) return false;
    dkCmdBufBarrier(g.cmd, DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_Descriptors);
    g.descDirty = false;
    BindPersistent();
    BindTarget(0);
    dkCmdBufClearColorFloat(g.cmd, 0, DkColorMask_RGBA, 0.0f, 0.0f, 0.0f, 1.0f);
    dkCmdBufClearDepthStencil(g.cmd, true, 1.0f, 0xFF, 0);
    g.ready = true;
    std::snprintf(g.error, sizeof g.error, "none");
    std::printf("[dk] ready output=%dx%d scene=%dx%d scale=%u frames=%u swap=%u\n",
                g.outW, g.outH, g.sceneW, g.sceneH, g.scale, kFrames, kSwapImages);
    return true;
}

void DkShutdown() {
    if (!g.device) return;
    if (g.queue) dkQueueWaitIdle(g.queue);
    DestroyOutput();
    for (auto& f : g.frames) { for (auto& c : f.chunks) dkMemBlockDestroy(c.mem); f.chunks.clear(); }
    if (g.cmd) dkCmdBufDestroy(g.cmd);
    if (g.queue) dkQueueDestroy(g.queue);
    if (g.poolMem) dkMemBlockDestroy(g.poolMem);
    if (g.dataMem) dkMemBlockDestroy(g.dataMem);
    if (g.codeMem) dkMemBlockDestroy(g.codeMem);
    dkDeviceDestroy(g.device);
    g = State{};
}

void DkSceneSize(int* w, int* h) { *w = g.sceneW; *h = g.sceneH; }

void DkPollOutputMode() {
    if (!g.ready) return;
    const int mode = (int)appletGetOperationMode();
    if (mode == g.mode) return;
    int w, h;
    ChooseOutput(&w, &h);
    g.mode = mode;
    if (w == g.outW && h == g.outH) return;
    // Mode switch: finish everything in flight, then rebuild output-sized images.
    SubmitList(true);
    dkQueueWaitIdle(g.queue);
    for (auto& f : g.frames) f.pending = false;
    DestroyOutput();
    DestroyScene();
    g.outW = w; g.outH = h;
    dkCmdBufClear(g.cmd);
    g.frames[g.frame].cur = 0; g.frames[g.frame].off = 0;
    CmdAddMem(nullptr, g.cmd, kCmdGrain);
    if (!CreateOutput() || !CreateScene()) { g.ready = false; return; }
    dkCmdBufBarrier(g.cmd, DkBarrier_None, DkInvalidateFlags_Descriptors);
    InvalidateCache();
    BindPersistent();
    BindTarget(0);
    dkCmdBufClearColorFloat(g.cmd, 0, DkColorMask_RGBA, 0.0f, 0.0f, 0.0f, 1.0f);
    dkCmdBufClearDepthStencil(g.cmd, true, 1.0f, 0xFF, 0);
    std::printf("[dk] output mode %d -> %dx%d scene %dx%d\n", mode, g.outW, g.outH, g.sceneW, g.sceneH);
}

DkSpan DkAlloc(size_t bytes, size_t align) {
    DkSpan s = RingAlloc(bytes, align);
    g.stats.ringBytes += bytes;
    return s;
}

uint64_t DkGpuAddrOf(const void* cpu) {
    const FrameSlot& f = g.frames[g.frame];
    for (const Chunk& c : f.chunks)
        if ((const uint8_t*)cpu >= c.cpu && (const uint8_t*)cpu < c.cpu + c.size)
            return c.gpu + (uint64_t)((const uint8_t*)cpu - c.cpu);
    return 0;
}

void DkPresent() {
    if (!g.ready) return;
    // Present pass: the scene, scaled to the swapchain image with bilinear filtering.
    const int slot = dkQueueAcquireImage(g.queue, g.swapchain);
    dkCmdBufBarrier(g.cmd, DkBarrier_Fragments, DkInvalidateFlags_Image);
    DkImageView color;
    dkImageViewDefaults(&color, &g.swap[slot]);
    const DkImageView* colors[] = {&color};
    dkCmdBufBindRenderTargets(g.cmd, colors, 1, nullptr);
    g.boundTarget = -1;
    ApplyViewport(g.outW, g.outH);
    BindProgram(Vs::Rv);
    BindRvLayout();
    BindBlend(0);
    BindDepth(false, false);
    BindTexture(dkMakeTextureHandle(g.sceneTex, kPresentSampler));
    struct V { float x, y, z, w, u, v; uint32_t c; };
    DkSpan s = RingAlloc(sizeof(V) * 3, 256);
    V* v = (V*)s.cpu;
    v[0] = V{-1.f, 1.f, 0.f, 1.f, 0.f, 0.f, 0xFFFFFFFFu};
    v[1] = V{3.f, 1.f, 0.f, 1.f, 2.f, 0.f, 0xFFFFFFFFu};
    v[2] = V{-1.f, -3.f, 0.f, 1.f, 0.f, 2.f, 0xFFFFFFFFu};
    DkVtxBufferState bs{28, 0};
    dkCmdBufBindVtxBufferState(g.cmd, &bs, 1);
    g.strideCount = ~0u;
    dkCmdBufBindVtxBuffer(g.cmd, 0, s.gpu, sizeof(V) * 3);
    dkCmdBufDraw(g.cmd, DkPrimitive_Triangles, 3, 1, 0, 0);
    FrameSlot& f = g.frames[g.frame];
    dkCmdBufSignalFence(g.cmd, &f.fence, false);
    f.pending = true;
    SubmitList(false);
    dkQueuePresentImage(g.queue, g.swapchain, slot);
    g.stats.ringPeak = std::max<uint64_t>(g.stats.ringPeak, f.used);
    ++g.stats.frames;
    ++g.serial;
    g.frame = (g.frame + 1) % kFrames;
    BeginFrame();
}

void DkClearScene(float r, float gr, float b, float a) {
    if (!g.ready) return;
    BindTarget(0);
    dkCmdBufClearColorFloat(g.cmd, 0, DkColorMask_RGBA, r, gr, b, a);
}

uint32_t DkTargetCreate(int w, int h) {
    if (!g.ready || w < 1 || h < 1 || w > 4096 || h > 4096) return 0;
    const uint32_t texId = AllocTexId();
    if (!texId) return 0;
    if (!CreateImage(texId, w, h, 1, DkImageFormat_RGBA8_Unorm, DkImageFlags_UsageRender)) {
        g.tex[texId] = Texture{}; g.freeTex.push_back(texId); return 0;
    }
    g.tex[texId].target = true;
    Target t;
    t.used = true; t.tex = texId; t.w = w; t.h = h;
    // v0.81 render targets use a 16-bit depth renderbuffer.
    if (!CreateDepth(&t.depth, &t.depthOff, &t.depthSize, w, h, DkImageFormat_Z16)) { ReleaseTexId(texId); return 0; }
    uint32_t id = 0;
    for (uint32_t i = 1; i < g.targets.size(); ++i) if (!g.targets[i].used) { id = i; break; }
    if (!id) { g.targets.emplace_back(); id = (uint32_t)g.targets.size() - 1; }
    g.targets[id] = t;
    ++g.stats.targets;
    return id;
}

void DkTargetDestroy(uint32_t id) {
    if (!id || id >= g.targets.size() || !g.targets[id].used) return;
    Target& t = g.targets[id];
    ReleaseTexId(t.tex);
    g.deferred.push_back(Deferred{g.serial, 0, t.depthOff, t.depthSize});
    if (g.boundTarget == (int)id) BindTarget(0);
    t = Target{};
}

uint32_t DkTargetTexture(uint32_t id) { return id < g.targets.size() ? g.targets[id].tex : 0; }

void DkTargetBind(uint32_t id) {
    if (!g.ready) return;
    if (id >= g.targets.size() || !g.targets[id].used) id = 0;
    if (g.boundTarget == (int)id) return;
    // Rendering into a target and later sampling it are ordered by a fragment barrier
    // plus texture-cache invalidation whenever the bound target changes.
    if (g.boundTarget >= 0) dkCmdBufBarrier(g.cmd, DkBarrier_Fragments, DkInvalidateFlags_Image);
    BindTarget(id);
}

void DkClear(uint32_t flags, uint32_t argb, float depth) {
    if (!g.ready) return;
    if (g.boundTarget < 0) BindTarget(0);
    if (flags & 1u) {
        dkCmdBufClearColorFloat(g.cmd, 0, DkColorMask_RGBA, ((argb >> 16) & 255) / 255.0f,
                                ((argb >> 8) & 255) / 255.0f, (argb & 255) / 255.0f, ((argb >> 24) & 255) / 255.0f);
    }
    if (flags & 6u) dkCmdBufClearDepthStencil(g.cmd, (flags & 2u) != 0, depth, (flags & 4u) ? 0xFF : 0, 0);
}

uint32_t DkTextureCreate(int w, int h, uint32_t levels) {
    if (!g.ready || w < 1 || h < 1 || w > 4096 || h > 4096) return 0;
    const uint32_t id = AllocTexId();
    if (!id) return 0;
    const uint32_t full = LevelsFor(w, h);
    const uint32_t count = levels ? std::min(levels, full) : full;
    if (!CreateImage(id, w, h, count ? count : 1, DkImageFormat_RGBA8_Unorm, 0)) {
        g.tex[id] = Texture{}; g.freeTex.push_back(id); return 0;
    }
    g.stats.textureLive++;
    return id;
}

bool DkTextureUpload(uint32_t id, const uint8_t* rgba, const uint8_t* mips) {
    if (!id || id >= g.tex.size() || !g.tex[id].used || g.tex[id].target || !rgba) return false;
    Texture& t = g.tex[id];
    // v0.91: every level starts on a 256-byte boundary of the staging memory (the
    // copy engine reads small levels - 8x1, 2x1, 1x1 - from aligned sources).
    constexpr uint64_t kStageAlign = 256;
    uint64_t bytes = 0;
    for (uint32_t l = 0; l < t.levels; ++l)
        bytes += ((uint64_t)std::max(1, t.w >> l) * std::max(1, t.h >> l) * 4 + kStageAlign - 1) & ~(kStageAlign - 1);
    DkSpan s = RingAlloc((size_t)bytes, 256);
    if (!s.cpu) return false;
    uint8_t* staged = (uint8_t*)s.cpu;
    size_t levelOffset[16]{};
    {
        size_t at = 0;
        for (uint32_t l = 0; l < t.levels && l < 16; ++l) {
            levelOffset[l] = at;
            at += ((size_t)std::max(1, t.w >> l) * std::max(1, t.h >> l) * 4 + kStageAlign - 1) & ~(size_t)(kStageAlign - 1);
        }
    }
    std::memcpy(staged, rgba, (size_t)t.w * t.h * 4);
    if (mips && t.levels > 1) {
        // The game's own lower levels, tightly packed by the caller.
        size_t from = 0;
        for (uint32_t l = 1; l < t.levels && l < 16; ++l) {
            const size_t n = (size_t)std::max(1, t.w >> l) * std::max(1, t.h >> l) * 4;
            std::memcpy(staged + levelOffset[l], mips + from, n);
            from += n;
        }
    }
    // Otherwise a box-filtered chain (what glGenerateMipmap produced on the GLES
    // path), computed from cached CPU copies and streamed once into staging.
    static std::vector<uint8_t> prevBuf, nextBuf;
    const uint8_t* prev = rgba;
    for (uint32_t l = 1; !mips && l < t.levels && l < 16; ++l) {
        const int pw = std::max(1, t.w >> (l - 1)), ph = std::max(1, t.h >> (l - 1));
        const int w = std::max(1, t.w >> l), h = std::max(1, t.h >> l);
        nextBuf.resize((size_t)w * h * 4);
        for (int y = 0; y < h; ++y) {
            const int y0 = std::min(ph - 1, y * 2), y1 = std::min(ph - 1, y * 2 + 1);
            for (int x = 0; x < w; ++x) {
                const int x0 = std::min(pw - 1, x * 2), x1 = std::min(pw - 1, x * 2 + 1);
                const uint8_t* a = prev + ((size_t)y0 * pw + x0) * 4;
                const uint8_t* b = prev + ((size_t)y0 * pw + x1) * 4;
                const uint8_t* c = prev + ((size_t)y1 * pw + x0) * 4;
                const uint8_t* d = prev + ((size_t)y1 * pw + x1) * 4;
                uint8_t* o = &nextBuf[((size_t)y * w + x) * 4];
                for (int k = 0; k < 4; ++k) o[k] = (uint8_t)((a[k] + b[k] + c[k] + d[k] + 2) >> 2);
            }
        }
        std::memcpy(staged + levelOffset[l], nextBuf.data(), nextBuf.size());
        prevBuf.swap(nextBuf);
        prev = prevBuf.data();
    }
    // Earlier draws in this command stream may still sample the previous contents.
    if (t.lastSerial) dkCmdBufBarrier(g.cmd, DkBarrier_Full, 0);
    uint64_t copied = 0;
    for (uint32_t l = 0; l < t.levels && l < 16; ++l) {
        const uint32_t w = (uint32_t)std::max(1, t.w >> l), h = (uint32_t)std::max(1, t.h >> l);
        DkImageView v;
        dkImageViewDefaults(&v, &t.image);
        v.mipLevelOffset = (uint8_t)l;
        v.mipLevelCount = 1;
        DkCopyBuf src{s.gpu + levelOffset[l], w * 4, 0};
        DkImageRect rect{0, 0, 0, w, h, 1};
        dkCmdBufCopyBufferToImage(g.cmd, &src, &v, &rect, 0);
        copied += (uint64_t)w * h * 4;
    }
    dkCmdBufBarrier(g.cmd, DkBarrier_Full, DkInvalidateFlags_Image | (g.descDirty ? DkInvalidateFlags_Descriptors : 0));
    g.descDirty = false;
    t.lastSerial = g.serial;
    g.texHandle = ~0u;
    ++g.stats.textureUploads;
    g.stats.textureBytes += copied;
    return true;
}

void DkTextureDestroy(uint32_t id) {
    if (!id || id >= g.tex.size() || !g.tex[id].used || g.tex[id].target) return;
    ReleaseTexId(id);
    if (g.stats.textureLive) --g.stats.textureLive;
}

uint32_t DkWhiteTexture() { return 0; }
bool DkTextureNpot(uint32_t id) {
    if (id >= g.tex.size()) return false;
    const Texture& t = g.tex[id];
    return (t.w & (t.w - 1)) || (t.h & (t.h - 1));
}
uint64_t DkTextureBytes(uint32_t id) { return id < g.tex.size() ? g.tex[id].poolSize : 0; }

void DkDraw(const DkDrawCall& d) {
    if (!g.ready || !d.count) return;
    if (g.boundTarget < 0) BindTarget(0);
    if (g.descDirty) {
        // New image descriptors were written with inline data; make the 3D engine
        // drain and drop cached headers before any draw can reference them.
        dkCmdBufBarrier(g.cmd, DkBarrier_Primitives, DkInvalidateFlags_Descriptors);
        g.descDirty = false;
    }
    BindProgram(d.vs);
    if (d.vs == Vs::Mesh) {
        BindMeshLayout(d);
        if (!g.uniformsValid || std::memcmp(&g.lastUniforms, d.uniforms, sizeof(DkMeshUniforms)) != 0) {
            dkCmdBufPushConstants(g.cmd, g.uboMesh, kUboSize, 0, sizeof(DkMeshUniforms), d.uniforms);
            g.lastUniforms = *d.uniforms;
            g.uniformsValid = true;
            ++g.stats.uniformPushes;
        }
        if (d.paletteAddr && d.paletteAddr != g.paletteAddr) {
            dkCmdBufBindUniformBuffer(g.cmd, DkStage_Vertex, 1, d.paletteAddr, kPaletteSize);
            g.paletteAddr = d.paletteAddr;
        }
    } else {
        BindRvLayout();
    }
    BindBuffers(d);
    BindBlend(d.blend);
    BindDepth(d.depthTest, d.depthWrite);
    const Texture* t = d.texture < g.tex.size() ? &g.tex[d.texture] : nullptr;
    const uint32_t texId = t && t->used ? d.texture : 0;
    const bool mips = g.tex[texId].levels > 1;
    BindTexture(dkMakeTextureHandle(texId, SamplerFor(mips, d.clampU, d.clampV)));
    if (g.tex[texId].lastSerial < g.serial) g.tex[texId].lastSerial = g.serial;
    if (d.indexed) {
        dkCmdBufBindIdxBuffer(g.cmd, DkIdxFormat_Uint16, d.indexAddr);
        dkCmdBufDrawIndexed(g.cmd, (DkPrimitive)d.prim, d.count, 1, 0, d.vertexOffset, 0);
    } else {
        dkCmdBufDraw(g.cmd, (DkPrimitive)d.prim, d.count, 1, d.firstVertex, 0);
    }
    ++g.stats.draws;
    if (++g.drawsInList >= kDrawsPerSubmit) {
        // Hand the GPU what is recorded so far. State persists across lists in a queue.
        SubmitList(true);
    }
}

uint64_t DkFrameSerial() { return g.stats.frames; }
DkStats DkGetStats() {
    DkStats s = g.stats;
    s.textureLive = g.stats.textureLive;
    return s;
}

void DkPrintStats(const char* tag) {
    const DkStats& s = g.stats;
    std::printf("[dk] %s frames=%llu draws=%llu uniformPushes=%llu stateBinds=%llu ringPeak=%lluKB texUploads=%llu texMB=%.1f live=%llu targets=%llu pool=%u/%uMB peak=%uMB output=%ux%u scene=%ux%u\n",
                tag, (unsigned long long)s.frames, (unsigned long long)s.draws, (unsigned long long)s.uniformPushes,
                (unsigned long long)s.stateBinds, (unsigned long long)(s.ringPeak >> 10),
                (unsigned long long)s.textureUploads, s.textureBytes / 1048576.0, (unsigned long long)s.textureLive,
                (unsigned long long)s.targets, g.pool.Used() >> 20, g.pool.Size() >> 20, g.pool.Peak() >> 20,
                s.outputW, s.outputH, s.sceneW, s.sceneH);
}

#if defined(TJ_HARNESS)
bool DkSelfTest(unsigned frames) {
    if (!g.ready) return false;
    struct V { float x, y, z, w, u, v; uint32_t c; };
    auto quad = [](float x0, float y0, float x1, float y1, float z, uint32_t color, DkDrawCall& d) {
        DkSpan vb = DkAlloc(sizeof(V) * 4, 16), ib = DkAlloc(12, 16);
        if (!vb.cpu || !ib.cpu) return false;
        V* v = (V*)vb.cpu;
        v[0] = V{x0, y0, z, 1, 0, 0, color}; v[1] = V{x1, y0, z, 1, 1, 0, color};
        v[2] = V{x1, y1, z, 1, 1, 1, color}; v[3] = V{x0, y1, z, 1, 0, 1, color};
        const uint16_t idx[6] = {0, 1, 2, 0, 2, 3}; std::memcpy(ib.cpu, idx, sizeof idx);
        d.vs = Vs::Rv; d.prim = DkPrimitive_Triangles; d.indexed = true; d.count = 6; d.indexAddr = ib.gpu;
        d.numBuffers = 1; d.bufAddr[0] = vb.gpu; d.bufSize[0] = sizeof(V) * 4; d.bufStride[0] = sizeof(V);
        return true;
    };
    std::vector<uint8_t> px(64 * 64 * 4), np(48 * 20 * 4);
    for (size_t i = 0; i < px.size(); ++i) px[i] = (uint8_t)(i * 7);
    for (size_t i = 0; i < np.size(); ++i) np[i] = (uint8_t)(255 - i);
    unsigned ok = 0;
    for (unsigned f = 0; f < frames; ++f) {
        const uint32_t tex = DkTextureCreate(64, 64), npot = DkTextureCreate(48, 20);
        if (!tex || !npot || !DkTextureUpload(tex, px.data()) || !DkTextureUpload(npot, np.data())) return false;
        const uint32_t target = DkTargetCreate(128 + 16 * (f & 3), 64);
        if (!target) return false;
        DkTargetBind(target);
        DkClear(1 | 2 | 4, 0xFF203040u, 1.0f);
        for (int mode = 0; mode < 8; ++mode) {
            DkDrawCall d;
            if (!quad(-1.f + mode * .2f, -1.f, -.6f + mode * .2f, 1.f, .5f, 0xFFFFFFFFu, d)) return false;
            d.texture = (mode & 1) ? npot : tex; d.blend = (uint8_t)(mode % 3);
            d.depthTest = (mode & 2) != 0; d.depthWrite = (mode & 4) != 0; d.clampU = (mode & 2) != 0; d.clampV = (mode & 4) != 0;
            DkDraw(d);
        }
        std::vector<uint8_t> px2(px); for (auto& b : px2) b ^= 0x5A;   // re-upload after use (barrier path)
        if (!DkTextureUpload(tex, px2.data())) return false;
        DkTargetBind(0);
        DkClear(1 | 2, 0xFF000000u, 1.0f);
        DkDrawCall s;
        if (!quad(-.5f, -.5f, .5f, .5f, .25f, 0xFFFFFFFFu, s)) return false;
        s.texture = DkTargetTexture(target); s.blend = 1; s.depthTest = true; s.depthWrite = true; s.clampU = s.clampV = true;
        DkDraw(s);
        DkDrawCall t;
        if (!quad(.5f, .5f, .9f, .9f, .1f, 0x80FFFFFFu, t)) return false;
        t.texture = tex; t.blend = 2; t.depthTest = false; t.depthWrite = false;
        DkDraw(t);
        DkPresent();
        DkTargetDestroy(target);
        DkTextureDestroy(tex); DkTextureDestroy(npot);
        ++ok;
    }
    std::printf("[dk-selftest] frames=%u textures, NPOT, re-upload, render targets, blend/depth/clamp states OK\n", ok);
    DkPrintStats("selftest");
    return ok == frames;
}
#endif

}
