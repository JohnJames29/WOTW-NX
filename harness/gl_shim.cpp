// WOTW-NX deterministic host harness: EGL + the OpenGL ES 2.0 subset used by the
// v0.81 renderer. Every draw is folded into a per-frame stream hash. On capture
// frames (or with --raster-all) draws are rasterized by a reference software
// implementation of the runtime's single shader (texture * vertex colour with the
// optional raw-3D transform), so images can be compared between builds.
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>
#include <string>
#include <algorithm>
#include "harness.h"

namespace {
struct Tex { int w = 0, h = 0; std::vector<std::vector<uint32_t>> levels; GLint minF = GL_NEAREST_MIPMAP_LINEAR, magF = GL_LINEAR, wrapS = GL_REPEAT, wrapT = GL_REPEAT; uint64_t hash = 0; };
struct Buf { std::vector<uint8_t> data; };
struct Rb { int w = 0, h = 0; GLenum fmt = 0; std::vector<float> depth; };
struct Fbo { GLuint color = 0, depth = 0; };
struct Attr { GLint size = 4; GLenum type = GL_FLOAT; GLboolean norm = GL_FALSE; GLsizei stride = 0; uintptr_t off = 0; GLuint buffer = 0; bool enabled = false; };

std::map<GLuint, Tex> g_tex; std::map<GLuint, Buf> g_buf; std::map<GLuint, Rb> g_rb; std::map<GLuint, Fbo> g_fbo;
GLuint g_nextName = 1;
GLuint g_arrayBuf = 0, g_elemBuf = 0, g_tex2d = 0, g_fb = 0, g_rbBound = 0, g_program = 0;
Attr g_attr[8];
float u_flip = 0, u_raw3d = 0, u_m[4][4] = {}, u_origin[3] = {};
bool g_blend = false, g_depthTest = false, g_cull = false, g_scissor = false;
GLenum g_bsrc = GL_ONE, g_bdst = GL_ZERO, g_depthFunc = GL_LESS;
bool g_depthMask = true, g_colorMask[4] = { true, true, true, true };
float g_clearColor[4] = {}, g_clearDepth = 1;
GLint g_vp[4] = { 0, 0, 1280, 720 };
GLenum g_error = GL_NO_ERROR;
const int kWinW = 1280, kWinH = 720;
std::vector<uint32_t> g_winColor(kWinW * kWinH); std::vector<float> g_winDepth(kWinW * kWinH, 1.0f);
bool g_rasterAll = false;
bool g_raster = false;           // rasterize this frame
bool g_noHash = false;           // profiling: count draws only
uint64_t g_frameHash = 1469598103934665603ull, g_frameDraws = 0, g_frameTris = 0;
FILE* g_frameLog = nullptr;
std::string g_captureDir = "captures";

inline uint64_t mix(uint64_t h, uint64_t v) { h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); return h * 0x100000001B3ull; }
uint64_t hashBytes(const void* p, size_t n) {
    const uint8_t* b = (const uint8_t*)p; uint64_t h = 1469598103934665603ull;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) { uint64_t v; memcpy(&v, b + i, 8); h = (h ^ v) * 0x100000001B3ull; h ^= h >> 29; }
    for (; i < n; ++i) h = (h ^ b[i]) * 0x100000001B3ull;
    return h;
}

struct Surface { uint32_t* color; float* depth; int w, h; Tex* colorTex; };
Surface currentSurface() {
    if (!g_fb) return { g_winColor.data(), g_winDepth.data(), kWinW, kWinH, nullptr };
    Fbo& f = g_fbo[g_fb];
    Tex* t = f.color ? &g_tex[f.color] : nullptr;
    Rb* r = f.depth ? &g_rb[f.depth] : nullptr;
    if (t && t->levels.empty()) t->levels.emplace_back((size_t)t->w * t->h);
    if (r && r->depth.size() != (size_t)r->w * r->h) r->depth.assign((size_t)r->w * r->h, 1.0f);
    return { t ? t->levels[0].data() : nullptr, r ? r->depth.data() : nullptr, t ? t->w : (r ? r->w : 0), t ? t->h : (r ? r->h : 0), t };
}

