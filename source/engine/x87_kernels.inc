// v0.90 x87 "call kernels": host implementations of the game's hottest leaf geometry
// routines, invoked by the JIT at their direct call sites (jit_emit.cpp, F_CALL).
//
// Included at the end of x87_fast.cpp. Each kernel reproduces, bit for bit, what the
// original instructions leave behind when run through the FAST x87 unit / JIT
// regions (EngineCallKernelSelfTest proves this against the original code):
//   * EAX..EDI and ESP; the x87 status word (C0..C3 of the last compare, C1 of the
//     last C1 writer, sticky PE, TOP), tag word and every live slot;
//   * every memory write, including the routine's own stack frame below ESP, the
//     return addresses its calls push and the argument slot it overwrites;
//   * the number of guest instructions retired (kept exact for slice accounting).
// Not reproduced, by design:
//   * EFLAGS. The JIT treats flags as dead across CALL/RET (BlockFlagLiveOut) and
//     never materializes them at a return, so no return site can observe them.
//   * the raw bytes left in x87 registers that are EMPTY again on return. No
//     instruction reads an empty register without a stack fault.
//
// Preconditions for the fast path (anything else returns 0 and changes NOTHING;
// the JIT then performs the original call): control word 027F (IC bit free),
// sticky PE already set (so per-operation inexactness cannot change the state;
// the game sets it at its first inexact operation), the scratch x87 registers
// empty, every operand a zero/normal f32, every intermediate result inside the
// FAST cores' admitted range, every store representable, and every memory access
// inside guest RAM, outside the translated-code window and free of aliasing
// between the routine's outputs and its inputs/stack.
namespace kern {
uint32_t g_codeLo = 0, g_codeHi = 0;            // translated-code store window (set at install)
struct Mem {
    uint8_t* host; uint32_t base, size, codeLo, codeHi;
    Mem() : host(g_gmFastHost), base(g_gmFastBase), size(g_gmFastSize), codeLo(g_codeLo), codeHi(g_codeHi) {}
    __attribute__((always_inline)) bool In(uint32_t va, uint32_t n) const { return host && n <= size && va - base <= size - n; }
    __attribute__((always_inline)) bool Writable(uint32_t va, uint32_t n) const { return In(va, n) && (va + n <= codeLo || va >= codeHi); }
    __attribute__((always_inline)) uint32_t U(uint32_t va) const { uint32_t v; std::memcpy(&v, host + (va - base), 4); return v; }
    __attribute__((always_inline)) void W(uint32_t va, uint32_t v) const { std::memcpy(host + (va - base), &v, 4); }
};
__attribute__((always_inline)) inline bool Overlap(uint32_t a, uint32_t an, uint32_t b, uint32_t bn) { return a < b + bn && b < a + an; }
// LoadMemF32 gate: zero or normal.
__attribute__((always_inline)) inline bool F32Ok(uint32_t u) { const uint32_t e = (u >> 23) & 0xFF; return e != 0xFF && (e != 0 || !(u & 0x7FFFFF)); }
// A rounded double product/sum that the compiler may not fuse into FMADD/FMSUB
// (GNU mode contracts a*b+c by default; x87 rounds the product first).
__attribute__((always_inline)) inline double R(double x) { asm volatile("" : "+w"(x)); return x; }
// Branchless form for accumulating: nonzero iff inf/NaN or denormal.
__attribute__((always_inline)) inline uint32_t BadF32(uint32_t u) { const uint32_t t = u & 0x7FFFFFFFu; return (uint32_t)(t >= 0x7F800000u) | (uint32_t)(t - 1u < 0x7FFFFFu); }
// RANGE ARGUMENT (why the kernels below need no per-operation range checks).
// Every operand is a zero/normal f32, i.e. a multiple of 2^-149 below 2^128. Hence
// every f32*f32 product is exact-grid (multiple of 2^-298) and below 2^256, every
// sum of such products is 0 or in [2^-298, 2^258], and in the routines below a
// quotient's divisor is either a sum bounded below by the routine's own epsilon test
// (|dot| >= 0.001) or a nonzero f32 difference (>= 2^-149). All intermediate results
// therefore stay far inside the window the FAST cores admit (exponent field
// 60..0x7FD, no denormals) — AddCore/MulCore/DivCore can never refuse them — and the
// only remaining FAST refusals are the f32 stores (overflow / underflow / denormal),
// which are checked. The two constants are verified to be exactly 0.0f and 0.001f.
__attribute__((always_inline)) inline double D(uint32_t u) { float f; std::memcpy(&f, &u, 4); return (double)f; }
__attribute__((always_inline)) inline int Exp(double v) { uint64_t b; std::memcpy(&b, &v, 8); return (int)((b >> 52) & 0x7FF); }
// The FAST cores' admission rules (AddCore/MulCore/DivCore), plus CacheableDouble.
__attribute__((always_inline)) inline double Add(double a, double b, bool& bad) {
    const double r = a + b; const int e = Exp(r); bad |= e >= 0x7FE || (e == 0 && r != 0.0); return r; }
__attribute__((always_inline)) inline double Mul(double a, double b, bool& bad) {
    const double r = a * b; if (a != 0.0 && b != 0.0) { const int e = Exp(r); bad |= e < 60 || e >= 0x7FE; } return r; }
__attribute__((always_inline)) inline double Div(double a, double b, bool& bad) {
    if (b == 0.0) { bad = true; return 0.0; }
    const double r = a / b; if (a != 0.0) { const int e = Exp(r); bad |= std::fabs(a) < 0x1p-960 || e < 60 || e >= 0x7FE; } return r; }
// CmpCodes as SW bits (C0 less, C3 equal; C1 and C2 cleared).
__attribute__((always_inline)) inline uint16_t Codes(double a, double b) { return a > b ? 0 : a < b ? kC0 : kC3; }
// fst(p) m32 under StoreMemF32: bits, plus whether rounding grew the magnitude (C1).
__attribute__((always_inline)) inline uint32_t StF32(double v, bool& bad, bool* c1) {
    const float f = (float)v; uint32_t b; std::memcpy(&b, &f, 4);
    const uint32_t e = (b >> 23) & 0xFF;
    bad |= e == 0xFF || (e == 0 && (b & 0x7FFFFF)) || (f == 0.0f && v != 0.0);
    if (c1) *c1 = (double)f != v && std::fabs((double)f) > std::fabs(v);
    return b;
}
// The x87 environment words. Outside a FAST batch the image's CW/SW/TW are
// write-through (the JIT publishes SW at every region end), and a kernel never
// changes TOP, a tag or a live slot, so it needs neither the shadow nor FImg.
struct Env {
    uint8_t* img; uint16_t cw, sw, tw; int top;
    explicit Env(CpuState& s) : img(s.fpu.image) {
        std::memcpy(&cw, img, 2); std::memcpy(&sw, img + 4, 2); std::memcpy(&tw, img + 8, 2); top = (sw >> 11) & 7; }
    // FastOp's gates, PE already sticky, and `scratch` empty registers above TOP.
    __attribute__((always_inline)) bool Ok(int scratch) const {
        if ((cw & ~0x1000) != 0x027F || !(sw & kPEf)) return false;
        for (int i = 1; i <= scratch; ++i) if (((tw >> (2 * ((top - i) & 7))) & 3) != 3) return false;
        return true;
    }
    __attribute__((always_inline)) void Commit(uint16_t codes, bool c1) {
        const uint16_t v = (uint16_t)((sw & ~(kC0 | kC1 | kC2 | kC3)) | codes | (c1 ? kC1 : 0));
        std::memcpy(img + 4, &v, 2);
    }
};
}  // namespace kern

