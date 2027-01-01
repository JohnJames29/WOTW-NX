// Host unit tests for the v0.91 tournament model (pure, no guest dependency).
// g++ -std=c++17 -O1 -g -fsanitize=address,undefined tests/tournament091_tests.cpp && ./a.out
#include "../source/runtime/platform/tournament2.h"
#include <cassert>
#include <cstdio>
#include <set>
using namespace tj::platform::tour;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static std::vector<Participant> roster(unsigned n, unsigned humans, uint8_t type = TypeMelee) {
    std::vector<Participant> r(n);
    for (unsigned i = 0; i < n; ++i) { r[i].character = (uint8_t)(i % kCharacters); r[i].human = i < humans; r[i].color = (uint8_t)(i % kPaletteSize);
        if (TeamMode(type)) r[i].team = (uint8_t)(i / 2); }
    return r;
}
static State make(uint8_t format, unsigned n, unsigned humans, uint8_t type = TypeMelee, uint32_t seed = 77) {
    Settings s; s.format = format; s.type = type; State t; auto r = roster(n, humans, type);
    const bool ok = Create(t, s, r.data(), n, seed); assert(ok); (void)ok; return t;
}
static bool commit(State& t, int m, int side, uint8_t end, bool perfect = false, uint8_t drawMask = 0) {
    Result r; r.winnerSide = (int8_t)side; r.end = side < 0 ? EndDraw : end; r.perfect = perfect; r.drawMask = drawMask;
    return Commit(t, m, r, t.results);
}
static int sideOf(const State& t, int m, int entrant) { for (unsigned s = 0; s < t.match[m].sides; ++s) if (t.match[m].side[s] == entrant) return (int)s; return -1; }

static void testBracketShapes() {
    for (unsigned n = 2; n <= 32; ++n) {
        State t = make(FormatElimination, n, 1);
        const unsigned size = BracketSize(n);
        CHECK(t.bracket == size); CHECK(t.match.size() == size - 1);
        unsigned byes = 0; for (const auto& m : t.match) byes += m.state == StateBye;
        CHECK(byes == size - n);
        // Every entrant appears exactly once in round 0.
        std::multiset<int> seen; for (unsigned k = 0; k < size / 2; ++k) for (int s = 0; s < 2; ++s) if (t.match[k].side[s] >= 0) seen.insert(t.match[k].side[s]);
        CHECK(seen.size() == n); for (unsigned e = 0; e < n; ++e) CHECK(seen.count((int)e) == 1);
        // Play it out: always side 0 wins, champion decided only after the final.
        unsigned guard = 0; int m;
        while ((m = NextMatch(t)) >= 0 && guard++ < 100) { CHECK(!t.complete); CHECK(commit(t, m, 0, EndKO)); }
        CHECK(t.complete); CHECK(t.champion >= 0);
        CHECK(PlayedCount(t) == n - 1);
    }
    // Humans are seeded apart: P1/P2 meet no earlier than the final in an 8 bracket.
    State t = make(FormatElimination, 8, 2);
    int h1 = -1, h2 = -1; for (unsigned e = 0; e < 8; ++e) { if (HumanEntrant(t, e) && h1 < 0) h1 = e; else if (HumanEntrant(t, e)) h2 = e; }
    bool sameHalf = false;
    for (unsigned k = 0; k < 4; ++k) { const bool a = sideOf(t, k, h1) >= 0, b = sideOf(t, k, h2) >= 0; if (a && b) sameHalf = true; }
    CHECK(!sameHalf);
    unsigned leftH1 = 0; for (unsigned k = 0; k < 2; ++k) leftH1 += sideOf(t, k, h1) >= 0 || sideOf(t, k, h2) >= 0;
    CHECK(leftH1 == 1); // one human per half
}