// ------------------------------------------------------------------ sampling
inline void unpack(uint32_t c, float o[4]) { o[0] = (c & 255) / 255.f; o[1] = ((c >> 8) & 255) / 255.f; o[2] = ((c >> 16) & 255) / 255.f; o[3] = (c >> 24) / 255.f; }
inline uint32_t pack(const float c[4]) {
    auto q = [](float f) { int v = (int)(f * 255.f + 0.5f); return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v); };
    return q(c[0]) | (q(c[1]) << 8) | (q(c[2]) << 16) | (q(c[3]) << 24);
}
inline int wrapCoord(int i, int n, GLint mode) {
    if (mode == GL_REPEAT) { i %= n; if (i < 0) i += n; return i; }
    return i < 0 ? 0 : i >= n ? n - 1 : i;
}
void sampleLevel(const Tex& t, int level, float u, float v, float out[4]) {
    const int w = std::max(1, t.w >> level), h = std::max(1, t.h >> level);
    const auto& px = t.levels[level];
    float x = u * w - 0.5f, y = v * h - 0.5f; int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
    float fx = x - x0, fy = y - y0;
    float c00[4], c10[4], c01[4], c11[4];
    unpack(px[(size_t)wrapCoord(y0, h, t.wrapT) * w + wrapCoord(x0, w, t.wrapS)], c00);
    unpack(px[(size_t)wrapCoord(y0, h, t.wrapT) * w + wrapCoord(x0 + 1, w, t.wrapS)], c10);
    unpack(px[(size_t)wrapCoord(y0 + 1, h, t.wrapT) * w + wrapCoord(x0, w, t.wrapS)], c01);
    unpack(px[(size_t)wrapCoord(y0 + 1, h, t.wrapT) * w + wrapCoord(x0 + 1, w, t.wrapS)], c11);
    for (int k = 0; k < 4; ++k) out[k] = (c00[k] * (1 - fx) + c10[k] * fx) * (1 - fy) + (c01[k] * (1 - fx) + c11[k] * fx) * fy;
}
void sample(const Tex* t, float u, float v, float lod, float out[4]) {
    if (!t || t->levels.empty()) { out[0] = out[1] = out[2] = out[3] = 0; return; }
    const bool mip = t->levels.size() > 1 && (t->minF == GL_LINEAR_MIPMAP_LINEAR || t->minF == GL_NEAREST_MIPMAP_LINEAR ||
                                               t->minF == GL_LINEAR_MIPMAP_NEAREST || t->minF == GL_NEAREST_MIPMAP_NEAREST);
    if (!mip || lod <= 0) { sampleLevel(*t, 0, u, v, out); return; }
    const float maxL = (float)(t->levels.size() - 1); if (lod > maxL) lod = maxL;
    int l0 = (int)lod; float f = lod - l0; int l1 = std::min(l0 + 1, (int)maxL);
    float a[4], b[4]; sampleLevel(*t, l0, u, v, a); sampleLevel(*t, l1, u, v, b);
    for (int k = 0; k < 4; ++k) out[k] = a[k] * (1 - f) + b[k] * f;
}

