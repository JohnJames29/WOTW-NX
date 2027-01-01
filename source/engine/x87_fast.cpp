// FAST x87 unit (ANDROID_PLAN §2.3 / §7-D2) — TJ_ENG_FAST=1, non-x86 hosts only.
//
// Same seam as the EXACT unit: X87Exec(CpuState&, op, modrm, ea) — but the arithmetic
// core is HOST DOUBLES instead of bit-exact 80-bit SoftFloat. The premise that makes
// this plausible (session 27): the game runs CW=027F — precision control 53 bits,
// which IS double precision — so an extF80 op under PC=53 on double-representable
// operands is EXACTLY one IEEE double op (single rounding both ways), and the stored
// f32 game state was measured identical between the EXACT and NATIVE-x87 units over
// 366k frames.
//
// DESIGN: a per-op FAST PATH with a mandatory FALLBACK to the EXACT unit.
// X87FastExec returns kX87FastFallback for ANY case it does not reproduce
// bit-equivalently — X87Exec then runs the same op through X87ExactExec on the same
// (untouched) image. The fast path therefore commits state ONLY when its result is
// bit-identical to what the EXACT unit would produce, with ONE documented exception:
//
//   TRANSCENDENTALS (fsin/fcos/fsincos/fpatan/fyl2x/f2xm1) are computed with libm
//   doubles (53-bit results) where EXACT computes 80-bit SoftFloat kernels (64-bit
//   results in the register file). The delivered values can differ by ~1 ulp of
//   double. This is the FAST mode's precision contract — everything else falls back.
//
// Fast-path gates (any failure -> EXACT fallback, never a wrong commit):
//   - no pending unmasked #MF, and ALL exceptions masked in CW (the game's 027F
//     masks everything; unmasked delivery semantics stay EXACT-only);
//   - CW already in fldcw-normalized form (invariant maintained by both units);
//   - arithmetic (add/sub/mul/div/sqrt) requires RC=nearest and PC=53-bit; fist/
//     frndint honor all four RC values directly; loads/stores/compares/moves are
//     precision-free;
//   - every register operand must be EXACTLY a double: normal extF80 with <=53
//     significant bits inside double's normal exponent range, or a true zero.
//     (fld st(i)/fxch/fst st(i)/fstp m80/fld constants move RAW 80-bit images and
//     take any operand class the EXACT unit takes.)
//   - results must stay in double's normal range (mul/div/sqrt additionally away
//     from the range ends so the fma-based inexact/roundup detection stays exact);
//     overflow/underflow/denormal-response cases fall back;
//   - NaN/inf/denormal/unsupported operands, empty-register stack faults, and
//     divide-by-zero fall back (masked-response semantics live in ONE place: EXACT).
//
// Flags on the fast path mirror the EXACT unit exactly: PE from a true inexactness
// test (TwoSum for add/sub, fma residuals for mul/div/sqrt, value compare for
// stores), C1 = "magnitude grew when rounding" from the residual's sign, compare
// codes C0/C2/C3 from the double compare (operands are exact doubles, so the order
// predicate is identical), C2 cleared by the trig ops, everything else preserved.
// Transcendental flags follow EXACT's rules (PE always on the numeric path, C1=0).
//
// STATE: the guest-visible 108-byte FNSAVE image (x87_exact.h documents the layout).
// Single operations publish CW/SW/TW immediately; batches publish their live
// status/tag state before returning. The eight 80-bit register slots are held in a
// SHADOW REGISTER FILE (see below) and flushed back only at the boundaries where the
// image can be observed — that shadow is what makes the unit fast, since the image's
// LOGICAL slot order otherwise costs a 70-byte rotation per push/pop and an
// extF80<->double round trip per operand. Tags are per PHYSICAL register and are
// updated for exactly the slots an op writes (both units maintain the invariant
// "tag matches value", so untouched slots stay correct).
//
// HOST ASSUMPTIONS (checked once at enable time where possible): IEEE-754 doubles,
// round-to-nearest-even FE mode, no flush-to-zero. The unit is disabled on x86
// hosts: there the guest's x87 state lives on the REAL host FPU between gate
// boundaries, and MSVC x86 double math / libm may touch x87 registers — the
// NATIVE unit is also strictly better there.
#include "engine/engine_priv.h"
#include "engine/x87_exact.h"
#include "engine/guest_memory.h"
#include "engine/jit/jit.h"
#include <cstring>
#include <vector>
#include <cstdlib>
#include <cstdio>
#include <cmath>
#include <cfenv>

namespace tj::engine {

namespace {

constexpr uint16_t kPEf = 0x20;                     // SW.PE sticky flag
constexpr uint16_t kC0 = 0x0100, kC1 = 0x0200, kC2 = 0x0400, kC3 = 0x4000;
constexpr uint16_t kTopMask = 0x3800;

// ---------------------------------------------------------------------------------
// image accessor: CW/SW/TW words + logical slot bytes, committed back on success

bool ReadDouble(const uint8_t* slot, double* out);   // defined below; used by the shadow
int  WriteDouble(uint8_t* slot, double v);

// May a double be held in the shadow's cached form? EXACTLY the value classes
// ReadDouble accepts out of an 80-bit slot: true zeros and normal doubles.
//
// This is load-bearing, not a micro-check. A cached double bypasses the ReadDouble
// gate on the next read, so anything cacheable here must be something that gate would
// have re-admitted. DENORMALS are the case that bites: AddCore may return one by
// gradual underflow, WriteDouble stores it as a *normal* extF80, and ReadDouble then
// refuses it (exponent below double's normal range) so the next op falls back to the
// EXACT unit — which computes it at 64-bit precision and does NOT underflow. Caching
// such a value would silently keep that op on the fast path and change the result.
// (Unreachable with this game's float-range values, which is exactly why it would
// have gone unnoticed.) Inf/NaN can never reach here — the cores reject them — but
// the test covers them for free.
inline bool CacheableDouble(double v) {
    uint64_t b;
    memcpy(&b, &v, 8);
    int e = (int)((b >> 52) & 0x7FF);
    if (e == 0) return (b << 1) == 0;                // ±0 yes, denormal no
    return e != 0x7FF;                               // normal yes, inf/NaN no
}

// THE SHADOW REGISTER FILE (session-30 R1 — the profile's #1 recommendation).
//
// The image's eight 80-bit slots are held in LOGICAL order (ST0 at img+28), so the
// straightforward implementation pays for that layout twice on every op: a push/pop
// physically rotates 70+70 bytes, and every operand round-trips extF80<->double. The
// profile measured ~50% of in-match x87 ops as pushes/pops and named this marshaling
// — not the arithmetic — as the bulk of the 29.4% x87 phase.
//
// So the slots live HERE instead, in a CIRCULAR buffer whose head is ST0. That is not
// an approximation of the image layout, it IS the image layout: a push overwrites the
// entry that was logical 7 (the bytes the memmove version dropped off the end) and a
// pop leaves the freed entry at logical 7 (where the memmove version copied it), so a
// flush reproduces the same 80 bytes the old code would have written — including the
// stale bytes of empty registers, which fnsave makes guest-visible.
//
// COHERENCE CONTRACT. Single ops keep environment words write-through; batches
// cache SW/TW until EndBatch, with FNSTSW composing the current TOP explicitly.
// Outside a batch only the 80 slot bytes are lazy,
// and the shadow is flushed/dropped at every point the guest image can be observed:
//   * FpuRestoreHost/FpuCaptureHost (fpu_host.cpp) — pointer-identity hooked, which by
//     construction covers EVERY external guest-image access on this host: the dispatch
//     bracket, the escape bracket, GCALL's nested state, boot init.
//   * the EXACT unit (X87Exec/X87ExactOnImage) — flushed before, dropped after.
// Re-binding is also self-checked: Load() drops the shadow unless the owning image AND
// its TOP still match, so a state switch can never be read through a stale cache.
using Shadow=X87JitShadow;
Shadow g_sh;                     // single-threaded engine, exactly like the FPU itself

struct FImg {
    uint8_t* img;
    uint16_t cw, sw, tw;
    int top;
    bool batch = false;
    uint32_t memBase = 0, memSize = 0;
    uint8_t* memHost = nullptr;

    Shadow::Ent& E(int logi) { return g_sh.ent[(g_sh.head + logi) & 7]; }

    void Load(uint8_t* image) {
        img = image;
        memcpy(&cw, img + 0, 2);
        memcpy(&sw, img + 4, 2);
        memcpy(&tw, img + 8, 2);
        top = (sw >> 11) & 7;
        if (!g_sh.live || g_sh.owner != image || g_sh.top != top) {
            for (int i = 0; i < 8; ++i) {          // rebind: one 80-byte read, then cached
                memcpy(g_sh.ent[i].raw, image + 28 + 10 * i, 10);
                g_sh.ent[i].rawValid = true;
                g_sh.ent[i].dValid = false;
            }
            g_sh.owner = image;
            g_sh.head = 0;
            g_sh.top = top;
            g_sh.live = true;
        }
    }
    void Commit() {
        // A batch publishes its environment once. Both FNSTSW forms compose TOP
        // from `top` explicitly, and Push/Pop maintain the shadow anchor already.
        if (batch) return;
        sw = (uint16_t)((sw & ~kTopMask) | (top << 11));
        if (!batch) {
            memcpy(img + 4, &sw, 2);
            memcpy(img + 8, &tw, 2);
        }
        g_sh.top = top;                            // keep the mapping's anchor in step
    }
    void BeginBatch() {
        batch = true;
#if defined(TJ_SWITCH_TRANSLATED)
        memBase = GuestBase(); memSize = GuestSize();
        memHost = static_cast<uint8_t*>(GuestHostBase());
#endif
    }
    void EndBatch() { batch = false; Commit(); }
    const void* ReadMem(uint32_t ea, uint32_t size) const {
        const uint32_t off = ea - memBase;
        if (memHost && size <= memSize && off <= memSize - size)
            return memHost + off;
        return GuestPtrConst<void>(ea, size);
    }
    void* WriteMem(uint32_t ea, uint32_t size) const {
        const uint32_t off = ea - memBase;
        if (memHost && size <= memSize && off <= memSize - size)
            return memHost + off;
        return GuestPtr<void>(ea, size);
    }
    uint16_t Ld16(uint32_t ea) const { uint16_t v; memcpy(&v, ReadMem(ea,2),2); return v; }
    uint32_t Ld32(uint32_t ea) const { uint32_t v; memcpy(&v, ReadMem(ea,4),4); return v; }
    uint64_t Ld64(uint32_t ea) const { uint64_t v; memcpy(&v, ReadMem(ea,8),8); return v; }
    void St16(uint32_t ea,uint16_t v) const { memcpy(WriteMem(ea,2),&v,2); }
    void St32(uint32_t ea,uint32_t v) const { memcpy(WriteMem(ea,4),&v,4); }
    void St64(uint32_t ea,uint64_t v) const { memcpy(WriteMem(ea,8),&v,8); }
    void PushEnt(const Shadow::Ent& value, int tag) {
        // Copy before moving head: FLD ST(7) can name the overwritten entry.
        const Shadow::Ent saved = value;
        g_sh.head = (g_sh.head - 1) & 7;
        E(0) = saved;
        top = (top - 1) & 7;
        SetTagPhys(top, tag);
        g_sh.top = top;
    }
    int Phys(int logi) const { return (top + logi) & 7; }
    int Tag(int logi) const { return (tw >> (2 * Phys(logi))) & 3; }
    void SetTagPhys(int phys, int t) {
        tw = (uint16_t)((tw & ~(3u << (2 * phys))) | ((unsigned)t << (2 * phys)));
    }
    // Raw byte access, for the forms that move whole 80-bit values (fld/fstp m80, fxch,
    // fld st(i), the sign twiddles). Conservative: materializes the bytes and drops the
    // double cache, because the caller may WRITE through this pointer.
    uint8_t* Slot(int logi) {
        Shadow::Ent& e = E(logi);
        if (!e.rawValid) { WriteDouble(e.raw, e.d); e.rawValid = true; }
        e.dValid = false;
        return e.raw;
    }