namespace kern {
// ---- 0x6EFE0 core: everything except the memory/register commit -------------------
struct RayOut { bool hit; uint16_t codes; bool c1; uint32_t t, pt[3], n; };
// up: plane (nx,ny,nz,d) bits; uo: origin bits; ud: dir bits. Inputs class-checked here.
__attribute__((always_inline)) inline bool RayCore(const uint32_t up[4], const uint32_t uo[3], const uint32_t ud[3], RayOut& o) {
    if (BadF32(up[0]) | BadF32(up[1]) | BadF32(up[2]) | BadF32(ud[0]) | BadF32(ud[1]) | BadF32(ud[2])) return false;
    const double p0 = D(up[0]), p1 = D(up[1]), p2 = D(up[2]), d0 = D(ud[0]), d1 = D(ud[1]), d2 = D(ud[2]);
    // fld [ecx+4]; fmul [edx+4]; fld [ecx]; fmul [edx]; faddp; fld [edx+8]; fmul [ecx+8]; faddp
    const double dot = R(d2 * p2) + R(R(p0 * d0) + R(p1 * d1));
    const bool neg = dot < 0.0;                            // fcom K0; fld st(0); fnstsw; test ah,5; jp
    o.codes = Codes(neg ? -dot : dot, (double)0.001f);     // (fchs) fcomp K1
    o.n = 19 + (neg ? 1u : 0u);
    if (o.codes & kC0) { o.hit = false; o.c1 = false; o.n += 3; return true; }   // fstp st(0); xor al,al; ret
    if (BadF32(uo[0]) | BadF32(uo[1]) | BadF32(uo[2]) | BadF32(up[3])) return false;
    const double o0 = D(uo[0]), o1 = D(uo[1]), o2 = D(uo[2]);
    const double r3 = R(R(o2 * p2) + R(R(p0 * o0) + R(p1 * o1))) + D(up[3]);
    const double t = -r3 / dot;                            // fchs; fdivrp st(1)
    bool bad = false;
    o.t = StF32(t, bad, nullptr);
    o.pt[0] = StF32(R(t * d0) + o0, bad, nullptr);
    o.pt[1] = StF32(R(t * d1) + o1, bad, nullptr);
    o.pt[2] = StF32(R(t * d2) + o2, bad, &o.c1);
    o.hit = true; o.n += 29;
    return !bad;
}
// ---- 0x12390 (+0x122C0) core ------------------------------------------------------
struct PitOut { bool inside; uint16_t codes; uint32_t eax, ecx, n, bax, v2[6], pa, pb, lia, lib, lja, ljb; int axis; };
// v: tri +0x10..+0x30 (9 bits), nrm: +0x34..+0x3C, pt: point bits, tab: edge table.
// swBase: the status word every FNSTSW in 0x122C0 composes (TOP = entry TOP).
__attribute__((always_inline)) inline bool PitCore(const uint32_t v[9], const uint32_t nrm[3], const uint32_t pt[3], const uint32_t tab[6], uint16_t swBase, PitOut& o) {
    if (BadF32(nrm[0]) | BadF32(nrm[1]) | BadF32(nrm[2])) return false;
    uint32_t cnt = 7 + 5 + 6 + 5 + 3 + 1;                  // fixed instructions through the axis switch and CALL
    const bool nxNeg = D(nrm[0]) < 0.0, nyNeg = D(nrm[1]) < 0.0, nzNeg = D(nrm[2]) < 0.0;
    o.bax = nxNeg ? nrm[0] ^ 0x80000000u : nrm[0];
    const uint32_t bay = nyNeg ? nrm[1] ^ 0x80000000u : nrm[1];
    cnt += (nxNeg ? 4 : 2) + (nyNeg ? 4 : 2) + (nzNeg ? 1 : 0);
    const double ax = D(o.bax), ay = D(bay), az = nzNeg ? -D(nrm[2]) : D(nrm[2]);
    int axis;
    if (ax > ay) { cnt += 6; if (ax <= az) { axis = 2; cnt += 1; } else { axis = 0; cnt += 2; } }
    else { cnt += 7; if (ay > az) axis = 1; else { axis = 2; cnt += 1; } }
    cnt += (axis == 0 ? 0 : axis == 1 ? 2 : 4) + (axis == 2 ? 22 : 21);
    o.axis = axis;
    const int a = axis == 0 ? 1 : 0, b = axis == 2 ? 1 : 2;      // kept components
    for (int i = 0; i < 3; ++i) { o.v2[2 * i] = v[3 * i + a]; o.v2[2 * i + 1] = v[3 * i + b]; }
    o.pa = pt[a]; o.pb = pt[b];
    if (BadF32(o.v2[0]) | BadF32(o.v2[1]) | BadF32(o.v2[2]) | BadF32(o.v2[3]) | BadF32(o.v2[4]) | BadF32(o.v2[5]) | BadF32(o.pa) | BadF32(o.pb)) return false;
    const double pa = D(o.pa), pb = D(o.pb);
    cnt += 6 + 5;                                          // 0x122C0 prologue; epilogue
    bool inside = false; uint32_t eax = 0, ecx = 0; uint16_t lastCodes = 0;
    for (int e = 0; e < 3; ++e) {
        const uint32_t i = tab[2 * e], j = tab[2 * e + 1];
        o.lia = o.v2[2 * i]; o.lib = o.v2[2 * i + 1]; o.lja = o.v2[2 * j]; o.ljb = o.v2[2 * j + 1];
        const double via = D(o.lia), vib = D(o.lib), vja = D(o.lja), vjb = D(o.ljb);
        const bool si = vib < pb, sj = vjb < pb;
        ecx = si ? 0xFFFFFFFFu : 1u; eax = sj ? 0xFFFFFFFFu : 1u;
        lastCodes = Codes(vjb, pb);
        cnt += 15 + (si ? 1 : 2) + 5 + (sj ? 1 : 2) + 2 + 3;
        if (si == sj) continue;
        bool compute, toggle = false;
        lastCodes = Codes(via, pa); cnt += 5;
        if (via < pa) compute = true;
        else { lastCodes = Codes(vja, pa); cnt += 5; compute = vja < pa; toggle = !compute; }
        if (compute) {
            const double x = vja - R(R(R(via - vja) * R(vjb - pb)) / R(vib - vjb));
            lastCodes = Codes(x, pa); cnt += 13;
            toggle = !(x < pa);
        }
        // every FNSTSW AX in this path loads AX from the status word (TOP unchanged)
        eax = (eax & 0xFFFF0000u) | (uint16_t)((swBase & ~(kC0 | kC1 | kC2 | kC3)) | lastCodes);
        if (toggle) { inside = !inside; cnt += 2; }
    }
    o.n = cnt + 4;                                         // pop edi; pop esi; add esp,0x20; ret
    o.inside = inside; o.codes = lastCodes;
    o.eax = (eax & 0xFFFFFF00u) | (inside ? 1u : 0u); o.ecx = ecx;
    return true;
}
// The memory a PIT call leaves below its caller's ESP `sc` (args already pushed by the caller).
__attribute__((always_inline)) inline void PitFrame(const Mem& m, uint32_t sc, const PitOut& o, uint32_t ret, uint32_t esi, uint32_t edi, uint32_t ebx, uint32_t ebp) {
    const uint32_t esp1 = sc - 0x24, esp4 = esp1 - 0x24;
    m.W(sc - 4, ret);
    m.W(esp1 + 0x24, o.bax);                               // |nx| over the tri argument slot
    m.W(esp1, o.pa); m.W(esp1 + 4, o.pb);
    for (int i = 0; i < 6; ++i) m.W(esp1 + 8 + 4 * i, o.v2[i]);
    m.W(esp1 - 4, esi); m.W(esp1 - 8, edi); m.W(esp1 - 0xC, o.axis == 1 ? 0x124B5u : 0x12505u);
    m.W(esp4 + 4, ebx); m.W(esp4, ebp);
    m.W(esp4 + 8, o.lja); m.W(esp4 + 0xC, o.ljb); m.W(esp4 + 0x10, o.lia); m.W(esp4 + 0x14, o.lib);
}
__attribute__((always_inline)) inline bool ReadTab(const Mem& m, uint32_t tab[6]) {
    if (!m.In(0xF63B0, 24)) return false;
    uint32_t bad = 0; for (int i = 0; i < 6; ++i) { tab[i] = m.U(0xF63B0 + 4 * i); bad |= tab[i] > 2; }
    return !bad;
}
__attribute__((always_inline)) inline bool ConstsOk(const Mem& m) {
    return m.In(0xEE478, 8) && m.U(0xEE478) == 0x3F800000u && m.U(0xEE47C) == 0u && m.In(0xEE4AC, 4) && m.U(0xEE4AC) == 0x3A83126Fu;
}
}  // namespace kern