// ------------------------------------------------------------------ rasterizer
struct V { float x, y, z, w, u, v, c[4]; };
V lerpV(const V& a, const V& b, float t) {
    V r; r.x = a.x + (b.x - a.x) * t; r.y = a.y + (b.y - a.y) * t; r.z = a.z + (b.z - a.z) * t; r.w = a.w + (b.w - a.w) * t;
    r.u = a.u + (b.u - a.u) * t; r.v = a.v + (b.v - a.v) * t; for (int k = 0; k < 4; ++k) r.c[k] = a.c[k] + (b.c[k] - a.c[k]) * t; return r;
}
int clipPoly(V* in, int n, V* out, int plane) {
    auto d = [&](const V& p) { switch (plane) { case 0: return p.z + p.w; case 1: return p.w - p.z; default: return p.w - 1e-5f; } };
    int m = 0;
    for (int i = 0; i < n; ++i) {
        const V& a = in[i]; const V& b = in[(i + 1) % n]; float da = d(a), db = d(b);
        if (da >= 0) out[m++] = a;
        if ((da >= 0) != (db >= 0)) out[m++] = lerpV(a, b, da / (da - db));
    }
    return m;
}
bool depthPass(float z, float d) {
    switch (g_depthFunc) {
    case GL_NEVER: return false; case GL_LESS: return z < d; case GL_EQUAL: return z == d; case GL_LEQUAL: return z <= d;
    case GL_GREATER: return z > d; case GL_NOTEQUAL: return z != d; case GL_GEQUAL: return z >= d; default: return true;
    }
}
void blendFactor(GLenum f, const float s[4], const float d[4], float o[4]) {
    switch (f) {
    case GL_ZERO: o[0] = o[1] = o[2] = o[3] = 0; break; case GL_ONE: o[0] = o[1] = o[2] = o[3] = 1; break;
    case GL_SRC_ALPHA: o[0] = o[1] = o[2] = o[3] = s[3]; break; case GL_ONE_MINUS_SRC_ALPHA: o[0] = o[1] = o[2] = o[3] = 1 - s[3]; break;
    case GL_DST_ALPHA: o[0] = o[1] = o[2] = o[3] = d[3]; break; case GL_ONE_MINUS_DST_ALPHA: o[0] = o[1] = o[2] = o[3] = 1 - d[3]; break;
    case GL_SRC_COLOR: for (int k = 0; k < 4; ++k) o[k] = s[k]; break; case GL_DST_COLOR: for (int k = 0; k < 4; ++k) o[k] = d[k]; break;
    default: o[0] = o[1] = o[2] = o[3] = 1;
    }
}
void rasterTriangle(Surface& s, const Tex* tex, V v0, V v1, V v2) {
    V poly[12], tmp[12]; poly[0] = v0; poly[1] = v1; poly[2] = v2; int n = 3;
    n = clipPoly(poly, n, tmp, 2); if (n < 3) return;
    n = clipPoly(tmp, n, poly, 0); if (n < 3) return;
    n = clipPoly(poly, n, tmp, 1); if (n < 3) return;
    struct P { float x, y, z, iw, u, v, c[4]; } p[12];
    for (int i = 0; i < n; ++i) {
        const V& q = tmp[i]; float iw = 1.0f / q.w;
        p[i].x = (q.x * iw + 1) * 0.5f * g_vp[2] + g_vp[0]; p[i].y = (q.y * iw + 1) * 0.5f * g_vp[3] + g_vp[1];
        p[i].z = (q.z * iw + 1) * 0.5f; p[i].iw = iw; p[i].u = q.u * iw; p[i].v = q.v * iw; for (int k = 0; k < 4; ++k) p[i].c[k] = q.c[k] * iw;
    }
    for (int t = 1; t + 1 < n; ++t) {
        const P& a = p[0]; const P& b = p[t]; const P& c = p[t + 1];
        float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (std::fabs(area) < 1e-12f) continue;
        int minx = std::max(0, (int)std::floor(std::min({ a.x, b.x, c.x }))), maxx = std::min(s.w - 1, (int)std::ceil(std::max({ a.x, b.x, c.x })));
        int miny = std::max(0, (int)std::floor(std::min({ a.y, b.y, c.y }))), maxy = std::min(s.h - 1, (int)std::ceil(std::max({ a.y, b.y, c.y })));
        minx = std::max(minx, (int)g_vp[0]); miny = std::max(miny, (int)g_vp[1]);
        maxx = std::min(maxx, g_vp[0] + g_vp[2] - 1); maxy = std::min(maxy, g_vp[1] + g_vp[3] - 1);
        // Per-triangle LOD from texel/pixel area ratio.
        float lod = 0;
        if (tex && tex->levels.size() > 1) {
            float ua = a.u / a.iw * tex->w, va = a.v / a.iw * tex->h, ub = b.u / b.iw * tex->w, vb = b.v / b.iw * tex->h, uc = c.u / c.iw * tex->w, vc = c.v / c.iw * tex->h;
            float tarea = std::fabs((ub - ua) * (vc - va) - (uc - ua) * (vb - va));
            if (tarea > 0) lod = 0.5f * std::log2(tarea / std::fabs(area));
        }
        const float inv = 1.0f / area;
        for (int y = miny; y <= maxy; ++y) for (int x = minx; x <= maxx; ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((b.x - px) * (c.y - py) - (c.x - px) * (b.y - py)) * inv;
            float w1 = ((c.x - px) * (a.y - py) - (a.x - px) * (c.y - py)) * inv;
            float w2 = 1 - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            float z = w0 * a.z + w1 * b.z + w2 * c.z;
            size_t idx = (size_t)y * s.w + x;
            if (g_depthTest && s.depth) { if (!depthPass(z, s.depth[idx])) continue; }
            float iw = w0 * a.iw + w1 * b.iw + w2 * c.iw; float rw = 1.0f / iw;
            float u = (w0 * a.u + w1 * b.u + w2 * c.u) * rw, v = (w0 * a.v + w1 * b.v + w2 * c.v) * rw;
            float col[4]; for (int k = 0; k < 4; ++k) col[k] = (w0 * a.c[k] + w1 * b.c[k] + w2 * c.c[k]) * rw;
            float tc[4]; sample(tex, u, v, lod, tc);
            float src[4]; for (int k = 0; k < 4; ++k) src[k] = tc[k] * col[k];
            if (g_depthTest && g_depthMask && s.depth) s.depth[idx] = z;
            if (!s.color) continue;
            float dst[4]; unpack(s.color[idx], dst);
            float out[4];
            if (g_blend) { float fs[4], fd[4]; blendFactor(g_bsrc, src, dst, fs); blendFactor(g_bdst, src, dst, fd);
                for (int k = 0; k < 4; ++k) out[k] = std::min(1.0f, src[k] * fs[k] + dst[k] * fd[k]); }
            else for (int k = 0; k < 4; ++k) out[k] = src[k];
            for (int k = 0; k < 4; ++k) if (!g_colorMask[k]) out[k] = dst[k];
            s.color[idx] = pack(out);
        }
    }
}

