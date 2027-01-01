// WOTW-NX v0.90 deko3d graphics backend.
//
// The HLE layer in main.cpp decides WHAT the original game draws (semantic D3D
// bridge, unchanged from v0.81). This backend records it directly into deko3d
// command lists:
//   * guest vertex bytes are copied verbatim into a per-frame GPU upload ring
//     and fetched by the GPU with the guest's own stride/offsets (no CPU decode);
//   * skinning, character lighting, particle billboarding and the world transform
//     run in the mesh vertex shader (exactly the v0.81 CPU math);
//   * D3D triangle lists, strips and fans use native GPU topologies;
//   * textures are decoded once into GPU images with GPU-generated mipmaps.
// The v0.81 GLES renderer remains in the binary as the rollback path
// (wotw.ini renderer=gl, or hold ZL while the game starts).
#pragma once
#include <cstddef>
#include <cstdint>

namespace tj::gfx {

// std140 layout of mesh_vsh.glsl's Draw block.
struct DkMeshUniforms {
    float m[4][4];
    float origin[4];
    float uvScale[4];
    float L1[4], C1[4], L2[4], C2[4], A[4];
    int32_t flags[4];
};
static_assert(sizeof(DkMeshUniforms) == 192, "mesh uniform block layout");
enum : int32_t {
    MeshSkinned = 1, MeshLight = 2, MeshParticle = 4, MeshUV = 8, MeshColor = 16, MeshUV2 = 32
};

// Vertex attribute sources of the mesh shader (locations 0..6).
enum MeshAttr : uint8_t { AttrPos = 0, AttrUV, AttrColor, AttrNormal, AttrBones, AttrWeights, AttrUV2, AttrCount };
struct DkAttrSource { bool present = false; uint8_t buffer = 0; uint16_t offset = 0; };

enum class Vs : uint8_t { Rv = 0, Mesh = 1 };

struct DkDrawCall {
    Vs vs = Vs::Mesh;
    uint8_t prim = 4;            // DkPrimitive
    bool indexed = false;
    uint8_t blend = 1;           // 0 off, 1 SRC_ALPHA/ONE_MINUS_SRC_ALPHA, 2 SRC_ALPHA/ONE
    bool depthTest = true, depthWrite = true;
    bool clampU = false, clampV = false;
    uint32_t texture = 0;        // backend texture id (0 = white)
    uint32_t count = 0;          // indices (indexed) or vertices
    int32_t vertexOffset = 0;    // indexed: added to every index
    uint32_t firstVertex = 0;    // non-indexed
    uint64_t indexAddr = 0;      // uint16 indices
    uint32_t numBuffers = 0;
    uint64_t bufAddr[3]{};
    uint32_t bufSize[3]{}, bufStride[3]{};
    DkAttrSource attr[AttrCount];      // Vs::Mesh only
    const DkMeshUniforms* uniforms = nullptr; // Vs::Mesh only
    uint64_t paletteAddr = 0;          // Vs::Mesh skinned: 304 vec4 snapshot
};

struct DkSpan { void* cpu = nullptr; uint64_t gpu = 0; };

struct DkStats {
    uint64_t draws = 0, frames = 0, ringBytes = 0, ringPeak = 0, midFrameFlushes = 0;
    uint64_t textureUploads = 0, textureBytes = 0, textureLive = 0, targets = 0;
    uint64_t stateBinds = 0, uniformPushes = 0, paletteCopies = 0;
    uint32_t outputW = 0, outputH = 0, sceneW = 0, sceneH = 0;
};

// ---- lifecycle -------------------------------------------------------------
// renderScale: percent of the output resolution used for the 3D scene (20..100).
bool DkInit(unsigned renderScale);
void DkShutdown();
bool DkReady();
const char* DkLastError();

// Output resolution follows the console mode: 1280x720 handheld, 1920x1080 docked.
// Called once per frame; recreates the swapchain only on an actual mode change.
void DkPollOutputMode();
void DkSceneSize(int* w, int* h);

// ---- frame -------------------------------------------------------------------
// Present the scene (scaled blit), submit, and begin recording the next frame.
void DkPresent();
// Total GPU-side reset of the current scene contents (startup/error screens).
void DkClearScene(float r, float g, float b, float a);

// ---- per-frame upload ring ---------------------------------------------------
// Valid until the frame that allocated it has been executed by the GPU.
DkSpan DkAlloc(size_t bytes, size_t align = 256);
// GPU address of a CPU pointer previously returned by DkAlloc (same frame).
uint64_t DkGpuAddrOf(const void* cpu);

// ---- render targets ----------------------------------------------------------
// id 0 is the scene. Created targets are also textures (DkTargetTexture).
uint32_t DkTargetCreate(int w, int h);
void DkTargetDestroy(uint32_t id);
uint32_t DkTargetTexture(uint32_t id);
void DkTargetBind(uint32_t id);
void DkClear(uint32_t flags, uint32_t argb, float depth); // D3DCLEAR bits: 1 color, 2 depth, 4 stencil

// ---- textures ----------------------------------------------------------------
// RGBA8 textures. Power-of-two textures receive a full mip chain when requested
// (the GLES path's glGenerateMipmap rule); NPOT textures have one level.
// levels: 0 = full chain down to 1x1 (power-of-two only), otherwise at most that
// many levels (v0.91: the game's own D3D mip count, never deeper than the original).
uint32_t DkTextureCreate(int w, int h, uint32_t levels = 0);
// Upload the base level (w*h*4 bytes RGBA, tightly packed rows). The mip chain
// is box-filtered on the CPU; copies are recorded in the current command stream,
// so earlier draws keep the previous contents and later draws see the new ones.
// mips: optional RGBA of levels 1..n-1 concatenated (the game's own mip data);
// without it the levels are box-filtered from level 0.
bool DkTextureUpload(uint32_t id, const uint8_t* rgba, const uint8_t* mips = nullptr);
void DkTextureDestroy(uint32_t id);
uint32_t DkWhiteTexture();
bool DkTextureNpot(uint32_t id);
uint64_t DkTextureBytes(uint32_t id);

// ---- draws -------------------------------------------------------------------
void DkDraw(const DkDrawCall& call);

DkStats DkGetStats();
// Increments at every DkPresent: ring allocations are valid for the current serial.
uint64_t DkFrameSerial();
void DkPrintStats(const char* tag);
#if defined(TJ_HARNESS)
// Harness only: exercises textures (mipmapped/NPOT, re-upload), render targets
// (create/bind/clear/draw/sample/destroy) and every blend/depth/clamp state over
// several presented frames. Returns false on any backend failure.
bool DkSelfTest(unsigned frames);
#endif

}