// 0x6EFE0  bool RayPlane(const float plane[4], const float origin[3], const float dir[3],
//                        float outPoint[3], float* outT)                    (cdecl)
uint32_t X87Kernel_RayPlane(CpuState& s) {
    using namespace kern;
    Env F(s);
    if (!F.Ok(3)) return 0;
    const Mem m;
    const uint32_t sc = s.r[ESP];
    if (!m.In(sc, 20) || !m.Writable(sc - 4, 4) || !ConstsOk(m)) return 0;
    const uint32_t plane = m.U(sc), origin = m.U(sc + 4), dir = m.U(sc + 8), outPt = m.U(sc + 12), outT = m.U(sc + 16);
    if (!m.In(plane, 16) || !m.In(dir, 12) || !m.In(origin, 12)) return 0;
    if (Overlap(plane, 16, sc - 4, 4) || Overlap(dir, 12, sc - 4, 4) || Overlap(origin, 12, sc - 4, 4)) return 0;   // CALL's push precedes the reads
    const uint32_t up[4] = {m.U(plane), m.U(plane + 4), m.U(plane + 8), m.U(plane + 12)};
    const uint32_t ud[3] = {m.U(dir), m.U(dir + 4), m.U(dir + 8)};
    const uint32_t uo[3] = {m.U(origin), m.U(origin + 4), m.U(origin + 8)};
    RayOut o;
    if (!RayCore(up, uo, ud, o)) return 0;
    if (!o.hit) {                                          // |dot| < eps: returns 0
        const uint16_t sw2 = (uint16_t)((F.sw & ~(kC0 | kC1 | kC2 | kC3 | kTopMask)) | o.codes | (((F.top - 1) & 7) << 11));
        m.W(sc - 4, s.eip);
        s.r[EAX] = (s.r[EAX] & 0xFFFF0000u) | (sw2 & 0xFF00u);
        s.r[ECX] = plane; s.r[EDX] = dir;
        F.Commit(o.codes, false);
        return o.n;
    }
    if (!m.Writable(outT, 4) || !m.Writable(outPt, 12)) return 0;
    // origin/dir are read again after the first store: refuse any aliasing.
    if (Overlap(outT, 4, outPt, 12) || Overlap(outT, 4, origin, 12) || Overlap(outT, 4, dir, 12) || Overlap(outT, 4, plane, 16) ||
        Overlap(outPt, 12, origin, 12) || Overlap(outPt, 12, dir, 12) || Overlap(outPt, 12, plane, 16) ||
        Overlap(outT, 4, sc - 4, 24) || Overlap(outPt, 12, sc - 4, 24)) return 0;
    m.W(sc - 4, s.eip); m.W(outT, o.t); m.W(outPt, o.pt[0]); m.W(outPt + 4, o.pt[1]); m.W(outPt + 8, o.pt[2]);
    s.r[EAX] = (origin & 0xFFFFFF00u) | 1u; s.r[ECX] = outPt; s.r[EDX] = dir;
    F.Commit(o.codes, o.c1);
    return o.n;
}