V fetch(uint32_t i) {
    V r{}; float pos[4] = { 0, 0, 0, 1 }, uv[2] = { 0, 0 }, col[4] = { 1, 1, 1, 1 };
    for (int a = 0; a < 3; ++a) {
        const Attr& at = g_attr[a]; if (!at.enabled) continue;
        auto it = g_buf.find(at.buffer); if (it == g_buf.end()) continue;
        const int comp = at.size; const size_t esz = at.type == GL_FLOAT ? 4 : 1;
        const size_t stride = at.stride ? at.stride : comp * esz;
        const size_t off = at.off + (size_t)i * stride;
        if (off + comp * esz > it->second.data.size()) continue;
        const uint8_t* p = it->second.data.data() + off;
        float v[4] = { 0, 0, 0, 1 };
        for (int k = 0; k < comp; ++k) {
            if (at.type == GL_FLOAT) memcpy(&v[k], p + 4 * k, 4);
            else v[k] = at.norm ? p[k] / 255.f : p[k];
        }
        if (a == 0) memcpy(pos, v, 16); else if (a == 1) { uv[0] = v[0]; uv[1] = v[1]; } else memcpy(col, v, 16);
    }
    if (u_raw3d > 0.5f) {
        float p[4] = { pos[0] - u_origin[0], pos[1] - u_origin[1], pos[2] - u_origin[2], 1 };
        float c[4]; for (int r2 = 0; r2 < 4; ++r2) c[r2] = u_m[r2][0] * p[0] + u_m[r2][1] * p[1] + u_m[r2][2] * p[2] + u_m[r2][3] * p[3];
        c[2] = c[2] * 2 - c[3];
        memcpy(pos, c, 16);
    }
    r.x = pos[0]; r.y = pos[1]; r.z = pos[2]; r.w = pos[3];
    r.u = uv[0]; r.v = u_flip > 0.5f ? 1 - uv[1] : uv[1];
    memcpy(r.c, col, 16);
    return r;
}