    // ---- the hot paths: values as doubles, no extF80 round trip ----
    // Read ST(logi) as an exact double; false = empty, or a value the fast path may not
    // touch (the ReadDouble gate is unchanged — this only removes the re-parsing).
    bool GetD(int logi, double* out) {
        if (Tag(logi) == 3) return false;
        Shadow::Ent& e = E(logi);
        if (e.dValid) { *out = e.d; return true; }
        if (!e.rawValid) return false;             // (unreachable: one form is always live)
        if (!ReadDouble(e.raw, &e.d)) return false;
        e.dValid = true;
        *out = e.d;
        return true;
    }
    // Write ST(logi) = v (finite) and set its tag exactly as WriteDouble/fnsave would.
    void SetD(int logi, double v) {
        Shadow::Ent& e = E(logi);
        if (CacheableDouble(v)) {
            e.d = v;
            e.dValid = true;
            e.rawValid = false;                    // bytes materialize at flush
        } else {                                   // keep the gate's verdict intact
            WriteDouble(e.raw, v);
            e.rawValid = true;
            e.dValid = false;
        }
        SetTagPhys(Phys(logi), v == 0.0 ? 1 : 0);  // ±0 -> tag 1, else normal -> 0
    }

    void SetC1(int v) { sw = (uint16_t)((sw & ~kC1) | (v ? kC1 : 0)); }
    void SetCmp(int c0, int c2, int c3) {
        sw = (uint16_t)((sw & ~(kC0 | kC1 | kC2 | kC3)) |
                        (c0 ? kC0 : 0) | (c2 ? kC2 : 0) | (c3 ? kC3 : 0));
    }