// 0x12390  bool PointInTriangle(const Tri* tri, const float point[3])        (cdecl)
// Drops the dominant axis of the triangle normal (+0x34) and runs the 2D crossing
// test 0x122C0 (edges from the table at 0xF63B0) on the projected vertices
// (+0x10/+0x1C/+0x28) and point, both written to its stack frame as the original does.
uint32_t X87Kernel_PointInTriangle(CpuState& s) {
    using namespace kern;
    Env F(s);
    if (!F.Ok(2)) return 0;
    const Mem m;
    const uint32_t sc = s.r[ESP], esp4 = sc - 0x48;
    uint32_t tab[6];
    if (!m.In(sc, 8) || !m.Writable(esp4, sc + 4 - esp4) || !ConstsOk(m) || !ReadTab(m, tab)) return 0;
    const uint32_t tri = m.U(sc), pt = m.U(sc + 4);
    if (!m.In(tri + 0x10, 0x30) || !m.In(pt, 12)) return 0;
    if (Overlap(tri + 0x10, 0x30, esp4, sc + 4 - esp4) || Overlap(pt, 12, esp4, sc + 4 - esp4)) return 0;   // frame aliasing
    uint32_t v[9], nrm[3], p[3];
    for (int i = 0; i < 9; ++i) v[i] = m.U(tri + 0x10 + 4 * i);
    for (int i = 0; i < 3; ++i) { nrm[i] = m.U(tri + 0x34 + 4 * i); p[i] = m.U(pt + 4 * i); }
    PitOut o;
    if (!PitCore(v, nrm, p, tab, F.sw, o)) return 0;
    PitFrame(m, sc, o, s.eip, s.r[ESI], s.r[EDI], s.r[EBX], s.r[EBP]);
    s.r[EAX] = o.eax; s.r[ECX] = o.ecx; s.r[EDX] = 0xF63CC;
    F.Commit(o.codes, false);
    return o.n;
}