void writePpm(const char* path, const uint32_t* px, int w, int h) {
    FILE* f = fopen(path, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    std::vector<uint8_t> row((size_t)w * 3);
    for (int y = h - 1; y >= 0; --y) {
        for (int x = 0; x < w; ++x) { uint32_t c = px[(size_t)y * w + x]; row[x * 3] = c & 255; row[x * 3 + 1] = (c >> 8) & 255; row[x * 3 + 2] = (c >> 16) & 255; }
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
}
} // namespace

extern "C" void harness_gl_configure(int rasterAll, const char* captureDir, const char* frameLog) {
    g_rasterAll = rasterAll != 0; g_raster = g_rasterAll; g_noHash = rasterAll < 0; if (g_noHash) { g_rasterAll = false; g_raster = false; }
    if (captureDir) g_captureDir = captureDir;
    if (frameLog) g_frameLog = fopen(frameLog, "wb");
}
extern "C" uint64_t harness_gl_frame_hash(void) { return g_frameHash; }

extern "C" {
// ------------------------------------------------------------------ EGL
EGLDisplay eglGetDisplay(EGLNativeDisplayType) { return (EGLDisplay)1; }
EGLBoolean eglInitialize(EGLDisplay, EGLint* a, EGLint* b) { if (a) *a = 1; if (b) *b = 5; return EGL_TRUE; }
EGLBoolean eglBindAPI(EGLenum) { return EGL_TRUE; }
EGLBoolean eglChooseConfig(EGLDisplay, const EGLint*, EGLConfig* c, EGLint, EGLint* n) { if (c) *c = (EGLConfig)1; if (n) *n = 1; return EGL_TRUE; }
EGLSurface eglCreateWindowSurface(EGLDisplay, EGLConfig, EGLNativeWindowType, const EGLint*) { return (EGLSurface)1; }
EGLContext eglCreateContext(EGLDisplay, EGLConfig, EGLContext, const EGLint*) { return (EGLContext)1; }
EGLBoolean eglMakeCurrent(EGLDisplay, EGLSurface, EGLSurface, EGLContext) { return EGL_TRUE; }
EGLBoolean eglSwapInterval(EGLDisplay, EGLint) { return EGL_TRUE; }
EGLBoolean eglQuerySurface(EGLDisplay, EGLSurface, EGLint attr, EGLint* v) { *v = attr == EGL_WIDTH ? kWinW : kWinH; return EGL_TRUE; }
EGLint eglGetError(void) { return EGL_SUCCESS; }
EGLBoolean eglDestroyContext(EGLDisplay, EGLContext) { return EGL_TRUE; }
EGLBoolean eglDestroySurface(EGLDisplay, EGLSurface) { return EGL_TRUE; }
EGLBoolean eglTerminate(EGLDisplay) { return EGL_TRUE; }
EGLBoolean eglSwapBuffers(EGLDisplay, EGLSurface) {
    if (g_frameLog) fprintf(g_frameLog, "%u %016llx %llu %llu\n", harness_frame + 1, (unsigned long long)g_frameHash,
                            (unsigned long long)g_frameDraws, (unsigned long long)g_frameTris);
    if (g_raster && harness_capture_requested()) {
        char path[1024]; snprintf(path, sizeof path, "%s/%s.ppm", g_captureDir.c_str(), harness_capture_name());
        writePpm(path, g_winColor.data(), kWinW, kWinH);
        harness_note("[harness] captured %s at frame %u hash=%016llx\n", path, harness_frame, (unsigned long long)g_frameHash);
    }
    g_frameHash = 1469598103934665603ull; g_frameDraws = g_frameTris = 0;
    harness_on_present();
    g_raster = g_rasterAll || harness_capture_requested();
    return EGL_TRUE;
}

// ------------------------------------------------------------------ GLES2 objects
GLenum glGetError(void) { GLenum e = g_error; g_error = GL_NO_ERROR; return e; }
void glGenBuffers(GLsizei n, GLuint* o) { for (GLsizei i = 0; i < n; ++i) { o[i] = g_nextName++; g_buf[o[i]]; } }
void glDeleteBuffers(GLsizei n, const GLuint* o) { for (GLsizei i = 0; i < n; ++i) g_buf.erase(o[i]); }
void glBindBuffer(GLenum t, GLuint b) { if (t == GL_ARRAY_BUFFER) g_arrayBuf = b; else g_elemBuf = b; }
void glBufferData(GLenum t, GLsizeiptr n, const void* d, GLenum) {
    Buf& b = g_buf[t == GL_ARRAY_BUFFER ? g_arrayBuf : g_elemBuf]; b.data.resize((size_t)n);
    if (d && n) memcpy(b.data.data(), d, (size_t)n);
}
void glGenTextures(GLsizei n, GLuint* o) { for (GLsizei i = 0; i < n; ++i) { o[i] = g_nextName++; g_tex[o[i]]; } }
void glDeleteTextures(GLsizei n, const GLuint* o) { for (GLsizei i = 0; i < n; ++i) g_tex.erase(o[i]); }
void glBindTexture(GLenum, GLuint t) { g_tex2d = t; }
void glActiveTexture(GLenum) {}
void glTexParameteri(GLenum, GLenum p, GLint v) {
    Tex& t = g_tex[g_tex2d];
    if (p == GL_TEXTURE_MIN_FILTER) t.minF = v; else if (p == GL_TEXTURE_MAG_FILTER) t.magF = v;
    else if (p == GL_TEXTURE_WRAP_S) t.wrapS = v; else if (p == GL_TEXTURE_WRAP_T) t.wrapT = v;
}
void glTexImage2D(GLenum, GLint level, GLint, GLsizei w, GLsizei h, GLint, GLenum fmt, GLenum type, const void* px) {
    Tex& t = g_tex[g_tex2d];
    if (level != 0) return;
    t.w = w; t.h = h; t.levels.assign(1, std::vector<uint32_t>((size_t)w * h));
    if (px && fmt == GL_RGBA && type == GL_UNSIGNED_BYTE) memcpy(t.levels[0].data(), px, (size_t)w * h * 4);
    t.hash = px ? hashBytes(px, (size_t)w * h * 4) : 0;
}
void glGenerateMipmap(GLenum) {
    Tex& t = g_tex[g_tex2d]; if (t.levels.empty()) return;
    t.levels.resize(1); int w = t.w, h = t.h;
    while (w > 1 || h > 1) {
        int nw = std::max(1, w / 2), nh = std::max(1, h / 2); const auto& src = t.levels.back(); std::vector<uint32_t> dst((size_t)nw * nh);
        for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) {
            float acc[4] = {}; int cnt = 0;
            for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx) {
                int sx = std::min(w - 1, x * 2 + dx), sy = std::min(h - 1, y * 2 + dy); float c[4]; unpack(src[(size_t)sy * w + sx], c);
                for (int k = 0; k < 4; ++k) acc[k] += c[k]; ++cnt;
            }
            for (int k = 0; k < 4; ++k) acc[k] /= cnt; dst[(size_t)y * nw + x] = pack(acc);
        }
        t.levels.push_back(std::move(dst)); w = nw; h = nh;
    }
}
void glGenFramebuffers(GLsizei n, GLuint* o) { for (GLsizei i = 0; i < n; ++i) { o[i] = g_nextName++; g_fbo[o[i]]; } }
void glDeleteFramebuffers(GLsizei n, const GLuint* o) { for (GLsizei i = 0; i < n; ++i) g_fbo.erase(o[i]); }
void glBindFramebuffer(GLenum, GLuint f) { g_fb = f; }
void glFramebufferTexture2D(GLenum, GLenum, GLenum, GLuint t, GLint) { g_fbo[g_fb].color = t; }
void glFramebufferRenderbuffer(GLenum, GLenum, GLenum, GLuint r) { g_fbo[g_fb].depth = r; }
GLenum glCheckFramebufferStatus(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }
void glGenRenderbuffers(GLsizei n, GLuint* o) { for (GLsizei i = 0; i < n; ++i) { o[i] = g_nextName++; g_rb[o[i]]; } }
void glDeleteRenderbuffers(GLsizei n, const GLuint* o) { for (GLsizei i = 0; i < n; ++i) g_rb.erase(o[i]); }
void glBindRenderbuffer(GLenum, GLuint r) { g_rbBound = r; }
void glRenderbufferStorage(GLenum, GLenum fmt, GLsizei w, GLsizei h) { Rb& r = g_rb[g_rbBound]; r.w = w; r.h = h; r.fmt = fmt; r.depth.assign((size_t)w * h, 1.0f); }