static void testKnockoutSeries() {
    State t = make(FormatElimination, 4, 1);
    const int m = NextMatch(t); CHECK(m >= 0);
    const uint32_t before = t.results;
    CHECK(commit(t, m, -1, EndDraw));                 // initial draw: series starts, nothing awarded
    CHECK(t.match[m].state == StatePending && t.match[m].series && t.match[m].winsA == 0 && t.match[m].winsB == 0);
    CHECK(UnlimitedTime(t, m));
    CHECK(commit(t, m, 0, EndKO)); CHECK(t.match[m].winsA == 1 && t.match[m].state == StatePending);
    CHECK(commit(t, m, -1, EndDraw)); CHECK(t.match[m].winsA == 1 && t.match[m].winsB == 0 && t.match[m].games == 2);
    CHECK(commit(t, m, 1, EndTime)); CHECK(t.match[m].winsB == 1);
    CHECK(commit(t, m, 1, EndKO)); CHECK(t.match[m].state == StateDone && t.match[m].winner == t.match[m].side[1]);
    CHECK(t.results == before + 5);
    // A stale serial is rejected (duplicate scoring protection).
    const int n = NextMatch(t); Result r; r.winnerSide = 0; r.end = EndKO;
    CHECK(!Commit(t, n, r, t.results - 1)); CHECK(Commit(t, n, r, t.results)); CHECK(!Commit(t, n, r, t.results));
}

static void testLeagueScoring() {
    State t = make(FormatPoints, 4, 1);
    CHECK(t.match.size() == 6);
    // Entrant results: build a deterministic sheet.
    for (int m; (m = NextMatch(t)) >= 0 && t.playoff == PlayoffNone;) {
        const auto& x = t.match[m]; const int a = x.side[0], b = x.side[1];
        if (a == 0 || b == 0) CHECK(commit(t, m, a == 0 ? 0 : 1, EndKO, true));          // entrant 0: KO + Purrfect
        else if (a == 1 || b == 1) CHECK(commit(t, m, a == 1 ? 0 : 1, EndTime));         // entrant 1: timed wins
        else CHECK(commit(t, m, -1, EndDraw));                                             // 2 v 3: draw
    }
    const auto s = Standings(t);
    auto row = [&](int e) { for (const auto& r : s) if (r.entrant == e) return r; return Standing{}; };
    CHECK(row(0).ko == 3 && row(0).p == 3 && row(0).pts == 12 && row(0).l == 0);
    CHECK(row(1).tw == 2 && row(1).l == 1 && row(1).pts == 4);
    CHECK(row(2).d == 1 && row(2).l == 2 && row(2).pts == 1 && row(3).pts == 1);
    CHECK(row(2).rank == row(3).rank);                 // shared rank on equal PTS and P
    CHECK(t.complete && t.champion == 0);
    // Perfect only counts on a KO win.
    State u = make(FormatPoints, 2, 1); const int m = NextMatch(u); CHECK(commit(u, m, 0, EndTime, true));
    CHECK(Standings(u)[0].p == 0 && Standings(u)[0].pts == 2);
}

static void testLeaguePlayoffFfa() {
    State t = make(FormatPoints, 3, 1); // round robin of 3: every match a draw -> 3-way tie
    for (int m; (m = NextMatch(t)) >= 0 && t.playoff == PlayoffNone;) CHECK(commit(t, m, -1, EndDraw));
    CHECK(!t.complete && t.playoff == PlayoffFfa);
    int p = NextMatch(t); CHECK(p >= 0 && t.match[p].kind == KindPlayoff && t.match[p].sides == 3 && UnlimitedTime(t, p));
    // FFA draw between sides 0 and 2: replay among those two only.
    CHECK(commit(t, p, -1, EndDraw, false, 0b101));
    p = NextMatch(t); CHECK(p >= 0 && t.match[p].sides == 2 && t.match[p].group == 2);
    const int e = t.match[p].side[1];
    CHECK(commit(t, p, 1, EndKO));
    CHECK(t.complete && t.champion == e);
    // Playoffs add no statistics.
    unsigned played = 0; for (const auto& r : Standings(t)) played += r.played; CHECK(played == 6);
    CHECK(Standings(t)[0].entrant == e && Standings(t)[0].rank == 1);
}

static void testLeaguePlayoffBracket() {
    State t = make(FormatPoints, 6, 1); // all draws -> 6 tied -> mini elimination (8 positions, 2 byes)
    for (int m; (m = NextMatch(t)) >= 0 && t.playoff == PlayoffNone;) CHECK(commit(t, m, -1, EndDraw));
    CHECK(t.playoff == PlayoffBracket);
    int guard = 0, m;
    // Mini-elimination draw -> first-to-two series.
    m = NextMatch(t); CHECK(commit(t, m, -1, EndDraw)); CHECK(t.match[m].series && t.match[m].state == StatePending);
    while ((m = NextMatch(t)) >= 0 && guard++ < 50) CHECK(commit(t, m, 0, EndKO));
    CHECK(t.complete && t.champion >= 0);
}

