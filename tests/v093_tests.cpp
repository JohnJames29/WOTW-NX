// v0.93 host tests: the original menu selection motion model (menu_motion.h) and
// DeferredLog::Durable (the log line before a system applet reaches the file even
// while gameplay logging is buffered in RAM).
// g++ -std=c++17 -O1 -g -fsanitize=address,undefined -Isource tests/v093_tests.cpp -o v093_tests && ./v093_tests
#include "runtime/platform/menu_motion.h"
#include "runtime/platform/deferred_log.h"
#include "runtime/platform/adaptive_ai.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <unistd.h>
using namespace tj::platform;
static int failures = 0; static FILE* out = nullptr;   // the real stderr (the log under test redirects stdio)
#define CHECK(c) do { if (!(c)) { std::fprintf(out, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool near(float a, float b, float e = 1e-4f) { return std::fabs(a - b) <= e; }

static void motion() {
    MenuMotion m;
    // first frame of a menu: the selected row is already full size, nothing shrinks
    MenuMotionUpdate(m, 0, 1000);
    CHECK(near(MenuRowScale(m, 0, 1000), 1.15f)); CHECK(near(MenuRowScale(m, 1, 1000), 1.f));
    // selection change at tick 2000: new row grows, old row shrinks, 7 frames, linear
    MenuMotionUpdate(m, 1, 2000);
    float prevNew = 1.f, prevOld = 1.15f;
    for (uint32_t t = 0; t < 7; ++t) {
        const float n = MenuRowScale(m, 1, 2000 + t), o = MenuRowScale(m, 0, 2000 + t);
        CHECK(n > prevNew); CHECK(o < prevOld); CHECK(near(n + o, 2.15f));   // symmetric
        CHECK(near(n, 1.f + .15f * (t + 1) / 7.f));
        prevNew = n; prevOld = o;
    }
    CHECK(near(MenuRowScale(m, 1, 2006), 1.15f)); CHECK(near(MenuRowScale(m, 0, 2006), 1.f));
    CHECK(near(MenuRowScale(m, 1, 2500), 1.15f)); CHECK(near(MenuRowScale(m, 2, 2003), 1.f));
    // same selection again: no restart
    MenuMotionUpdate(m, 1, 2100); CHECK(m.since == 2000);
    // flare: smallest 6 frames after the change, largest 15 frames later, period 40
    float lo = 9, hi = 0; uint32_t loAt = 0, hiAt = 0;
    for (uint32_t t = 0; t < 40; ++t) { const float b = MenuBurstScale(m, 2000 + t);
        if (b < lo) { lo = b; loAt = t; } if (b > hi) { hi = b; hiAt = t; } }
    CHECK(loAt == 6); CHECK(hiAt == 21); CHECK(near(hi - lo, kMotionBurst, 1e-3f));
    CHECK(near(MenuBurstScale(m, 2010), MenuBurstScale(m, 2050)));
    // fall (25 frames) is slower than the rise (15 frames), as measured
    CHECK(MenuBurstScale(m, 2013) - MenuBurstScale(m, 2012) > MenuBurstScale(m, 2030) - MenuBurstScale(m, 2031));
    // a hidden selection (-1) and back snaps without a transition
    MenuMotionUpdate(m, -1, 3000); MenuMotionUpdate(m, 2, 3001);
    CHECK(near(MenuRowScale(m, 2, 3001), 1.15f)); CHECK(near(MenuRowScale(m, 1, 3001), 1.f));
}

static void durable() {
    char path[] = "/tmp/v093_durable_XXXXXX"; const int fd = mkstemp(path); CHECK(fd >= 0); close(fd);
    FILE* disk = std::fopen(path, "w"); CHECK(disk != nullptr);
    DeferredLog log; static char storage[4096];
    CHECK(log.Attach(disk, sizeof storage, storage));
    std::printf("startup line\n");                // written straight through
    log.Defer();
    std::printf("[controllers-applet] seq=1 begin\n");   // buffered in RAM
    auto fileText = [&]() { std::FILE* f = std::fopen(path, "rb"); std::string s; char b[512]; size_t n;
        while (f && (n = std::fread(b, 1, sizeof b, f)) > 0) s.append(b, n); if (f) std::fclose(f); return s; };
    CHECK(fileText().find("seq=1 begin") == std::string::npos);
    CHECK(log.Durable("controller-applet-begin"));
    const std::string after = fileText();
    CHECK(after.find("startup line") != std::string::npos);
    CHECK(after.find("[controllers-applet] seq=1 begin") != std::string::npos);
    CHECK(after.find("checkpoint 1 reason=controller-applet-begin") != std::string::npos);
    std::printf("[controllers-applet] seq=1 end rc=00000000\n");
    CHECK(log.Durable("controller-applet-end"));
    const std::string end = fileText();
    CHECK(end.find("seq=1 end") != std::string::npos);
    CHECK(end.find("seq=1 begin") < end.find("seq=1 end"));
    CHECK(log.Finish());
    std::fclose(disk); std::remove(path);
}