// ------------------------------------------------------------------ shaders (single fixed program)
GLuint glCreateShader(GLenum) { return g_nextName++; }
void glShaderSource(GLuint, GLsizei, const GLchar* const*, const GLint*) {}
void glCompileShader(GLuint) {}
void glGetShaderiv(GLuint, GLenum, GLint* v) { *v = GL_TRUE; }
void glGetShaderInfoLog(GLuint, GLsizei, GLsizei* n, GLchar* s) { if (n) *n = 0; if (s) *s = 0; }
void glDeleteShader(GLuint) {}
GLuint glCreateProgram(void) { return g_nextName++; }
void glAttachShader(GLuint, GLuint) {}
void glBindAttribLocation(GLuint, GLuint, const GLchar*) {}
void glLinkProgram(GLuint) {}
void glGetProgramiv(GLuint, GLenum, GLint* v) { *v = GL_TRUE; }
void glGetProgramInfoLog(GLuint, GLsizei, GLsizei* n, GLchar* s) { if (n) *n = 0; if (s) *s = 0; }
void glDeleteProgram(GLuint) {}
void glUseProgram(GLuint p) { g_program = p; }
GLint glGetUniformLocation(GLuint, const GLchar* name) {
    static const char* names[] = { "uTex", "uFlip", "uRaw3D", "uM0", "uM1", "uM2", "uM3", "uOrigin" };
    for (int i = 0; i < 8; ++i) if (!strcmp(name, names[i])) return i + 1;
    return -1;
}
void glUniform1i(GLint, GLint) {}
void glUniform1f(GLint l, GLfloat v) { if (l == 2) u_flip = v; else if (l == 3) u_raw3d = v; }
void glUniform4fv(GLint l, GLsizei, const GLfloat* v) { if (l >= 4 && l <= 7) memcpy(u_m[l - 4], v, 16); }
void glUniform3f(GLint l, GLfloat x, GLfloat y, GLfloat z) { if (l == 8) { u_origin[0] = x; u_origin[1] = y; u_origin[2] = z; } }
void glEnableVertexAttribArray(GLuint i) { if (i < 8) g_attr[i].enabled = true; }
void glDisableVertexAttribArray(GLuint i) { if (i < 8) g_attr[i].enabled = false; }
void glVertexAttribPointer(GLuint i, GLint size, GLenum type, GLboolean norm, GLsizei stride, const void* p) {
    if (i >= 8) return; Attr& a = g_attr[i]; a.size = size; a.type = type; a.norm = norm; a.stride = stride; a.off = (uintptr_t)p; a.buffer = g_arrayBuf;
}