// 0x6F070  bool RaycastMesh(const Mesh* mesh, const float origin[3], float outPoint[3],
//                           float outNormal[3], float* outT)                 (cdecl)
// Casts a ray straight down (dir (0,-1,0) in its frame) against every triangle of every
// group: RayPlane (0x6EFE0), then t > 0, then PointInTriangle (0x12390), keeping the
// nearest hit. The whole loop runs here; the frame it leaves behind (locals, the last
// RayPlane and PointInTriangle call frames, in the order they were written) is rebuilt.
uint32_t X87Kernel_RaycastMesh(CpuState& s) {
    using namespace kern;
    Env F(s);
    if (!F.Ok(3)) return 0;
    const Mem m;
    const uint32_t sc = s.r[ESP], e1 = sc - 0x48, e5 = e1 - 0x10, lo = sc - 0xA8, hi = sc + 0x14;
    uint32_t tab[6];
    if (!m.In(sc, 20) || !m.Writable(lo, hi - lo) || !ConstsOk(m) || !ReadTab(m, tab)) return 0;
    const uint32_t mesh = m.U(sc), origin = m.U(sc + 4), a3 = m.U(sc + 8), a4 = m.U(sc + 12), a5 = m.U(sc + 16);
    if (!m.In(mesh, 1) || !m.In(origin, 12) || Overlap(origin, 12, lo, hi - lo) || Overlap(mesh, 1, lo, hi - lo)) return 0;
    if (!m.Writable(a5, 4) || !m.Writable(a3, 12) || !m.Writable(a4, 12) ||
        Overlap(a5, 4, lo, hi - lo) || Overlap(a3, 12, lo, hi - lo) || Overlap(a4, 12, lo, hi - lo)) return 0;
    const uint32_t uo[3] = {m.U(origin), m.U(origin + 4), m.U(origin + 8)};
    const uint32_t ud[3] = {0u, 0xBF800000u, 0u};         // the frame's dir: (0, -1, 0)
    uint8_t groups; std::memcpy(&groups, m.host + (mesh - m.base), 1);
    uint32_t cnt = 22;
    // loop state (the original's locals / registers)
    bool first = true, hitFlag = false, anyGroup = groups != 0, anyNonEmpty = false, anyPath2 = false;
    uint32_t bestT = 0xBF800000u, bestPt[3] = {0, 0, 0}, bestN[3] = {0, 0x3F800000u, 0};
    uint32_t lastT = 0, lastPt[3] = {0, 0, 0}, lastOffset = 0, lastIndex = 0, lastTri = 0, lastGroupRec = 0;
    uint16_t codes = (uint16_t)(F.sw & (kC0 | kC2 | kC3));
    bool havePit = false, pitIsLast = false;
    PitOut lastPit{}; uint32_t pitTri = 0, pitEdi = 0, pitBl = 0, pitEbp = 0;
    uint32_t ebp = 0;
    if (anyGroup) {
        cnt += 2;                                          // push esi; push edi
        for (uint32_t g = 0; g < groups; ++g) {
            const uint32_t rec = mesh + g * 8;
            if (!m.In(rec + 4, 8) || Overlap(rec + 4, 8, lo, hi - lo)) return 0;
            const uint32_t count = m.U(rec + 4), base = m.U(rec + 8);
            lastGroupRec = rec; lastIndex = 0;
            cnt += 7;
            if (count == 0) { cnt += 5; continue; }
            anyNonEmpty = true; cnt += 1;
            for (uint32_t k = 0; k < count; ++k) {
                const uint32_t tri = base + k * 0x44;
                if (!m.In(tri, 0x40) || Overlap(tri, 0x40, lo, hi - lo)) return 0;
                const uint32_t up[4] = {m.U(tri), m.U(tri + 4), m.U(tri + 8), m.U(tri + 12)};
                RayOut r;
                if (!RayCore(up, uo, ud, r)) return 0;
                lastTri = tri; pitIsLast = false;
                codes = r.codes;
                cnt += 13 + r.n + 3;
                bool take = false;
                if (r.hit) {
                    anyPath2 = true; lastT = r.t; lastPt[0] = r.pt[0]; lastPt[1] = r.pt[1]; lastPt[2] = r.pt[2];
                    const double t = D(r.t);
                    codes = Codes(t, 0.0); cnt += 5;       // fld t; fcomp 0.0; fnstsw; test; jne
                    if (t > 0.0) {
                        uint32_t v[9], nrm[3];
                        for (int i = 0; i < 9; ++i) v[i] = m.U(tri + 0x10 + 4 * i);
                        for (int i = 0; i < 3; ++i) nrm[i] = m.U(tri + 0x34 + 4 * i);
                        PitOut p;
                        if (!PitCore(v, nrm, r.pt, tab, F.sw, p)) return 0;
                        codes = p.codes; cnt += 4 + p.n + 3;
                        havePit = true; pitIsLast = true; lastPit = p; pitTri = tri; pitEdi = rec;
                        pitBl = first ? 1u : 0u; pitEbp = ebp;
                        if (p.inside) {
                            cnt += 2;
                            if (first) take = true;
                            else { codes = Codes(t, D(bestT)); cnt += 5; take = t < D(bestT); }
                        }
                    }
                }
                if (take) {
                    first = false; hitFlag = true; bestT = r.t;
                    bestPt[0] = r.pt[0]; bestPt[2] = r.pt[2]; ebp = r.pt[1];
                    bestN[0] = m.U(tri + 0x34); bestN[1] = m.U(tri + 0x38); bestN[2] = m.U(tri + 0x3C);
                    cnt += 16;
                }
                cnt += 9;
                lastIndex = k + 1; lastOffset = (k + 1) * 0x44;
            }
            cnt += 7;
        }
        cnt -= 0;                                          // (the empty-group path above already counted its 5)
        cnt += 2;                                          // pop edi; pop esi
    }
    cnt += 21;
    // ---- commit, in the original's write order --------------------------------------
    bestPt[1] = ebp;
    m.W(sc - 4, s.eip);
    m.W(e1 - 4, s.r[EBX]); m.W(e1 - 8, s.r[EBP]);
    if (anyGroup) { m.W(e1 - 0xC, s.r[ESI]); m.W(e1 - 0x10, s.r[EDI]); }
    // prologue constants and the final locals
    m.W(e1 + 0xC, bestT); m.W(e1 + 0x14, bestPt[0]); m.W(e1 + 0x18, 0); m.W(e1 + 0x1C, bestPt[2]);
    m.W(e1 + 0x20, bestN[0]); m.W(e1 + 0x24, bestN[1]); m.W(e1 + 0x28, bestN[2]);
    m.W(e1 + 0x38, 0); m.W(e1 + 0x3C, 0xBF800000u); m.W(e1 + 0x40, 0);
    m.host[e1 + 2 - m.base] = (uint8_t)groups;            // group index byte ends at the count
    m.host[e1 + 3 - m.base] = hitFlag ? 1 : 0;
    if (anyGroup) m.W(e1 + 0x10, lastIndex);
    if (anyNonEmpty) m.W(e1 + 8, lastOffset);
    if (anyPath2) { m.W(e1 + 4, lastT); m.W(e1 + 0x2C, lastPt[0]); m.W(e1 + 0x30, lastPt[1]); m.W(e1 + 0x34, lastPt[2]); }
    // call frames: RayPlane's pushes and return address, PointInTriangle's frame
    auto rayFrame = [&]() {
        m.W(e5 - 4, e1 + 4); m.W(e5 - 8, e1 + 0x2C); m.W(e5 - 0xC, e1 + 0x38); m.W(e5 - 0x10, origin);
        m.W(e5 - 0x14, lastTri); m.W(e5 - 0x18, 0x6F124u);
    };
    auto pitFrame = [&]() {
        m.W(e5 - 4, e1 + 0x2C); m.W(e5 - 8, pitTri);
        PitFrame(m, e5 - 8, lastPit, 0x6F147u, pitTri, pitEdi, (s.r[EBX] & 0xFFFFFF00u) | pitBl, pitEbp);
    };
    if (lastTri) {
        if (havePit && pitIsLast) { rayFrame(); pitFrame(); }
        else { if (havePit) pitFrame(); rayFrame(); }
    }
    // epilogue: outputs and registers
    m.W(a5, bestT);
    m.W(a3, bestPt[0]); m.W(a3 + 4, bestPt[1]); m.W(a3 + 8, bestPt[2]);
    m.W(a4, bestN[0]); m.W(a4 + 4, bestN[1]); m.W(a4 + 8, bestN[2]);
    s.r[EAX] = (a4 & 0xFFFFFF00u) | (hitFlag ? 1u : 0u);
    s.r[ECX] = bestN[2]; s.r[EDX] = bestN[1];
    F.Commit(codes, false);
    return cnt;
}