    // push a raw 10-byte value; caller has verified the dest phys reg is empty
    void PushRaw(const uint8_t v[10], int tag) {
        g_sh.head = (g_sh.head - 1) & 7;           // the old logical 7 is overwritten,
        Shadow::Ent& e = g_sh.ent[g_sh.head];      // exactly as the 70-byte shift did
        memcpy(e.raw, v, 10);
        e.rawValid = true;
        e.dValid = false;
        top = (top - 1) & 7;
        g_sh.top = top;                            // see Pop(): keeps the mapping honest
        SetTagPhys(top, tag);
    }
    // push a double straight into the new ST0 (no extF80 materialization)
    void PushD(double v) {
        g_sh.head = (g_sh.head - 1) & 7;
        Shadow::Ent& e = g_sh.ent[g_sh.head];
        if (CacheableDouble(v)) {                  // see SetD: the cache honors the gate
            e.d = v;
            e.dValid = true;
            e.rawValid = false;
        } else {
            WriteDouble(e.raw, v);
            e.rawValid = true;
            e.dValid = false;
        }
        top = (top - 1) & 7;
        g_sh.top = top;                            // see Pop(): keeps the mapping honest
        SetTagPhys(top, v == 0.0 ? 1 : 0);
    }
    // pop: free phys(0); the freed entry becomes logical slot 7 by construction (the
    // hardware FNSAVE layout after a pop — the same bytes the old memmove placed there)
    // The stack moves are recorded in g_sh.top as they happen, NOT at Commit: an op that
    // pushed/popped and then bailed to EXACT never commits, so the image keeps the old
    // TOP while the shadow head has moved — recording it here makes that mismatch visible
    // to the next Load(), which rebinds and throws the speculative move away. Without it
    // the invariant would rest on "no fast path ever falls back after moving the stack",
    // which is true today and would be silent to break.
    void Pop() {
        SetTagPhys(top, 3);
        g_sh.head = (g_sh.head + 1) & 7;
        top = (top + 1) & 7;
        g_sh.top = top;
    }
};

// Materialize the shadow's slots into the image it owns. Cheap and rare: the boundary
// hooks below and the EXACT fallback are the only callers (~dozens/frame vs ~285k ops).
void ShadowFlush() {
    if (!g_sh.live || !g_sh.owner) return;
    for (int i = 0; i < 8; ++i) {
        Shadow::Ent& e = g_sh.ent[(g_sh.head + i) & 7];
        if (!e.rawValid) { WriteDouble(e.raw, e.d); e.rawValid = true; }
        memcpy(g_sh.owner + 28 + 10 * i, e.raw, 10);
    }
}

// ---------------------------------------------------------------------------------
// extF80 image <-> double (lossless where the fast path commits)

inline double Pow2(int k) {                        // k in [-1022, 1023]
    uint64_t b = (uint64_t)(k + 1023) << 52;
    double d;
    memcpy(&d, &b, 8);
    return d;
}

// The value must be EXACTLY a double: true zero, or a normal extF80 whose
// significand has <= 53 significant bits and whose exponent is in double's normal
// range. Everything else (denormal, unnormal, pseudo, inf, NaN, 64-bit-significand
// values from fild m64 / fld m80 / fld constants / EXACT transcendentals) refuses.
bool ReadDouble(const uint8_t* slot, double* out) {
    uint64_t sig;
    uint16_t se;
    memcpy(&sig, slot, 8);
    memcpy(&se, slot + 8, 2);
    int e = se & 0x7FFF;
    if (e == 0) {
        if (sig) return false;                     // denormal / pseudo-denormal
        *out = (se & 0x8000) ? -0.0 : 0.0;
        return true;
    }
    if (e == 0x7FFF) return false;                 // inf / NaN / pseudo
    if (!(sig >> 63)) return false;                // unnormal
    if (sig & 0x7FF) return false;                 // more than 53 significant bits
    int ue = e - 0x3FFF;
    if (ue < -1022 || ue > 1023) return false;     // outside double normal range
    const uint64_t bits = ((uint64_t)(se & 0x8000) << 48) |
                          ((uint64_t)(ue + 1023) << 52) |
                          ((sig >> 11) & 0xFFFFFFFFFFFFFull);
    memcpy(out, &bits, sizeof bits);
    return true;
}

inline int Clz64(uint64_t v) {                     // v != 0
    int n = 0;
    while (!(v >> 63)) { v <<= 1; ++n; }
    return n;
}

// v is finite (normal, denormal or zero double) — conversion is exact. Returns the
// fnsave-regenerated tag for the written value (0 valid, 1 zero).
int WriteDouble(uint8_t* slot, double v) {
    uint64_t b;
    memcpy(&b, &v, 8);
    uint16_t sgn = (uint16_t)((b >> 63) ? 0x8000 : 0);
    int be = (int)((b >> 52) & 0x7FF);
    uint64_t frac = b & 0xFFFFFFFFFFFFFull;
    uint64_t sig;
    uint16_t se;
    int tag;
    if (be == 0) {
        if (!frac) { sig = 0; se = sgn; tag = 1; }
        else {                                     // denormal double -> normal extF80
            int lz = Clz64(frac);                  // >= 12
            sig = frac << lz;
            se = (uint16_t)(sgn | (unsigned)(15372 - lz));
            tag = 0;
        }
    } else {
        sig = 0x8000000000000000ull | (frac << 11);
        se = (uint16_t)(sgn | (unsigned)(be + 15360));
        tag = 0;
    }
    memcpy(slot, &sig, 8);
    memcpy(slot + 8, &se, 2);
    return tag;
}

// tag as fnsave regenerates it, from raw 80-bit bytes (for the raw-move ops)
int TagOfRaw(const uint8_t* ten) {
    uint64_t sig;
    uint16_t se;
    memcpy(&sig, ten, 8);
    memcpy(&se, ten + 8, 2);
    int e = se & 0x7FFF;
    if (e == 0x7FFF) return 2;
    if (e == 0) return sig ? 2 : 1;
    return (sig >> 63) ? 0 : 2;
}

// ---------------------------------------------------------------------------------
// guest memory.  The upstream PC/Android fast unit was written for the engine's
// original HOST-FLAT address model and dereferenced the 32-bit guest EA directly.
// Switch uses TJ_SWITCH_TRANSLATED: Xbox addresses live inside the 256 MiB backing
// allocation, so EVERY fast-x87 memory form must go through the same translation
// helpers as the EXACT unit.  Direct `(void*)ea` accesses crash as soon as FAST sees
// its first memory operand.
inline uint16_t Ld16(uint32_t ea) { uint16_t v; memcpy(&v, GuestPtrConst<void>(ea, 2), 2); return v; }
inline uint32_t Ld32(uint32_t ea) { uint32_t v; memcpy(&v, GuestPtrConst<void>(ea, 4), 4); return v; }
inline uint64_t Ld64(uint32_t ea) { uint64_t v; memcpy(&v, GuestPtrConst<void>(ea, 8), 8); return v; }
inline void St16(uint32_t ea, uint16_t v) { memcpy(GuestPtr<void>(ea, 2), &v, 2); }
inline void St32(uint32_t ea, uint32_t v) { memcpy(GuestPtr<void>(ea, 4), &v, 4); }
inline void St64(uint32_t ea, uint64_t v) { memcpy(GuestPtr<void>(ea, 8), &v, 8); }

// f32/f64 memory operand: must be zero or normal (denormal -> DE semantics, NaN/inf
// NaN-propagation semantics — both EXACT-only). Conversion to double is exact.
bool LoadMemF32(const FImg& F, uint32_t ea, double* out) {
    uint32_t u = F.Ld32(ea);
    uint32_t exp = (u >> 23) & 0xFF;
    if (exp == 0xFF) return false;
    if (exp == 0 && (u & 0x7FFFFF)) return false;
    float f;
    memcpy(&f, &u, 4);
    *out = (double)f;
    return true;
}
bool LoadMemF64(const FImg& F, uint32_t ea, double* out) {
    uint64_t u = F.Ld64(ea);
    uint32_t exp = (uint32_t)(u >> 52) & 0x7FF;
    if (exp == 0x7FF) return false;
    if (exp == 0 && (u & 0xFFFFFFFFFFFFFull)) return false;
    memcpy(out, &u, 8);
    return true;
}

// ---------------------------------------------------------------------------------
// arithmetic cores: value + PE (true inexactness) + C1 (magnitude grew on rounding),
// all bit-equivalent to the EXACT unit under RC=nearest / PC=53 on these operands

struct AR { double r; bool pe; bool c1; };

// r = x + y  (subtraction: caller negates y)
bool AddCore(double x, double y, AR* o) {
    double s = x + y;
    uint64_t rb;
    memcpy(&rb, &s, 8);
    int rexp = (int)((rb >> 52) & 0x7FF);
    if (rexp >= 0x7FE) return false;               // overflow region: EXACT semantics
    double bb = s - x;                             // Knuth TwoSum: err is EXACT
    double aa = s - bb;
    double da = x - aa;
    double db = y - bb;
    double err = da + db;
    o->r = s;
    o->pe = (err != 0.0);
    o->c1 = o->pe && (std::signbit(err) != std::signbit(s));
    return true;
}

bool MulCore(double x, double y, AR* o) {
    if (x == 0.0 || y == 0.0) {                    // exact signed zero
        o->r = x * y;
        o->pe = false;
        o->c1 = false;
        return true;
    }
    double p = x * y;
    uint64_t rb;
    memcpy(&rb, &p, 8);
    int rexp = (int)((rb >> 52) & 0x7FF);
    // keep the fma residual exactly representable: result well inside normal range
    if (rexp < 60 || rexp >= 0x7FE) return false;
    double err = std::fma(x, y, -p);               // x*y - p, exact
    o->r = p;
    o->pe = (err != 0.0);
    o->c1 = o->pe && (std::signbit(err) != std::signbit(p));
    return true;
}

bool DivCore(double x, double y, AR* o) {          // x / y
    if (y == 0.0) return false;                    // #Z semantics: EXACT
    if (x == 0.0) {
        o->r = x / y;                              // exact signed zero
        o->pe = false;
        o->c1 = false;
        return true;
    }
    if (std::fabs(x) < 0x1p-960) return false;     // keep q*y - x representable
    double q = x / y;
    uint64_t rb;
    memcpy(&rb, &q, 8);
    int rexp = (int)((rb >> 52) & 0x7FF);
    if (rexp < 60 || rexp >= 0x7FE) return false;
    double rem = std::fma(q, y, -x);               // q*y - x, exact (division residual)
    o->pe = (rem != 0.0);
    // q - x/y = rem/y: magnitude grew iff sign(q - x/y) == sign(q)
    o->c1 = o->pe && ((std::signbit(rem) != std::signbit(y)) == std::signbit(q));
    o->r = q;
    return true;
}

bool SqrtCore(double a, AR* o) {
    if (a == 0.0) {                                // sqrt(±0) = ±0, exact
        o->r = a;
        o->pe = false;
        o->c1 = false;
        return true;
    }
    if (a < 0.0) return false;                     // #IA semantics: EXACT
    if (a < 0x1p-900) return false;                // keep r*r - a representable
    double r = std::sqrt(a);
    double err = std::fma(r, r, -a);               // r*r - a
    o->r = r;
    o->pe = (err != 0.0);
    o->c1 = o->pe && (err > 0.0);                  // r > sqrt(a) iff r*r > a
    return true;
}

inline bool IsNormalD(double v) {
    uint64_t b;
    memcpy(&b, &v, 8);
    int e = (int)((b >> 52) & 0x7FF);
    return e >= 1 && e <= 0x7FE;
}

// RC-honoring round-to-integer-valued (FE mode is verified round-to-nearest, so
// nearbyint IS RC=00's nearest-even)
inline double RoundRc(double v, int rc) {
    switch (rc) {
    case 0: return std::nearbyint(v);
    case 1: return std::floor(v);
    case 2: return std::ceil(v);
    default: return std::trunc(v);
    }
}

constexpr int kFall = -2;                          // == kX87FastFallback

} // namespace

// =================================================================================

// ---- shadow coherence hooks (x87_exact.h documents the contract) ----
// Pointer-identity gated: a caller hands us whatever image it is about to read or
// overwrite, and we act only if the shadow is that image's cache.
void X87FastFlushImage(uint8_t* image) {
    if (g_sh.live && g_sh.owner == image) ShadowFlush();
}
void X87FastInvalidateImage(const uint8_t* image) {
    if (g_sh.owner == image) { g_sh.live = false; g_sh.owner = nullptr; }
}

void X87FastInlineCommit(CpuState& s,const double* values,uint32_t dirty,uint16_t sw) {
    FImg F;F.Load(s.fpu.image);
    // The generated path has proved CW=027F, initial/final TW=FFFF, matching
    // TOP, normal double results and every memory access before this call.
    for(unsigned i=0;i<8;++i) if(dirty&(1u<<i)) {
        auto& e=F.E(i);e.d=values[i];e.dValid=true;e.rawValid=false;
    }
    F.sw=sw;F.Commit();
}

X87JitShadow* X87FastJitShadow(){return &g_sh;}

void X87FastInlineCommitState(CpuState& s,const double* values,uint32_t mask,uint16_t sw){
    FImg F;F.Load(s.fpu.image);
    const unsigned valuesWritten=mask&255,active=(mask>>8)&255,tagsWritten=(mask>>16)&255,head=(mask>>24)&7;
    for(unsigned i=0;i<8;++i){
        if(valuesWritten&(1u<<i)){auto& e=F.E(i);e.d=values[i];e.dValid=true;e.rawValid=false;}
        if(tagsWritten&(1u<<i))F.SetTagPhys((F.top+i)&7,(active&(1u<<i))?(values[i]==0.0?1:0):3);
    }
    g_sh.head=(g_sh.head+head)&7;F.top=(F.top+head)&7;g_sh.top=F.top;F.sw=sw;F.Commit();
}

bool X87FastWanted() {
#if defined(_M_IX86) || defined(__i386__)
    // On the x86 host the guest x87 state lives on the REAL FPU between gate
    // boundaries; host-double/libm code may clobber it. NATIVE mode is the fast
    // path there anyway.
    if (const char* e = std::getenv("TJ_ENG_FAST"))
        if (*e == '1')
            printf("[eng] TJ_ENG_FAST ignored on x86 hosts (NATIVE/EXACT only)\n");
    return false;
#else
    const char* e = std::getenv("TJ_ENG_FAST");
    if (!(e && *e == '1')) return false;
    if (std::fegetround() != FE_TONEAREST) {
        printf("[eng] TJ_ENG_FAST refused: host FE mode is not round-to-nearest\n");
        return false;
    }
    printf("[eng] x87 FAST unit enabled (TJ_ENG_FAST=1): host-double core, EXACT fallback\n");
    return true;
#endif
}

template<bool CheckedEnvironment = false>
static __attribute__((always_inline)) inline int FastOp(CpuState& s, FImg& F, uint8_t op, uint8_t modrm, uint32_t ea) {
    const uint16_t rawCw = F.cw, rawSw = F.sw;
    if constexpr (!CheckedEnvironment) {
    if ((rawSw & ~rawCw) & 0x3F) return kFall;     // pending unmasked #MF: EXACT delivers
    if (op == 0x9B) return 1;                      // fwait, nothing pending: no-op
    if (op < 0xD8 || op > 0xDF) return kFall;
    if ((rawCw & 0x3F) != 0x3F) return kFall;      // any unmasked exception: EXACT only
    if (((rawCw & 0x1F3F) | 0x0040) != rawCw) return kFall;   // un-normalized CW
    }

    const int mod = modrm >> 6, reg = (modrm >> 3) & 7, rm = modrm & 7;
    const int rc = (F.cw >> 10) & 3;
    const int pc = (F.cw >> 8) & 3;
    const bool arithOk = (rc == 0 && pc == 2);     // RN + 53-bit == host double

    // ---- shared helpers ---------------------------------------------------------

    // binary arithmetic, kind: 0 add, 1 mul, 4 sub, 5 subr, 6 div, 7 divr
    auto RunKind = [&](int kind, double a, double b, AR* o) -> bool {
        switch (kind) {
        case 0: return AddCore(a, b, o);
        case 4: return AddCore(a, -b, o);
        case 5: return AddCore(b, -a, o);
        case 1: return MulCore(a, b, o);
        case 6: return DivCore(a, b, o);
        default: return DivCore(b, a, o);
        }
    };

    // compare codes for exact-double operands (identical order predicate to extF80)
    auto CmpCodes = [&](double a, double b) {
        if (a > b) F.SetCmp(0, 0, 0);
        else if (a < b) F.SetCmp(1, 0, 0);
        else F.SetCmp(0, 0, 1);                    // equal (±0 == ∓0)
    };

    // ST0-dest binary against an already-loaded double operand (memory forms)
    auto MemArith = [&](int kind, double b) -> int {
        double a;
        if (!F.GetD(0, &a)) return kFall;
        if (kind == 2 || kind == 3) {              // fcom / fcomp
            CmpCodes(a, b);
            if (kind == 3) F.Pop();
            F.Commit();
            return 1;
        }
        if (!arithOk) return kFall;
        AR o;
        if (!RunKind(kind, a, b, &o)) return kFall;
        F.SetD(0, o.r);
        if (o.pe) F.sw |= kPEf;
        F.SetC1(o.c1);
        F.Commit();
        return 1;
    };

    // register-form binary: a = ST0, b = ST(i), result to dst (logical), pops 0/1
    auto RegArith = [&](int kind, int srcI, int dst, int pops) -> int {
        double a, b;
        if (!F.GetD(0, &a) || !F.GetD(srcI, &b)) return kFall;
        if (!arithOk) return kFall;
        AR o;
        if (!RunKind(kind, a, b, &o)) return kFall;
        F.SetD(dst, o.r);
        if (o.pe) F.sw |= kPEf;
        F.SetC1(o.c1);
        if (pops) F.Pop();
        F.Commit();
        return 1;
    };

    // register compare: ST0 vs ST(i)/value, then pops
    auto RegCmp = [&](int srcI, int pops) -> int {
        double a, b;
        if (!F.GetD(0, &a) || !F.GetD(srcI, &b)) return kFall;
        CmpCodes(a, b);
        for (int i = 0; i < pops; ++i) F.Pop();
        F.Commit();
        return 1;
    };

    // fild: exact int load (m64 beyond 2^53 falls back)
    auto LoadInt = [&](int64_t v) -> int {
        if (v > (int64_t)1 << 53 || v < -((int64_t)1 << 53)) return kFall;
        if (F.Tag(7) != 3) return kFall;           // push room (phys top-1 == logical 7)
        F.PushD((double)v);
        F.SetC1(0);
        F.Commit();
        return 1;
    };

    // fist/fistp
    auto StoreMemInt = [&](int size, bool pop) -> int {
        double v;
        if (!F.GetD(0, &v)) return kFall;
        double r = RoundRc(v, rc);
        bool ok;
        switch (size) {
        case 16: ok = (r >= -32768.0 && r <= 32767.0); break;
        case 32: ok = (r >= -2147483648.0 && r <= 2147483647.0); break;
        default: ok = (r >= -0x1p63 && r < 0x1p63); break;
        }
        if (!ok) return kFall;                     // invalid/indefinite: EXACT semantics
        int64_t iv = (int64_t)r;
        if (size == 16) F.St16(ea, (uint16_t)iv);
        else if (size == 32) F.St32(ea, (uint32_t)iv);
        else F.St64(ea, (uint64_t)iv);
        bool pe = (r != v);
        if (pe) F.sw |= kPEf;
        F.SetC1(pe && (std::fabs(r) > std::fabs(v)));
        if (pop) F.Pop();
        F.Commit();
        return 1;
    };

    // fst/fstp m32 (m64 from a double register is always exact — separate path)
    auto StoreMemF32 = [&](bool pop) -> int {
        double v;
        if (!F.GetD(0, &v)) return kFall;
        if (rc != 0) return kFall;                 // store rounding honors RC
        float f = (float)v;
        uint32_t fb;
        memcpy(&fb, &f, 4);
        uint32_t fexp = (fb >> 23) & 0xFF;
        if (fexp == 0xFF) return kFall;            // overflow: OE semantics
        if (fexp == 0 && (fb & 0x7FFFFF)) return kFall;   // denormal: UE semantics
        if (f == 0.0f && v != 0.0) return kFall;   // underflow-to-zero: UE semantics
        F.St32(ea, fb);
        bool pe = ((double)f != v);
        if (pe) F.sw |= kPEf;
        F.SetC1(pe && (std::fabs((double)f) > std::fabs(v)));
        if (pop) F.Pop();
        F.Commit();
        return 1;
    };

    auto StoreMemF64 = [&](bool pop) -> int {
        double v;
        if (!F.GetD(0, &v)) return kFall;
        uint64_t b;
        memcpy(&b, &v, 8);                         // register IS a double: exact store
        F.St64(ea, b);
        F.SetC1(0);
        if (pop) F.Pop();
        F.Commit();
        return 1;
    };

    // fld of a double value (memory f32/f64 already converted)
    auto PushDouble = [&](double v) -> int {
        if (F.Tag(7) != 3) return kFall;           // dest occupied: EXACT stack fault
        F.PushD(v);
        F.SetC1(0);
        F.Commit();
        return 1;
    };

    switch (op) {
    // ------------------------------------------------------------------ D8
    case 0xD8:
        if (mod != 3) {
            double b;
            if (!LoadMemF32(F, ea, &b)) return kFall;
            return MemArith(reg, b);
        }
        if (reg == 2 || reg == 3) return RegCmp(rm, reg == 3 ? 1 : 0);
        return RegArith(reg, rm, 0, 0);

    // ------------------------------------------------------------------ D9
    case 0xD9:
        if (mod != 3) {
            switch (reg) {
            case 0: {                              // fld m32
                double v;
                if (!LoadMemF32(F, ea, &v)) return kFall;
                return PushDouble(v);
            }
            case 2: return StoreMemF32(false);     // fst m32
            case 3: return StoreMemF32(true);      // fstp m32
            case 5: {                              // fldcw
                uint16_t v = (uint16_t)((F.Ld16(ea) & 0x1F3F) | 0x0040);
                // if the NEW CW unmasks a pending sticky flag, EXACT's StoreImage
                // derives SW.ES/B into the image — that path stays EXACT-only
                if ((F.sw & 0x3F) & (uint16_t)~v) return kFall;
                F.cw = v;
                memcpy(F.img + 0, &v, 2);
                return 1;                          // C-codes and flags preserved
            }
            case 7:                                // fnstcw
                F.St16(ea, F.cw);
                return 1;
            default: return kFall;
            }
        }
        switch (modrm) {
        case 0xC0: case 0xC1: case 0xC2: case 0xC3:
        case 0xC4: case 0xC5: case 0xC6: case 0xC7: {     // fld st(i): raw copy
            if (F.Tag(rm) == 3) return kFall;      // source empty: EXACT stack fault
            if (F.Tag(7) != 3) return kFall;       // dest occupied
            const auto& value = F.E(rm);
            const int tag = value.rawValid ? TagOfRaw(value.raw) : (value.d == 0.0 ? 1 : 0);
            F.PushEnt(value, tag);
            F.SetC1(0);
            F.Commit();
            return 1;
        }
        case 0xC8: case 0xC9: case 0xCA: case 0xCB:
        case 0xCC: case 0xCD: case 0xCE: case 0xCF: {     // fxch st(i): raw swap
            if (F.Tag(0) == 3 || F.Tag(rm) == 3) return kFall;
            const Shadow::Ent a = F.E(0), b = F.E(rm);
            F.E(0) = b;
            F.E(rm) = a;
            int ta = F.Tag(0), tb = F.Tag(rm);     // (tags read before writing)
            F.SetTagPhys(F.Phys(0), tb);
            F.SetTagPhys(F.Phys(rm), ta);
            F.SetC1(0);
            F.Commit();
            return 1;
        }
        case 0xE0:                                 // fchs
        case 0xE1: {                               // fabs
            if (F.Tag(0) == 3) return kFall;
            uint16_t se;
            memcpy(&se, F.Slot(0) + 8, 2);
            if (modrm == 0xE0) se ^= 0x8000;
            else se &= 0x7FFF;
            memcpy(F.Slot(0) + 8, &se, 2);
            F.SetC1(0);                            // tag unaffected by sign
            F.Commit();
            return 1;
        }
        case 0xE4: {                               // ftst
            double a;
            if (!F.GetD(0, &a)) return kFall;
            CmpCodes(a, 0.0);
            F.Commit();
            return 1;
        }
        case 0xE8: case 0xEA: case 0xEB: case 0xEC: case 0xED: case 0xEE: {
            // fld1 / fldl2e / fldpi / fldlg2 / fldln2 / fldz — RC-rounded, raw push
            if (F.Tag(7) != 3) return kFall;
            int up = (rc == 0 || rc == 2) ? 1 : 0;
            uint64_t sig;
            uint16_t se;
            int tag = 0;
            switch (modrm) {
            case 0xE8: sig = 0x8000000000000000ull; se = 0x3FFF; break;
            case 0xEA: sig = 0xB8AA3B295C17F0BBull + (unsigned)up; se = 0x3FFF; break;
            case 0xEB: sig = 0xC90FDAA22168C234ull + (unsigned)up; se = 0x4000; break;
            case 0xEC: sig = 0x9A209A84FBCFF798ull + (unsigned)up; se = 0x3FFD; break;
            case 0xED: sig = 0xB17217F7D1CF79ABull + (unsigned)up; se = 0x3FFE; break;
            default:   sig = 0; se = 0; tag = 1; break;
            }
            uint8_t ten[10];
            memcpy(ten, &sig, 8);
            memcpy(ten + 8, &se, 2);
            F.PushRaw(ten, tag);
            F.SetC1(0);
            F.Commit();
            return 1;
        }
        case 0xFA: {                               // fsqrt
            double a;
            if (!F.GetD(0, &a)) return kFall;
            if (!arithOk) return kFall;
            AR o;
            if (!SqrtCore(a, &o)) return kFall;
            F.SetD(0, o.r);
            if (o.pe) F.sw |= kPEf;
            F.SetC1(o.c1);
            F.Commit();
            return 1;
        }
        case 0xFC: {                               // frndint (honors all RC values)
            double a;
            if (!F.GetD(0, &a)) return kFall;
            double r = RoundRc(a, rc);
            F.SetD(0, r);
            bool pe = (r != a);
            if (pe) F.sw |= kPEf;
            F.SetC1(pe && (std::fabs(r) > std::fabs(a)));
            F.Commit();
            return 1;
        }
        // ------------------------- transcendentals (the FAST contract) ----------
        case 0xF0: {                               // f2xm1
            double a;
            if (!F.GetD(0, &a)) return kFall;
            if (a == 0.0) { F.SetC1(0); F.Commit(); return 1; }   // exact, ±0 kept
            if (std::fabs(a) > 1.0) return kFall;  // out-of-domain pass-through: EXACT
            double r = std::expm1(a * 0x1.62e42fefa39efp-1);      // x * ln2
            if (!IsNormalD(r)) return kFall;
            F.SetD(0, r);
            F.sw |= kPEf;
            F.SetC1(0);
            F.Commit();
            return 1;
        }
        case 0xF1: {                               // fyl2x: ST1 = ST1 * log2(ST0), pop
            double x, y;
            if (!F.GetD(0, &x) || !F.GetD(1, &y)) return kFall;
            if (!(x > 0.0) || x == 1.0 || y == 0.0) return kFall;  // specials: EXACT
            double r = y * std::log2(x);
            if (!IsNormalD(r)) return kFall;
            F.SetD(1, r);
            F.sw |= kPEf;
            F.SetC1(0);
            F.Pop();
            F.Commit();
            return 1;
        }
        case 0xF3: {                               // fpatan: ST1 = atan2(ST1, ST0), pop
            double x, y;
            if (!F.GetD(0, &x) || !F.GetD(1, &y)) return kFall;
            if (x == 0.0 || y == 0.0) return kFall;               // specials: EXACT
            double r = std::atan2(y, x);
            if (!IsNormalD(r)) return kFall;
            F.SetD(1, r);
            F.sw |= kPEf;
            F.SetC1(0);
            F.Pop();
            F.Commit();
            return 1;
        }
        case 0xFB:                                 // fsincos
        case 0xFE:                                 // fsin
        case 0xFF: {                               // fcos
            bool push = (modrm == 0xFB);
            double a;
            if (!F.GetD(0, &a)) return kFall;
            if (push && F.Tag(7) != 3) return kFall;              // no room for cos
            if (a == 0.0) {                        // exact: sin(±0)=±0, cos=1
                if (modrm == 0xFF) F.SetD(0, 1.0);
                else if (push) {
                    uint8_t ten[10];
                    int tag = WriteDouble(ten, 1.0);
                    F.PushRaw(ten, tag);
                }
                F.SetC1(0);
                F.sw &= (uint16_t)~kC2;
                F.Commit();
                return 1;
            }
            if (!(std::fabs(a) < 1024.0)) return kFall;   // 66-bit-pi reduction: EXACT
            double sn = 0.0, cs = 0.0;
            if (modrm != 0xFF) { sn = std::sin(a); if (!IsNormalD(sn)) return kFall; }
            if (modrm != 0xFE) { cs = std::cos(a); if (!IsNormalD(cs)) return kFall; }
            if (modrm == 0xFE) F.SetD(0, sn);
            else if (modrm == 0xFF) F.SetD(0, cs);
            else {
                F.SetD(0, sn);
                uint8_t ten[10];
                int tag = WriteDouble(ten, cs);
                F.PushRaw(ten, tag);
            }
            F.sw |= kPEf;
            F.SetC1(0);
            F.sw &= (uint16_t)~kC2;
            F.Commit();
            return 1;
        }
        default: return kFall;                     // fxam/fscale/fnop/f2-only forms
        }

    // ------------------------------------------------------------------ DA
    case 0xDA:
        if (mod != 3) {
            double b = (double)(int32_t)F.Ld32(ea);  // exact
            return MemArith(reg, b);
        }
        if (modrm == 0xE9) return RegCmp(1, 2);    // fucompp (quiet: same on non-NaN)
        return kFall;

    // ------------------------------------------------------------------ DB
    case 0xDB:
        if (mod != 3) {
            switch (reg) {
            case 0: return LoadInt((int32_t)F.Ld32(ea));    // fild m32
            case 2: return StoreMemInt(32, false);        // fist m32
            case 3: return StoreMemInt(32, true);         // fistp m32
            case 5: {                                     // fld m80: raw push
                if (F.Tag(7) != 3) return kFall;
                uint8_t ten[10];
                memcpy(ten, F.ReadMem(ea, 10), 10);
                F.PushRaw(ten, TagOfRaw(ten));
                F.SetC1(0);
                F.Commit();
                return 1;
            }
            case 7: {                                     // fstp m80: raw store + pop
                if (F.Tag(0) == 3) return kFall;
                memcpy(F.WriteMem(ea, 10), F.Slot(0), 10);
                F.SetC1(0);
                F.Pop();
                F.Commit();
                return 1;
            }
            default: return kFall;
            }
        }
        if (modrm == 0xE2) {                       // fnclex
            F.sw &= 0x7F00;                        // clear flags + ES + B, keep C/TOP
            F.Commit();
            return 1;
        }
        return kFall;

    // ------------------------------------------------------------------ DC
    case 0xDC:
        if (mod != 3) {
            double b;
            if (!LoadMemF64(F, ea, &b)) return kFall;
            return MemArith(reg, b);
        }
        switch (reg) {                             // dst = st(i); same kind numbering
        case 0: case 1: case 4: case 5: case 6: case 7:
            return RegArith(reg, rm, rm, 0);
        default: return kFall;
        }

    // ------------------------------------------------------------------ DD
    case 0xDD:
        if (mod != 3) {
            switch (reg) {
            case 0: {                              // fld m64
                double v;
                if (!LoadMemF64(F, ea, &v)) return kFall;
                return PushDouble(v);
            }
            case 2: return StoreMemF64(false);     // fst m64
            case 3: return StoreMemF64(true);      // fstp m64
            case 7: {                              // fnstsw m16 (no-wait)
                uint16_t v = (uint16_t)((F.sw & ~kTopMask) | (F.top << 11));
                F.St16(ea, v);
                return 1;
            }
            default: return kFall;
            }
        }
        switch (reg) {
        case 0:                                    // ffree st(i)
            F.SetTagPhys(F.Phys(rm), 3);
            F.SetC1(0);
            F.Commit();
            return 1;
        case 2: case 3: {                          // fst/fstp st(i): raw copy
            if (F.Tag(0) == 3) return kFall;
            int t0 = F.Tag(0);
            F.E(rm) = F.E(0);
            F.SetTagPhys(F.Phys(rm), t0);
            F.SetC1(0);
            if (reg == 3) F.Pop();
            F.Commit();
            return 1;
        }
        case 4: return RegCmp(rm, 0);              // fucom st(i)
        case 5: return RegCmp(rm, 1);              // fucomp st(i)
        default: return kFall;
        }

    // ------------------------------------------------------------------ DE
    case 0xDE:
        if (mod != 3) {
            double b = (double)(int16_t)F.Ld16(ea);  // exact
            return MemArith(reg, b);
        }
        if (modrm == 0xD9) return RegCmp(1, 2);    // fcompp
        switch (reg) {                             // dst = st(i), pop
        case 0: case 1: case 4: case 5: case 6: case 7:
            return RegArith(reg, rm, rm, 1);
        default: return kFall;
        }

    // ------------------------------------------------------------------ DF
    case 0xDF:
        if (mod != 3) {
            switch (reg) {
            case 0: return LoadInt((int16_t)F.Ld16(ea));    // fild m16
            case 2: return StoreMemInt(16, false);        // fist m16
            case 3: return StoreMemInt(16, true);         // fistp m16
            case 5: return LoadInt((int64_t)F.Ld64(ea));    // fild m64
            case 7: return StoreMemInt(64, true);         // fistp m64
            default: return kFall;
            }
        }
        if (modrm == 0xE0) {                       // fnstsw ax (no-wait)
            uint16_t v = (uint16_t)((F.sw & ~kTopMask) | (F.top << 11));
            s.r[EAX] = (s.r[EAX] & 0xFFFF0000u) | v;
            return 1;
        }
        return kFall;

    default:
        return kFall;
    }
}

int X87FastExec(CpuState& s, uint8_t op, uint8_t modrm, uint32_t ea) {
    FImg F;
    F.Load(s.fpu.image);
    return FastOp(s, F, op, modrm, ea);
}

template<uint8_t Op,uint8_t Mask,uint8_t Value>
static __attribute__((always_inline)) inline int FastKnown(CpuState& s,FImg& F,uint8_t modrm,uint32_t ea) {
    // Constant propagation removes unrelated opcode, ModRM and operand forms.
    // Arithmetic, environment gates and exact fallback remain the same FastOp.
    return FastOp<true>(s,F,Op,(modrm&Mask)|Value,ea);
}

static inline bool PreparedEnvironment(const FImg& F) {
    return (F.cw&0x3F)==0x3F && (((F.cw&0x1F3F)|0x0040)==F.cw);
}

// Normal double batches use a compact register file. The public shadow remains
// the authority at entry/exit; exceptional values and unsupported instructions
// return to FastOp before they execute. Arithmetic and status use the same cores.
static int DoubleBatch(CpuState& s,FImg& F,const X87Desc* d,int n,const uint32_t* eas) {
    if(n<4 || !PreparedEnvironment(F) || (F.cw&0x0F00)!=0x0200) return 0;
    double value[8]{};
    uint8_t tag[8]{};
    const int bias=(F.top-g_sh.head)&7;
    const unsigned shift=(unsigned)bias*2;
    const uint32_t rotated=((uint32_t)F.tw>>shift)|((uint32_t)F.tw<<(16-shift));
    for(int slot=0;slot<8;++slot) {
        tag[slot]=(rotated>>(2*slot))&3;
        if(tag[slot]==3)continue;
        auto& ent=g_sh.ent[slot];
        if(ent.dValid)value[slot]=ent.d;
        else {
            if(!ent.rawValid || !ReadDouble(ent.raw,&value[slot]))return 0;
            ent.d=value[slot];ent.dValid=true;
        }
    }
    int head=g_sh.head,top=F.top,done=0;
    uint16_t sw=F.sw;
    unsigned dirty=0;
    auto read=[&](int slot){return tag[slot]!=3;};
    auto setC1=[&](bool c){sw=(uint16_t)((sw&~kC1)|(c?kC1:0));};
    auto pop=[&](){tag[head]=3;head=(head+1)&7;top=(top+1)&7;};
    auto put=[&](int slot,double v){value[slot]=v;tag[slot]=v==0.0?1:0;dirty|=1u<<slot;};
    auto compare=[&](double a,double b){
        sw=(uint16_t)((sw&~(kC0|kC1|kC2|kC3))|(a<b?kC0:a==b?kC3:0));
    };
    for(;done<n;++done) {
        const uint8_t k=d[done].prepared,m=d[done].modrm;
        const uint32_t ea=d[done].hasMem?eas[done]:0;
        const int other=(head+(m&7))&7;
        double a=0,b=0;
        int kind=0,dst=head,pops=0;
        if(k==1 || k==18) {                         // FLD m32/m64
            if(!(k==1?LoadMemF32(F,ea,&a):LoadMemF64(F,ea,&a))) break;
            const int next=(head-1)&7;
            if(tag[next]!=3) break;
            head=next;top=(top-1)&7;put(head,a);setC1(false);continue;
        }
        if(k==5) {                                  // FLD ST(i)
            const int next=(head-1)&7;
            if(tag[other]==3 || tag[next]!=3 || !read(other)) break;
            a=value[other];head=next;top=(top-1)&7;put(head,a);setC1(false);continue;
        }
        if(k==6) {                                  // FXCH ST(i)
            if(!read(head) || !read(other)) break;
            a=value[head];value[head]=value[other];value[other]=a;
            const uint8_t t=tag[head];tag[head]=tag[other];tag[other]=t;
            dirty|=(1u<<head)|(1u<<other);setC1(false);continue;
        }
        if(k==9 || k==34) {                         // FST/FSTP ST(i)
            if(!read(head)) break;
            value[other]=value[head];tag[other]=tag[head];dirty|=1u<<other;
            setC1(false);if(k==9)pop();continue;
        }
        if(k==10) {                                 // FNSTSW AX
            const uint16_t status=(uint16_t)((sw&~kTopMask)|(top<<11));
            s.r[EAX]=(s.r[EAX]&0xFFFF0000u)|status;continue;
        }
        if(k>=49 && k<=55) {
        if(k==51 || k==52) {                        // FLD1 / FLDZ
            const int next=(head-1)&7;if(tag[next]!=3)break;
            head=next;top=(top-1)&7;put(head,k==51?1.0:0.0);setC1(false);continue;
        }
        if(k==49 || k==50) {                        // FCHS / FABS, tag unchanged
            if(!read(head))break;
            value[head]=k==49?-value[head]:std::fabs(value[head]);
            dirty|=1u<<head;setC1(false);continue;
        }
        if(k==53) {                                 // FTST
            if(!read(head))break;
            compare(value[head],0.0);continue;
        }
        if(k==54 || k==55) {                        // FSQRT / FRNDINT
            if(!read(head))break;
            AR out;
            if(k==54) {if(!SqrtCore(value[head],&out))break;}
            else {
                const double before=value[head];out.r=RoundRc(before,0);
                out.pe=out.r!=before;out.c1=out.pe&&std::fabs(out.r)>std::fabs(before);
            }
            put(head,out.r);if(out.pe)sw|=kPEf;setC1(out.c1);continue;
        }
        }
        if(k==2 || k==14 || k==19 || k==20) {        // FST/FSTP m32/m64
            if(!read(head)) break;
            a=value[head];
            if(k==2 || k==14) {
                const float f=(float)a;uint32_t bits;memcpy(&bits,&f,4);
                const unsigned exp=(bits>>23)&255;
                if(exp==255 || (exp==0 && (bits&0x7FFFFF)) || (f==0.0f && a!=0.0)) break;
                F.St32(ea,bits);
                const bool pe=(double)f!=a;if(pe)sw|=kPEf;
                setC1(pe && std::fabs((double)f)>std::fabs(a));
            } else {
                uint64_t bits;memcpy(&bits,&a,8);F.St64(ea,bits);setC1(false);
            }
            if(k==2 || k==20)pop();
            continue;
        }
        const bool mem=(k==3 || k==4 || (k>=11 && k<=13) ||
                        (k>=15 && k<=17) || (k>=21 && k<=28));
        if(mem) {
            if(!(d[done].op==0xD8?LoadMemF32(F,ea,&b):LoadMemF64(F,ea,&b))) break;
            if(!read(head)) break;
            a=value[head];kind=(m>>3)&7;
            if(kind==2 || kind==3) {compare(a,b);if(kind==3)pop();continue;}
        } else {
            const bool reg=(k>=35 && k<=48) || k==7 || k==8 || (k>=29 && k<=33);
            if(!reg) break;
            const int src=k==29?(head+1)&7:other;
            if(!read(head) || !read(src)) break;
            a=value[head];b=value[src];kind=(m>>3)&7;
            if(k==29) {compare(a,b);pop();pop();continue;}
            if(d[done].op==0xD8 && (kind==2 || kind==3)) {
                compare(a,b);if(kind==3)pop();continue;
            }
            dst=d[done].op==0xD8?head:other;
            pops=d[done].op==0xDE?1:0;
        }
        AR out;bool ok;
        switch(kind) {
        case 0:ok=AddCore(a,b,&out);break;
        case 1:ok=MulCore(a,b,&out);break;
        case 4:ok=AddCore(a,-b,&out);break;
        case 5:ok=AddCore(b,-a,&out);break;
        case 6:ok=DivCore(a,b,&out);break;
        case 7:ok=DivCore(b,a,&out);break;
        default:ok=false;break;
        }
        if(!ok) break;
        put(dst,out.r);if(out.pe)sw|=kPEf;setC1(out.c1);if(pops)pop();
        // A denormal result is a completed instruction, but its next read must
        // reach the original ext80 gate. Publish it before ending the prefix.
        if(!CacheableDouble(out.r)){++done;break;}
    }
    for(int slot=0;slot<8;++slot) if(dirty&(1u<<slot)) {
        auto& ent=g_sh.ent[slot];
        if(CacheableDouble(value[slot])) {
            ent.d=value[slot];ent.dValid=true;ent.rawValid=false;
        } else {
            WriteDouble(ent.raw,value[slot]);ent.rawValid=true;ent.dValid=false;
        }
    }
    uint16_t tw=0;
    for(int slot=0;slot<8;++slot)tw|=(uint16_t)((unsigned)tag[slot]<<(2*((slot+bias)&7)));
    g_sh.head=head;g_sh.top=top;F.top=top;F.tw=tw;F.sw=sw;
    return done;
}

#if defined(TJ_HARNESS)
static uint64_t g_x87Census[8][256];
extern "C" void tj_x87_census_dump() {
    uint64_t tot=0;for(auto&r:g_x87Census)for(auto v:r)tot+=v;
    printf("[x87-census] helper ops=%llu\n",(unsigned long long)tot);
    for(int k=0;k<30;++k){int bo=0,bm=0;uint64_t bv=0;
        for(int o=0;o<8;++o)for(int m=0;m<256;++m)if(g_x87Census[o][m]>bv){bv=g_x87Census[o][m];bo=o;bm=m;}
        if(!bv)break;printf("[x87-census] %02X %02X %llu\n",0xD8+bo,bm,(unsigned long long)bv);g_x87Census[bo][bm]=0;}
}
#endif
int X87FastRunN(CpuState& s, const X87Desc* d, int n, const uint32_t* eas) {
    if (n <= 0) return 0;
#if defined(TJ_HARNESS)
    for(int q=0;q<n;++q)++g_x87Census[d[q].op&7][d[q].modrm];
#endif
    FImg F;
    F.Load(s.fpu.image);
    F.BeginBatch();
    bool checkedEnvironment=PreparedEnvironment(F);
    int i = DoubleBatch(s,F,d,n,eas);
    for (; i < n; ++i) {
        const uint8_t m=d[i].modrm;
        const uint32_t ea=d[i].hasMem?eas[i]:0u;
        int r;
        if (!checkedEnvironment) {
            r=FastOp(s,F,d[i].op,m,ea);
            checkedEnvironment=PreparedEnvironment(F);
        } else switch(d[i].prepared){
        case 1:r=FastKnown<0xD9,0,0x00>(s,F,m,ea);break;
        case 2:r=FastKnown<0xD9,0,0x18>(s,F,m,ea);break;
        case 3:r=FastKnown<0xD8,0,0x08>(s,F,m,ea);break;
        case 4:r=FastKnown<0xD8,0,0x00>(s,F,m,ea);break;
        case 5:r=FastKnown<0xD9,7,0xC0>(s,F,m,ea);break;
        case 6:r=FastKnown<0xD9,7,0xC8>(s,F,m,ea);break;
        case 7:r=FastKnown<0xDE,7,0xC0>(s,F,m,ea);break;
        case 8:r=FastKnown<0xDE,7,0xC8>(s,F,m,ea);break;
        case 9:r=FastKnown<0xDD,7,0xD8>(s,F,m,ea);break;
        case 10:r=FastKnown<0xDF,0,0xE0>(s,F,m,ea);break;
        case 11:r=FastKnown<0xD8,0,0x10>(s,F,m,ea);break;
        case 12:r=FastKnown<0xD8,0,0x18>(s,F,m,ea);break;
        case 13:r=FastKnown<0xD8,0,0x30>(s,F,m,ea);break;
        case 14:r=FastKnown<0xD9,0,0x10>(s,F,m,ea);break;
        case 15:r=FastKnown<0xD8,0,0x20>(s,F,m,ea);break;
        case 16:r=FastKnown<0xD8,0,0x28>(s,F,m,ea);break;
        case 17:r=FastKnown<0xD8,0,0x38>(s,F,m,ea);break;
        case 18:r=FastKnown<0xDD,0,0x00>(s,F,m,ea);break;
        case 19:r=FastKnown<0xDD,0,0x10>(s,F,m,ea);break;
        case 20:r=FastKnown<0xDD,0,0x18>(s,F,m,ea);break;
        case 21:r=FastKnown<0xDC,0,0x00>(s,F,m,ea);break;
        case 22:r=FastKnown<0xDC,0,0x08>(s,F,m,ea);break;
        case 23:r=FastKnown<0xDC,0,0x10>(s,F,m,ea);break;
        case 24:r=FastKnown<0xDC,0,0x18>(s,F,m,ea);break;
        case 25:r=FastKnown<0xDC,0,0x20>(s,F,m,ea);break;
        case 26:r=FastKnown<0xDC,0,0x28>(s,F,m,ea);break;
        case 27:r=FastKnown<0xDC,0,0x30>(s,F,m,ea);break;
        case 28:r=FastKnown<0xDC,0,0x38>(s,F,m,ea);break;
        case 29:r=FastKnown<0xDE,0,0xD9>(s,F,m,ea);break;
        case 30:r=FastKnown<0xDE,7,0xE0>(s,F,m,ea);break;
        case 31:r=FastKnown<0xDE,7,0xE8>(s,F,m,ea);break;
        case 32:r=FastKnown<0xDE,7,0xF0>(s,F,m,ea);break;
        case 33:r=FastKnown<0xDE,7,0xF8>(s,F,m,ea);break;
        case 34:r=FastKnown<0xDD,7,0xD0>(s,F,m,ea);break;
        case 35:r=FastKnown<0xD8,7,0xC0>(s,F,m,ea);break;
        case 36:r=FastKnown<0xD8,7,0xC8>(s,F,m,ea);break;
        case 37:r=FastKnown<0xD8,7,0xD0>(s,F,m,ea);break;
        case 38:r=FastKnown<0xD8,7,0xD8>(s,F,m,ea);break;
        case 39:r=FastKnown<0xD8,7,0xE0>(s,F,m,ea);break;
        case 40:r=FastKnown<0xD8,7,0xE8>(s,F,m,ea);break;
        case 41:r=FastKnown<0xD8,7,0xF0>(s,F,m,ea);break;
        case 42:r=FastKnown<0xD8,7,0xF8>(s,F,m,ea);break;
        case 43:r=FastKnown<0xDC,7,0xC0>(s,F,m,ea);break;
        case 44:r=FastKnown<0xDC,7,0xC8>(s,F,m,ea);break;
        case 45:r=FastKnown<0xDC,7,0xE0>(s,F,m,ea);break;
        case 46:r=FastKnown<0xDC,7,0xE8>(s,F,m,ea);break;
        case 47:r=FastKnown<0xDC,7,0xF0>(s,F,m,ea);break;
        case 48:r=FastKnown<0xDC,7,0xF8>(s,F,m,ea);break;
        case 49:r=FastKnown<0xD9,0,0xE0>(s,F,m,ea);break;
        case 50:r=FastKnown<0xD9,0,0xE1>(s,F,m,ea);break;
        case 51:r=FastKnown<0xD9,0,0xE8>(s,F,m,ea);break;
        case 52:r=FastKnown<0xD9,0,0xEE>(s,F,m,ea);break;
        case 53:r=FastKnown<0xD9,0,0xE4>(s,F,m,ea);break;
        case 54:r=FastKnown<0xD9,0,0xFA>(s,F,m,ea);break;
        case 55:r=FastKnown<0xD9,0,0xFC>(s,F,m,ea);break;
        default:
            r=FastOp(s,F,d[i].op,m,ea);
            // Generic instructions include FLDCW and FNINIT; these invalidate
            // the batch's hoisted environment check even when they succeed.
            checkedEnvironment=PreparedEnvironment(F);
            break;
        }
        if (r != 1)
            break;
    }
    F.EndBatch();
    return i;
}


// =================================================================================
// v0.90 call kernels (x87_kernels.inc) — installation and differential self-test.
#include "engine/x87_kernels.inc"

namespace {
uint32_t KernelCodeHash(uint32_t va, uint32_t end) {
    if (!GuestMemoryContains(va, end - va)) return 0;
    const uint8_t* p = static_cast<const uint8_t*>(GuestPtrRaw(va, end - va));
    uint32_t h = 2166136261u; for (uint32_t i = 0; i < end - va; ++i) { h ^= p[i]; h *= 16777619u; } return h;
}
struct KernelDesc { uint32_t va, end, hash; uint32_t (*fn)(CpuState&); const char* name;
                    uint32_t extraVa, extraEnd, extraHash; };
const KernelDesc kKernels[] = {
    {0x6EFE0, 0x6F069, 0xBF933631u, &X87Kernel_RayPlane, "ray-plane 6EFE0", 0, 0, 0},
    {0x12390, 0x1250B, 0xFDCA9D38u, &X87Kernel_PointInTriangle, "point-in-triangle 12390+122C0", 0x122C0, 0x12381, 0xE8F32A5Fu},
    {0x12210, 0x122B6, 0x8BB4641Cu, &X87Kernel_ClosestOnTriangleEdges, "closest-on-edges 12210+12100", 0x12100, 0x12204, 0x7DD1A6B4u},
    // Fused loop over RayPlane and PointInTriangle: listed after both, installed only with them.
    {0x6F070, 0x6F214, 0x3A042F81u, &X87Kernel_RaycastMesh, "raycast-mesh 6F070 (+6EFE0, 12390)", 0, 0, 0},
};
}  // namespace

int EngineInstallCallKernels(bool enabled) {
    // Kernels reproduce the FAST unit; never install them for the EXACT/native units.
    const uint32_t* gate = X87InlineGate();
    if (!enabled || !gate || !*gate) { printf("[kernels] not installed enabled=%u fastX87=%u\n", enabled, gate && *gate); return 0; }
    int n = 0;
    kern::g_codeLo = GuestCodeLo() >= 4096 ? GuestCodeLo() - 4096 : 0; kern::g_codeHi = GuestCodeHi();
    if (!g_gmFastSize) { printf("[kernels] not installed: no guest window\n"); return 0; }
    for (const auto& k : kKernels) {
        const uint32_t h = KernelCodeHash(k.va, k.end), h2 = k.extraVa ? KernelCodeHash(k.extraVa, k.extraEnd) : 0;
        bool ok = h == k.hash && (!k.extraVa || h2 == k.extraHash);
        if (k.va == 0x6F070) ok = ok && n >= 2 && KernelCodeHash(0x6EFE0, 0x6F069) == 0xBF933631u && KernelCodeHash(0x12390, 0x1250B) == 0xFDCA9D38u &&
                                  KernelCodeHash(0x122C0, 0x12381) == 0xE8F32A5Fu;
        if (ok && jit::JitRegisterKernel(k.va, k.fn, k.name)) ++n;
        printf("[kernels] %s signature=%08X%s installed=%u\n", k.name, h, ok ? "" : " (unsupported executable)", ok);
    }
    return n;
}

// Harness-only proof: run each original routine (interpreter/JIT + FAST unit) and the
// kernel from identical random states and require identical registers, flags, x87
// environment/live slots, memory (data and the whole stack window) and retired count.
int EngineCallKernelSelfTest(unsigned trials, uint32_t scratch, uint32_t bytes) {
    if (bytes < 0x2000 || !GuestMemoryContains(scratch, bytes)) return -1;
    const uint32_t* gate = X87InlineGate(); if (!gate || !*gate) { printf("[kernel-selftest] FAST unit off\n"); return -1; }
    uint8_t* mem = static_cast<uint8_t*>(GuestPtrRaw(scratch, bytes));
    std::vector<uint8_t> saved(mem, mem + bytes), before(bytes), afterA(bytes);
    jit::JitKernelsEnable(false);                  // the reference is the original code only
    uint32_t rng = 0x1234567u;
    auto rnd = [&]() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; };
    auto uf = [&](float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFFF) / 16777216.0f; };
    auto put = [&](uint32_t va, float f) { std::memcpy(mem + (va - scratch), &f, 4); };
    auto putu = [&](uint32_t va, uint32_t u) { std::memcpy(mem + (va - scratch), &u, 4); };
    auto special = [&](float f) -> float {          // occasional refusal / edge operands
        const uint32_t r = rnd() % 200; uint32_t u;
        if (r == 0) { u = 0x7FC00000u; std::memcpy(&f, &u, 4); }       // NaN
        else if (r == 1) { u = 0x00000123u; std::memcpy(&f, &u, 4); }  // denormal
        else if (r == 2) f = 0.0f; else if (r == 3) f = -0.0f;
        else if (r == 4) f = std::ldexp(1.0f, 120);                      // huge
        return f; };
    const uint32_t data = scratch, esp = scratch + bytes - 0x200, sentinel = 0x00000F00u;
    unsigned pass[4] = {}, refused[4] = {}, fail = 0, raycastHits = 0; uint32_t seen[4][8] = {};   // retired-count path coverage bitmaps
    for (unsigned t = 0; t < trials; ++t) {
        const int which = (int)(rnd() % 4);
        std::memcpy(mem, saved.data(), bytes);
        for (uint32_t i = 0; i < 0x400; i += 4) put(data + i, uf(-1, 1));
        CpuState c{};
        for (int i = 0; i < 8; ++i) c.r[i] = rnd();
        c.r[ESP] = esp; c.eflags = (rnd() & (F_CF | F_PF | F_AF | F_ZF | F_SF | F_OF)) | 2u;
        // FPU: CW 027F, random TOP, 0..4 live slots, PE set or clear.
        uint8_t* img = c.fpu.image; std::memset(img, 0, sizeof c.fpu.image);
        const uint16_t cw = 0x027F; std::memcpy(img, &cw, 2);
        const int top = (int)(rnd() & 7), live = (int)(rnd() % 5);
        uint16_t sw = (uint16_t)((top << 11) | ((rnd() % 10) ? 0x20 : 0) | (rnd() & 0x4700)), tw = 0xFFFF;
        for (int i = 0; i < live; ++i) {
            const double v = (rnd() & 7) ? (double)uf(-1000, 1000) : 0.0;
            WriteDouble(img + 28 + 10 * i, v);
            const int phys = (top + i) & 7; tw = (uint16_t)((tw & ~(3u << (2 * phys))) | ((v == 0.0 ? 1u : 0u) << (2 * phys)));
        }
        std::memcpy(img + 4, &sw, 2); std::memcpy(img + 8, &tw, 2);
        uint32_t fn;
        if (which == 0) {                                   // RayPlane
            const uint32_t plane = data + 0x10, origin = data + 0x30, dir = data + 0x50, outPt = data + 0x70, outT = data + 0x90;
            float nx = uf(-1, 1), ny = uf(-1, 1), nz = uf(-1, 1); put(plane, special(nx)); put(plane + 4, ny); put(plane + 8, nz); put(plane + 12, uf(-200, 200));
            float dx = uf(-1, 1), dy = uf(-1, 1), dz = uf(-1, 1);
            if ((rnd() % 4) == 0) { dz = nz != 0 ? -(nx * dx + ny * dy) / nz + uf(-0.002f, 0.002f) : dz; }   // near-parallel
            put(dir, dx); put(dir + 4, special(dy)); put(dir + 8, dz);
            put(origin, uf(-100, 100)); put(origin + 4, uf(-100, 100)); put(origin + 8, special(uf(-100, 100)));
            putu(esp, plane); putu(esp + 4, origin); putu(esp + 8, dir); putu(esp + 12, outPt); putu(esp + 16, outT);
            fn = 0x6EFE0;
        } else if (which == 3) {                            // RaycastMesh
            const uint32_t mesh = data + 0x400, origin = data + 0x300, a3 = data + 0x320, a4 = data + 0x340, a5 = data + 0x360;
            const uint32_t groups = rnd() % 4, triBase = data + 0x800;
            mem[mesh - scratch] = (uint8_t)groups;
            uint32_t tri = triBase;
            const float ox = uf(-20, 20), oy = uf(-5, 30), oz = uf(-20, 20);
            put(origin, ox); put(origin + 4, special(oy)); put(origin + 8, oz);
            for (uint32_t g = 0; g < groups; ++g) {
                const uint32_t count = (rnd() % 5 == 0) ? 0 : rnd() % 7;
                putu(mesh + g * 8 + 4, count); putu(mesh + g * 8 + 8, tri);
                for (uint32_t k = 0; k < count; ++k, tri += 0x44) {
                    float v[9];
                    const bool under = (rnd() & 3) != 0;       // most triangles straddle the ray
                    for (int i = 0; i < 3; ++i) {
                        v[3 * i] = under ? ox + uf(-8, 8) : uf(-40, 40);
                        v[3 * i + 1] = uf(-10, 10) + ((rnd() & 7) ? 0.0f : 40.0f);
                        v[3 * i + 2] = under ? oz + uf(-8, 8) : uf(-40, 40);
                    }
                    if ((rnd() % 6) == 0) v[4] = v[1], v[7] = v[1];   // flat floor
                    const float e1x = v[3] - v[0], e1y = v[4] - v[1], e1z = v[5] - v[2], e2x = v[6] - v[0], e2y = v[7] - v[1], e2z = v[8] - v[2];
                    float nx = e1y * e2z - e1z * e2y, ny = e1z * e2x - e1x * e2z, nz = e1x * e2y - e1y * e2x;
                    const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (len > 0) { nx /= len; ny /= len; nz /= len; }
                    if ((rnd() % 8) == 0) { ny = 0.0f; }               // wall: parallel to the ray
                    put(tri, nx); put(tri + 4, ny); put(tri + 8, nz); put(tri + 12, -(nx * v[0] + ny * v[1] + nz * v[2]));
                    for (int i = 0; i < 9; ++i) put(tri + 0x10 + 4 * i, v[i]);
                    put(tri + 0x34, nx); put(tri + 0x38, ny); put(tri + 0x3C, nz);
                    put(tri + 0x40, uf(-1, 1));
                }
            }
            putu(esp, mesh); putu(esp + 4, origin); putu(esp + 8, a3); putu(esp + 12, a4); putu(esp + 16, a5);
            fn = 0x6F070;
        } else if (which == 2) {                            // ClosestOnTriangleEdges
            const uint32_t tri = data + 0x200, pt = data + 0x260, outp = data + 0x280;
            float v[9]; for (float& x : v) x = uf(-50, 50);
            const uint32_t r = rnd() % 10;
            if (r == 0) for (int c = 0; c < 3; ++c) v[3 + c] = v[c];             // degenerate edge
            if (r == 1) for (int c = 0; c < 3; ++c) v[6 + c] = v[3 + c];
            for (int i = 0; i < 9; ++i) put(tri + 0x10 + 4 * i, i == 7 ? special(v[i]) : v[i]);
            for (int c = 0; c < 3; ++c) put(pt + 4 * c, c == 1 ? special(uf(-60, 60)) : uf(-60, 60));
            if (r == 2) for (int c = 0; c < 3; ++c) put(pt + 4 * c, v[c]);     // on a vertex
            putu(esp, tri); putu(esp + 4, pt); putu(esp + 8, outp);
            fn = 0x12210;
        } else {                                            // PointInTriangle
            const uint32_t tri = data + 0x100, pt = data + 0x180;
            float v[9]; for (float& x : v) x = uf(-50, 50);
            const uint32_t r = rnd() % 8;
            float n[3] = {uf(-1, 1), uf(-1, 1), uf(-1, 1)};
            if (r == 0) n[1] = -n[0]; else if (r == 1) n[2] = n[0]; else if (r == 2) n[2] = -n[1];   // axis ties
            for (int i = 0; i < 9; ++i) put(tri + 0x10 + 4 * i, i == 4 ? special(v[i]) : v[i]);
            for (int i = 0; i < 3; ++i) put(tri + 0x34 + 4 * i, i == 2 ? special(n[i]) : n[i]);
            float a = uf(0, 1), b = uf(0, 1); if (a + b > 1 && (rnd() & 1)) { a = 1 - a; b = 1 - b; }
            for (int i = 0; i < 3; ++i) put(pt + 4 * i, v[i] + a * (v[3 + i] - v[i]) + b * (v[6 + i] - v[i]) + ((rnd() & 3) ? 0 : uf(-5, 5)));
            if ((rnd() % 16) == 0) put(pt + 4, v[1]);       // on an edge row
            putu(esp, tri); putu(esp + 4, pt);
            fn = 0x12390;
        }
        std::memcpy(before.data(), mem, bytes);
        // ---- original ----
        CpuState a = c;
        a.r[ESP] = esp - 4; putu(esp - 4, sentinel); a.eip = fn;
        g_sh.live = false; g_sh.owner = nullptr;
        const RunResult rr = Run(a, sentinel, 200000);
        X87FastFlushImage(a.fpu.image); g_sh.live = false; g_sh.owner = nullptr;
        std::memcpy(afterA.data(), mem, bytes);
        // ---- kernel ----
        std::memcpy(mem, before.data(), bytes);
        CpuState b = c; b.eip = sentinel;
        const uint32_t n = which == 0 ? X87Kernel_RayPlane(b) : which == 1 ? X87Kernel_PointInTriangle(b) :
                           which == 2 ? X87Kernel_ClosestOnTriangleEdges(b) : X87Kernel_RaycastMesh(b);
        X87FastFlushImage(b.fpu.image); g_sh.live = false; g_sh.owner = nullptr;
        if (rr.kind != RunResult::Stopped) { printf("[kernel-selftest] trial %u fn=%05X original did not return (kind=%d)\n", t, fn, (int)rr.kind); ++fail; continue; }
        if (!n) {                                           // refusal must change nothing
            CpuState cc = c; cc.eip = sentinel;
            if (std::memcmp(mem, before.data(), bytes) || std::memcmp(b.r, cc.r, 32) || b.eflags != cc.eflags || std::memcmp(b.fpu.image, c.fpu.image, 28)) {
                printf("[kernel-selftest] trial %u fn=%05X refusal modified state\n", t, fn); ++fail; }
            ++refused[which]; continue;
        }
        bool ok = true; char why[160] = "";
        if (n != rr.steps) { ok = false; snprintf(why, sizeof why, "retired kernel=%u original=%llu", n, (unsigned long long)rr.steps); }
        for (int i = 0; ok && i < 8; ++i) if (a.r[i] != b.r[i]) { ok = false; snprintf(why, sizeof why, "reg%d original=%08X kernel=%08X", i, a.r[i], b.r[i]); }
        // EFLAGS are not compared: the JIT itself treats flags as dead across CALL/RET
        // (BlockFlagLiveOut) and leaves them unmaterialized at a return. The kernels
        // still compute them exactly as the interpreter would.
        if (ok && std::memcmp(a.fpu.image, b.fpu.image, 10)) {
            uint16_t s1, s2; std::memcpy(&s1, a.fpu.image + 4, 2); std::memcpy(&s2, b.fpu.image + 4, 2);
            ok = false; snprintf(why, sizeof why, "fpu env sw original=%04X kernel=%04X", s1, s2); }
        if (ok) { uint16_t twa; std::memcpy(&twa, a.fpu.image + 8, 2); const int ta = (a.fpu.image[5] >> 3) & 7;
            for (int i = 0; ok && i < 8; ++i) if (((twa >> (2 * ((ta + i) & 7))) & 3) != 3 && std::memcmp(a.fpu.image + 28 + 10 * i, b.fpu.image + 28 + 10 * i, 10)) {
                ok = false; snprintf(why, sizeof why, "live st(%d) differs", i); } }
        if (ok) for (uint32_t i = 0; i < bytes; ++i) if (afterA[i] != mem[i]) { ok = false; snprintf(why, sizeof why, "memory +%X original=%02X kernel=%02X", i, afterA[i], mem[i]); break; }
        if (ok && n < 256) seen[which][n >> 5] |= 1u << (n & 31);
        if (ok && which == 3 && (b.r[EAX] & 0xFF)) ++raycastHits;
        if (ok) ++pass[which]; else { ++fail; if (fail <= 12) printf("[kernel-selftest] FAIL trial %u fn=%05X %s\n", t, fn, why); }
    }
    std::memcpy(mem, saved.data(), bytes);
    jit::JitKernelsEnable(true);
    printf("[kernel-selftest] trials=%u rayplane pass=%u refused=%u pointtri pass=%u refused=%u edges pass=%u refused=%u raycast pass=%u (hits %u) refused=%u FAIL=%u\n",
           trials, pass[0], refused[0], pass[1], refused[1], pass[2], refused[2], pass[3], raycastHits, refused[3], fail);
    for (int k = 0; k < 3; ++k) { char line[900]; int o = snprintf(line, sizeof line, "[kernel-selftest] %s paths(retired):", k == 2 ? "edges" : k ? "pointtri" : "rayplane");
        for (int c = 0; c < 256; ++c) if (seen[k][c >> 5] >> (c & 31) & 1) o += snprintf(line + o, sizeof line - o, " %d", c);
        printf("%s\n", line); }
    return (int)fail;
}

} // namespace tj::engine