// ------------------------------------------------------------------ fixed-function state
void glEnable(GLenum c) { if (c == GL_BLEND) g_blend = true; else if (c == GL_DEPTH_TEST) g_depthTest = true; else if (c == GL_CULL_FACE) g_cull = true; else if (c == GL_SCISSOR_TEST) g_scissor = true; }
void glDisable(GLenum c) { if (c == GL_BLEND) g_blend = false; else if (c == GL_DEPTH_TEST) g_depthTest = false; else if (c == GL_CULL_FACE) g_cull = false; else if (c == GL_SCISSOR_TEST) g_scissor = false; }
void glBlendFunc(GLenum s, GLenum d) { g_bsrc = s; g_bdst = d; }
void glDepthFunc(GLenum f) { g_depthFunc = f; }
void glDepthMask(GLboolean m) { g_depthMask = m; }
void glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) { g_colorMask[0] = r; g_colorMask[1] = g; g_colorMask[2] = b; g_colorMask[3] = a; }
void glClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { g_clearColor[0] = r; g_clearColor[1] = g; g_clearColor[2] = b; g_clearColor[3] = a; }
void glClearDepthf(GLfloat d) { g_clearDepth = d; }
void glViewport(GLint x, GLint y, GLsizei w, GLsizei h) { g_vp[0] = x; g_vp[1] = y; g_vp[2] = w; g_vp[3] = h; }
void glClear(GLbitfield m) {
    g_frameHash = mix(g_frameHash, 0xC1EA0000ull ^ m ^ ((uint64_t)pack(g_clearColor) << 20));
    if (!g_raster) return;
    Surface s = currentSurface();
    if ((m & GL_COLOR_BUFFER_BIT) && s.color) { uint32_t c = pack(g_clearColor); std::fill(s.color, s.color + (size_t)s.w * s.h, c); }
    if ((m & GL_DEPTH_BUFFER_BIT) && s.depth && g_depthMask) std::fill(s.depth, s.depth + (size_t)s.w * s.h, g_clearDepth);
}
void glGetIntegerv(GLenum p, GLint* v) {
    switch (p) {
    case GL_FRAMEBUFFER_BINDING: *v = (GLint)g_fb; break; case GL_CURRENT_PROGRAM: *v = (GLint)g_program; break;
    case GL_TEXTURE_BINDING_2D: *v = (GLint)g_tex2d; break; case GL_VIEWPORT: memcpy(v, g_vp, sizeof g_vp); break;
    default: *v = 0;
    }
}
void glGetBooleanv(GLenum p, GLboolean* v) { if (p == GL_COLOR_WRITEMASK) for (int i = 0; i < 4; ++i) v[i] = g_colorMask[i]; else *v = 0; }
void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum, GLenum, void* out) {
    Surface s = currentSurface(); uint32_t* o = (uint32_t*)out;
    for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) {
        int sx = x + i, sy = y + j; o[(size_t)j * w + i] = (s.color && sx >= 0 && sy >= 0 && sx < s.w && sy < s.h) ? s.color[(size_t)sy * s.w + sx] : 0;
    }
}
void glFlush(void) {}
void glFinish(void) {}
void glPixelStorei(GLenum, GLint) {}
void glScissor(GLint, GLint, GLsizei, GLsizei) {}