// 0x12210  int ClosestOnTriangleEdges(const Tri* tri, const float p[3], float out[3])  (cdecl)
// Runs 0x12100 (closest point on segment b->a, squared distance left in ST0) for the
// edges v0->v1, v1->v2, v2->v0, stores each squared distance as f32, keeps the first
// strictly smaller one and copies that edge's closest point to out; returns its index.
namespace kern {
struct SegResult { uint32_t out[3], d[3], t; bool tWritten; uint32_t dist; uint32_t n; };
// 0x12100: esi = a, ecx = b, edi = p (all f32[3], bits given), out written as bits.
__attribute__((always_inline)) inline bool Seg(const uint32_t A[3], const uint32_t B[3], const double P[3], SegResult& r) {
    bool bad = false;
    const double ax = D(A[0]), ay = D(A[1]), az = D(A[2]), bx = D(B[0]), by = D(B[1]), bz = D(B[2]);
    const double dx = R(ax - bx), dy = R(ay - by), dz = R(az - bz);
    r.d[0] = StF32(dx, bad, nullptr); r.d[1] = StF32(dy, bad, nullptr); r.d[2] = StF32(dz, bad, nullptr);   // fstp/fst
    if (bad) return false;
    const double dxf = D(r.d[0]), dyf = D(r.d[1]), dzf = D(r.d[2]);
    const double len2 = R(dxf * dxf) + R(R(dyf * dyf) + R(dz * dzf));      // fst keeps the unrounded dz in ST0
    r.n = 23;
    r.tWritten = false;
    const uint32_t* src;
    if (len2 == 0.0) { r.n += 1 + 7; src = B; }           // fstp st(0); copy b
    else {
        const double dotp = R(R((P[0] - bx) * dxf) + R(R((P[1] - by) * dyf) + R((P[2] - bz) * dzf)));
        const double t = R(dotp / len2);                  // fdiv st(1)
        r.t = StF32(t, bad, nullptr); r.tWritten = true;
        if (bad) return false;
        const double tf = D(r.t);
        r.n += 19;
        if (!(tf > 0.0)) { r.n += 7; src = B; }           // t <= 0: b
        else if (!(tf < 1.0)) { r.n += 5 + 7; src = A; }   // t >= 1: a
        else {                                            // b + t*d
            r.out[0] = StF32(R(tf * dxf) + bx, bad, nullptr);
            r.out[1] = StF32(R(tf * dyf) + by, bad, nullptr);
            r.out[2] = StF32(R(tf * dzf) + bz, bad, nullptr);
            if (bad) return false;
            r.n += 5 + 12; src = nullptr;
        }
    }
    if (src) { r.out[0] = src[0]; r.out[1] = src[1]; r.out[2] = src[2]; }
    if (BadF32(r.out[0]) | BadF32(r.out[1]) | BadF32(r.out[2])) return false;   // reloaded by fsub m32
    const double ex = R(P[0] - D(r.out[0])), ey = R(P[1] - D(r.out[1])), ez = R(P[2] - D(r.out[2]));
    const double dist2 = R(R(ex * ex) + R(R(ey * ey) + R(ez * ez)));
    r.dist = StF32(dist2, bad, nullptr);                  // caller's fstp [esp+0x10+4k]
    r.n += 19;
    return !bad;
}
}  // namespace kern