// Mini-elimination playoff seeds follow the standings (PTS, P, KO, index): the best
// placed tied entrant is seed 1 and takes the bye when the count is not a power of two.
static void testPlayoffSeeding() {
    unsigned found = 0;
    for (uint32_t seed = 1; seed < 4000 && found < 20; ++seed) {
        State t = make(FormatPoints, 12, 0, TypeTeam, seed); uint32_t rng = seed * 2654435761u + 1;
        for (int m; (m = NextMatch(t)) >= 0 && t.playoff == PlayoffNone;) {
            const uint32_t r = Random(rng) % 6;
            CHECK(commit(t, m, r < 2 ? -1 : (int)(r & 1), r < 4 ? EndKO : EndTime));
        }
        if (t.playoff != PlayoffBracket) continue;
        const auto st = Standings(t); std::vector<int> tied;
        for (const auto& r : st) if (r.pts == st[0].pts && r.p == st[0].p) tied.push_back(r.entrant);
        if (tied.size() < 3) continue;
        ++found;
        int first = -1; for (unsigned m = 0; m < t.match.size(); ++m) if (t.match[m].kind == KindPlayoff) { first = (int)m; break; }
        CHECK(first >= 0 && t.match[first].side[0] == tied[0]);
        if (tied.size() == 3) CHECK(t.match[first].state == StateBye && t.match[first].winner == tied[0]);
    }
    CHECK(found > 0);
}

static void testTeams() {
    State t = make(FormatElimination, 8, 2, TypeTeam);
    CHECK(t.entrants == 4); for (unsigned e = 0; e < 4; ++e) CHECK(t.ent[e].members == 2);
    Settings s; s.format = FormatElimination; s.type = TypeTag; State u; auto r = roster(5, 1, TypeTag);
    CHECK(!Create(u, s, r.data(), 5, 1));           // odd roster: an unpaired team is rejected
    State l = make(FormatPoints, 8, 1, TypeTeam);   // 4 teams all drawing -> >2 tied teams -> mini elimination
    for (int m; (m = NextMatch(l)) >= 0 && l.playoff == PlayoffNone;) CHECK(commit(l, m, -1, EndDraw));
    CHECK(l.playoff == PlayoffBracket);
    State k = make(FormatPoints, 4, 1, TypeTeam);   // 2 teams tied -> one deciding match
    for (int m; (m = NextMatch(k)) >= 0 && k.playoff == PlayoffNone;) CHECK(commit(k, m, -1, EndDraw));
    CHECK(k.playoff == PlayoffFfa); const int m = NextMatch(k); CHECK(k.match[m].sides == 2);
}

static void testNames() {
    Participant p[5]{}; p[0].human = 1; p[0].character = 0; p[1].character = 0; p[2].character = 0; p[3].character = 1; p[4].human = 1;
    State t; t.participants = 5; for (int i = 0; i < 5; ++i) t.part[i] = p[i];
    CHECK(HumanNumber(t, 0) == 1 && HumanNumber(t, 4) == 2 && HumanNumber(t, 1) == 0);
    CHECK(CpuDuplicateNumber(p, 5, 1) == 1 && CpuDuplicateNumber(p, 5, 2) == 2 && CpuDuplicateNumber(p, 5, 3) == 0);
    CHECK(TeamLabel(0) == "TEAM A" && TeamLabel(25) == "TEAM Z" && TeamLabel(26) == "TEAM AA" && TeamLabel(31) == "TEAM AF");
    std::set<uint32_t> colors; for (unsigned i = 0; i < kPaletteSize; ++i) colors.insert(PaletteColor(i)); CHECK(colors.size() == kPaletteSize);
}