void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices) {
    if (mode != GL_TRIANGLES || type != GL_UNSIGNED_SHORT) { g_error = GL_INVALID_ENUM; return; }
    auto it = g_buf.find(g_elemBuf); if (it == g_buf.end()) return;
    const size_t off = (uintptr_t)indices; if (off + (size_t)count * 2 > it->second.data.size()) { g_error = GL_INVALID_OPERATION; return; }
    const uint16_t* idx = (const uint16_t*)(it->second.data.data() + off);
    ++g_frameDraws; g_frameTris += count / 3;
    auto tit = g_tex.find(g_tex2d); const Tex* tex = tit != g_tex.end() ? &tit->second : nullptr;
    if (g_noHash && !g_raster) return;
    // State, uniforms, index list, referenced vertex bytes and texture content define the draw.
    uint64_t h = g_frameHash;
    h = mix(h, ((uint64_t)g_blend << 0) | ((uint64_t)g_depthTest << 1) | ((uint64_t)g_depthMask << 2) | ((uint64_t)g_bdst << 8) | ((uint64_t)g_fb << 32));
    h = mix(h, tex ? tex->hash ^ ((uint64_t)tex->wrapS << 40) ^ ((uint64_t)tex->wrapT << 48) : 0);
    h = mix(h, hashBytes(idx, (size_t)count * 2));
    if (u_raw3d > 0.5f) { h = mix(h, hashBytes(u_m, sizeof u_m)); h = mix(h, hashBytes(u_origin, sizeof u_origin)); }
    h = mix(h, (uint64_t)(u_flip > 0.5f) | ((uint64_t)(u_raw3d > 0.5f) << 1));
    uint16_t lo = 0xFFFF, hi = 0; for (GLsizei i = 0; i < count; ++i) { lo = std::min(lo, idx[i]); hi = std::max(hi, idx[i]); }
    for (int a = 0; a < 3; ++a) {
        const Attr& at = g_attr[a]; if (!at.enabled) continue;
        auto bit = g_buf.find(at.buffer); if (bit == g_buf.end()) continue;
        const size_t esz = at.type == GL_FLOAT ? 4 : 1, stride = at.stride ? at.stride : at.size * esz;
        const size_t first = at.off + (size_t)lo * stride, last = at.off + (size_t)hi * stride + at.size * esz;
        if (count && last <= bit->second.data.size()) h = mix(h, hashBytes(bit->second.data.data() + first, last - first));
    }
    std::vector<V> cache;
    if (g_raster) { cache.reserve(count); for (GLsizei i = 0; i < count; ++i) cache.push_back(fetch(idx[i])); }
    g_frameHash = h;
    if (!g_raster) return;
    Surface s = currentSurface();
    if (!s.color && !s.depth) return;
    for (GLsizei i = 0; i + 2 < count; i += 3) rasterTriangle(s, tex, cache[i], cache[i + 1], cache[i + 2]);
}
} // extern "C"