// CPU tiers: a scripted opponent swings every 50 frames (20 active frames, the hit
// lands 12 frames in) at arm's length. Counts how often the CPU is guarding when the
// hit lands, how often it counterattacks within 16 frames of the swing ending, and
// how quickly it reacts. Only visible observations go in (TacticalAI's own delay).
struct Spar { unsigned swings = 0, guardedHits = 0, counters = 0, attacks = 0, trades = 0; double reaction = 0; unsigned reactions = 0; };
static Spar spar(unsigned difficulty, uint32_t seed) {
    tj::platform::TacticalAI ai; ai.SetTier(difficulty); Spar r;
    std::array<tj::platform::FighterObservation, 4> f{};
    f[0].active = f[0].cpu = true; f[0].team = 1; f[0].radius = .5f; f[0].action = 9; f[0].characterClass = 0;
    f[1].active = true; f[1].team = 0; f[1].radius = .5f; f[1].action = 9; f[1].humanSlot = 0; f[1].x = 1.f;
    bool guarding = false, blocked = false, countered = false; uint32_t swingStart = 0, swingEnd = 0; bool reacted = false;
    for (uint32_t tick = 100; tick < 100 + 50 * 400; ++tick) {
        const uint32_t phase = (tick + seed) % 50;
        const bool swinging = phase < 20;
        if (phase == 0) { ++r.swings; swingStart = tick; reacted = false; blocked = countered = false; }
        if (phase == 20) swingEnd = tick;
        f[1].attacking = swinging; f[1].action = swinging ? 3 : 9; f[1].attackClass = swinging ? 4 : 0;
        f[0].guarding = guarding; f[0].action = guarding ? 0x11 : 9;
        ai.Observe(tick, f);
        const auto q = ai.Decide(tick, 0, 0, 0.f, 0.f, 1);
        if (q.commands & 0x1000) guarding = false;
        if (q.commands & (0x400 | 0x800)) { guarding = true; if (swinging && !reacted) { reacted = true; r.reaction += tick - swingStart; ++r.reactions; } }
        if (phase == 12 && swinging && guarding) { ++r.guardedHits; blocked = true; }
        if (q.commands & (8 | 16)) { ++r.attacks; if (swinging) ++r.trades; else if (blocked && !countered && tick - swingEnd < 16) { ++r.counters; countered = true; } }
    }
    return r;
}
static void cpuTiers() {
    using tj::platform::TierFor;
    CHECK(TierFor(2).delay == 12 && TierFor(3).delay < TierFor(2).delay && TierFor(4).delay < TierFor(3).delay);
    CHECK(!TierFor(2).punish && TierFor(3).punish && TierFor(4).punish);
    Spar t[3];
    for (unsigned d = 2; d <= 4; ++d) for (uint32_t seed : {0u, 7u, 23u}) { const Spar s = spar(d, seed); auto& a = t[d - 2];
        a.swings += s.swings; a.guardedHits += s.guardedHits; a.counters += s.counters; a.attacks += s.attacks; a.trades += s.trades; a.reaction += s.reaction; a.reactions += s.reactions; }
    const char* name[3] = {"legacy", "EXTREME", "UNFAIR"};
    for (unsigned i = 0; i < 3; ++i)
        std::fprintf(out, "[cpu-tier] %s swings=%u guardedHits=%u (%.0f%%) blockThenCounter=%u attacks=%u intoSwing=%u meanReaction=%.1f frames\n", name[i], t[i].swings, t[i].guardedHits,
                     100.0 * t[i].guardedHits / t[i].swings, t[i].counters, t[i].attacks, t[i].trades, t[i].reactions ? t[i].reaction / t[i].reactions : 0.0);
    CHECK(t[1].guardedHits > t[0].guardedHits); CHECK(t[2].guardedHits > t[1].guardedHits);
    CHECK(t[1].counters > t[0].counters); CHECK(t[2].counters > t[1].counters);
    CHECK(t[2].reaction / std::max(1u, t[2].reactions) < t[1].reaction / std::max(1u, t[1].reactions));
    CHECK(t[2].guardedHits < t[2].swings);   // never a certain block
}

int main() {
    out = stderr; motion(); durable(); cpuTiers();
    std::fprintf(out, "v093_tests failures=%d\n", failures);
    return failures ? 1 : 0;
}