uint32_t X87Kernel_ClosestOnTriangleEdges(CpuState& s) {
    using namespace kern;
    Env F(s);
    if (!F.Ok(5)) return 0;
    const Mem m;
    const uint32_t sc = s.r[ESP], esp0 = sc - 4, espf = esp0 - 0x40, espc = espf - 0x14;
    if (!m.In(sc, 12) || !m.Writable(espc, sc + 4 - espc)) return 0;
    if (!m.In(0xEE478, 8) || m.U(0xEE478) != 0x3F800000u || m.U(0xEE47C) != 0u || !m.In(0xEE4A8, 4) || m.U(0xEE4A8) != 0xBF800000u) return 0;
    const uint32_t tri = m.U(sc), pp = m.U(sc + 4), outp = m.U(sc + 8);
    if (!m.In(tri + 0x10, 0x24) || !m.In(pp, 12) || !m.Writable(outp, 12)) return 0;
    const uint32_t frameLo = espc, frameN = sc + 4 - espc;
    if (Overlap(tri + 0x10, 0x24, frameLo, frameN) || Overlap(pp, 12, frameLo, frameN) || Overlap(outp, 12, frameLo, frameN) ||
        Overlap(outp, 12, tri + 0x10, 0x24) || Overlap(outp, 12, pp, 12)) return 0;
    uint32_t V[3][3], P3[3];
    for (int i = 0; i < 3; ++i) for (int c = 0; c < 3; ++c) V[i][c] = m.U(tri + 0x10 + 0xC * i + 4 * c);
    for (int c = 0; c < 3; ++c) P3[c] = m.U(pp + 4 * c);
    uint32_t badIn = 0;
    for (int i = 0; i < 3; ++i) for (int c = 0; c < 3; ++c) badIn |= BadF32(V[i][c]);
    for (int c = 0; c < 3; ++c) badIn |= BadF32(P3[c]);
    if (badIn) return 0;
    const double P[3] = {D(P3[0]), D(P3[1]), D(P3[2])};
    SegResult r[3];
    if (!Seg(V[1], V[0], P, r[0]) || !Seg(V[2], V[1], P, r[1]) || !Seg(V[0], V[2], P, r[2])) return 0;
    // Selection (0x1225F..0x1228D): first edge, then strictly smaller f32 distances.
    double mn = D(r[0].dist); uint32_t idx = 0, cnt = 56 + r[0].n + r[1].n + r[2].n;
    uint16_t codes = 0;
    for (uint32_t k = 1; k < 3; ++k) {
        const double dk = D(r[k].dist);
        codes = Codes(mn, dk);
        if (mn > dk) { mn = dk; idx = k; cnt += 13; } else cnt += 9;
    }
    // ---- commit ----
    m.W(sc - 4, s.eip);
    m.W(sc, tri + 0x10);                                  // v0 pointer kept in the arg1 slot
    m.W(esp0 - 0x34, s.r[EBX]); m.W(esp0 - 0x38, s.r[EBP]); m.W(esp0 - 0x3C, s.r[ESI]); m.W(esp0 - 0x40, s.r[EDI]);
    for (int k = 0; k < 3; ++k) {
        m.W(espf + 0x10 + 4 * k, r[k].dist);
        for (int c = 0; c < 3; ++c) m.W(espf + 0x1C + 0xC * k + 4 * c, r[k].out[c]);
    }
    m.W(espf - 4, 0x1225Bu);                              // the third call's return address
    for (int c = 0; c < 3; ++c) m.W(espc + 4 + 4 * c, r[2].d[c]);
    for (int k = 2; k >= 0; --k) if (r[k].tWritten) { m.W(espc, r[k].t); break; }
    for (int c = 0; c < 3; ++c) m.W(outp + 4 * c, r[idx].out[c]);
    s.r[EAX] = idx; s.r[ECX] = r[idx].out[2]; s.r[EDX] = outp;
    F.Commit(codes, false);
    return cnt;
}