static void testPersistence() {
    for (uint8_t format : {FormatElimination, FormatPoints}) for (uint8_t type : {TypeMelee, TypeTeam, TypeTag}) {
        State t = make(format, format == FormatElimination ? 12 : 6, 3, type, 1234);
        std::strcpy(t.part[0].name, "ALICE");
        for (int i = 0, m; i < 3 && (m = NextMatch(t)) >= 0; ++i) CHECK(commit(t, m, i == 1 ? -1 : 0, EndKO, i == 2));
        Book b; b.played[1] = 3; b.won[2] = 1;
        const auto bytes = Serialize(t, b);
        State u; Book c; CHECK(Parse(bytes.data(), bytes.size(), u, c));
        CHECK(Serialize(u, c) == bytes);
        CHECK(std::strcmp(u.part[0].name, "ALICE") == 0 && c.played[1] == 3 && c.won[2] == 1 && u.results == t.results);
        CHECK(NextMatch(u) == NextMatch(t));
        // Any single-byte corruption is rejected by the hash; truncation too.
        auto bad = bytes; bad[bytes.size() / 2] ^= 0x40; State v; CHECK(!Parse(bad.data(), bad.size(), v, c));
        CHECK(!Parse(bytes.data(), bytes.size() - 1, v, c));
    }
    // An inconsistent payload with a valid hash is rejected by validation.
    State t = make(FormatPoints, 4, 1); auto bytes = Serialize(t, Book{});
    bytes[6 + 2] = 9; const uint32_t h = Hash(bytes.data(), bytes.size() - 4); std::memcpy(bytes.data() + bytes.size() - 4, &h, 4);
    State v; Book c; CHECK(!Parse(bytes.data(), bytes.size(), v, c));
    // Match rules round-trip; an out-of-range time limit is rejected.
    { State t = make(FormatElimination, 4, 1); t.set.timeLimit = 0; auto b2 = Serialize(t, Book{}); State u; Book c2;
      CHECK(Parse(b2.data(), b2.size(), u, c2) && u.set.timeLimit == 0);
      b2[6 + 9] = 4; const uint32_t h2 = Hash(b2.data(), b2.size() - 4); std::memcpy(b2.data() + b2.size() - 4, &h2, 4); CHECK(!Parse(b2.data(), b2.size(), u, c2)); }
    // Large league: 32 entrants, 496 matches round-trip.
    State big = make(FormatPoints, 32, 4); CHECK(big.match.size() == 496);
    const auto bb = Serialize(big, Book{}); State bu; CHECK(Parse(bb.data(), bb.size(), bu, c)); CHECK(bu.match.size() == 496);
}

static void testV1Migration() {
    tj::platform::TourState v; tj::platform::TourBook vb; vb.played[1] = 4; vb.won[1] = 2;
    const uint8_t chars[4] = {0, 1, 2, 3};
    CHECK(tj::platform::TourCreate(v, tj::platform::TourPoints, 4, 1, 2, 0, 4, false, chars, 0x7FF, 99));
    CHECK(tj::platform::TourRecord(v, 0, v.match[0].a, false));
    CHECK(tj::platform::TourRecord(v, 1, -1, false));
    State t; Book b; CHECK(ConvertV1(v, vb, t, b));
    CHECK(t.participants == 4 && t.part[0].human && !t.part[1].human && t.match.size() == 6 && t.results == 2);
    CHECK(b.played[1] == 4 && b.won[1] == 2);
    const auto s = Standings(t); CHECK(s[0].pts == 3);
    tj::platform::TourState e; CHECK(tj::platform::TourCreate(e, tj::platform::TourElimination, 8, 2, 1, 0, 4, true, chars, 0x7FF, 5));
    CHECK(tj::platform::TourRecord(e, 0, e.match[0].a, false));
    State u; CHECK(ConvertV1(e, vb, u, b)); CHECK(u.match.size() == 7 && u.match[4].side[0] == e.match[0].a);
    for (int m, g = 0; (m = NextMatch(u)) >= 0 && g < 20; ++g) CHECK(commit(u, m, 0, EndKO));
    CHECK(u.complete);
}

static void testSimulation() {
    State t = make(FormatElimination, 32, 0);
    for (int m, g = 0; (m = NextMatch(t)) >= 0 && g < 64; ++g) { Result r = SimulateResult(t, m); CHECK(r.winnerSide >= 0); CHECK(Commit(t, m, r, t.results)); }
    CHECK(t.complete);
    State l = make(FormatPoints, 9, 0);
    for (int m, g = 0; (m = NextMatch(l)) >= 0 && g < 400; ++g) { Result r = SimulateResult(l, m); CHECK(Commit(l, m, r, l.results)); }
    CHECK(l.complete && l.champion >= 0);
}

int main() {
    CHECK(BracketSize(2) == 2 && BracketSize(3) == 4 && BracketSize(17) == 32);
    testBracketShapes(); testKnockoutSeries(); testLeagueScoring(); testLeaguePlayoffFfa(); testLeaguePlayoffBracket(); testPlayoffSeeding();
    testTeams(); testNames(); testPersistence(); testV1Migration(); testSimulation();
    if (failures) { std::printf("tournament091: %d failure(s)\n", failures); return 1; }
    std::puts("tournament091: all tests passed");
    return 0;
}
