#pragma once
// v0.91 tournament model (host-side logic only; no guest/platform dependency).
//
// Participants (up to 32) are human or CPU fighters with a character, costume
// (original costume id 0..4), colour and optional custom name. Entrants are what
// the bracket/league ranks: one participant (Melee) or a team of two (Team / Tag
// Team; the original engine runs at most four fighters, so team matches are 2v2).
//
// Elimination: symmetrical single-elimination bracket of 4/8/16/32 positions with
// byes for the top seeds. A drawn knockout match becomes a first-to-two-decisive-wins
// series (the initial draw awards nothing; later draws add games, not wins).
// Points league: round robin. KO win 3, timed win 2, draw 1, Purrfect +1 on a KO
// win (once per match), loss 0. Ties on PTS then P for first place go to a playoff
// that adds no statistics: <=4 tied in Melee -> one free-for-all (a draw replays
// among those still tied); otherwise a mini elimination (draws -> first-to-two).
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "tournament.h" // v0.90 format (TOR1), read once for migration

namespace tj::platform::tour {

constexpr unsigned kMaxParticipants = 32, kMaxEntrants = 32, kCharacters = 11, kArenas = 13, kCostumes = 5;
constexpr unsigned kPaletteSize = 32, kMaxSides = 4;
constexpr uint8_t kNone = 0xFF;

enum Format : uint8_t { FormatNone = 0, FormatElimination = 1, FormatPoints = 2 };
enum MatchType : uint8_t { TypeMelee = 0, TypeTeam = 1, TypeTag = 2 };
enum CpuSelect : uint8_t { CpuRandom = 0, CpuManual = 1, CpuSame = 2 };
enum ArenaMode : uint8_t { ArenaRandom = 0, ArenaRotate = 1, ArenaFixed = 2 };
enum End : uint8_t { EndNone = 0, EndKO = 1, EndTime = 2, EndDraw = 3 };
enum MatchState : uint8_t { StatePending = 0, StateDone = 1, StateBye = 2 };
enum MatchKind : uint8_t { KindRegular = 0, KindPlayoff = 1 };
enum PlayoffStage : uint8_t { PlayoffNone = 0, PlayoffFfa = 1, PlayoffBracket = 2, PlayoffDone = 3 };

struct Participant {
    uint8_t character = 0, costume = 0, human = 0, color = 0, team = kNone;
    char name[16]{}; // optional custom name (upper-case ASCII); empty = default name
};
struct Entrant { uint8_t member[2]{kNone, kNone}; uint8_t members = 0, color = 0; };

struct Match {
    int8_t side[kMaxSides]{-1, -1, -1, -1};   // entrant per side; -1 = not decided yet / bye
    uint8_t sides = 2;
    int8_t feed[2]{-1, -1};                   // elimination: match whose winner fills side 0/1
    uint8_t round = 0, kind = KindRegular, state = StatePending;
    int8_t winner = -1;                       // entrant
    uint8_t end = EndNone, perfect = 0, simulated = 0, drawMask = 0;
    uint8_t arena = kNone;
    uint8_t series = 0, winsA = 0, winsB = 0, games = 0; // first-to-two tiebreak series
    uint8_t group = 0;                        // playoff generation (0 = regular)
};

struct Settings {
    uint8_t format = FormatNone, type = TypeMelee, difficulty = 1;
    uint8_t cpuSelect = CpuRandom, sameCharacter = 0, sameSkinsRandom = 0;
    uint8_t arenaMode = ArenaRandom, arenaFixed = 4, cpuWatch = 0;
    uint8_t timeLimit = 2;   // original options: 0 none, 1 = 60 s, 2 = 90 s, 3 = 120 s
};
constexpr unsigned kTimeLimits = 4;

struct State {
    Settings set;
    uint8_t participants = 0, entrants = 0, bracket = 0; // bracket = positions (elimination / mini elimination)
    std::array<Participant, kMaxParticipants> part{};
    std::array<Entrant, kMaxEntrants> ent{};
    std::vector<Match> match;
    uint16_t regular = 0;                      // matches [0, regular) are the regular schedule
    uint8_t complete = 0, playoff = PlayoffNone, playoffGroup = 0;
    int8_t champion = -1;
    uint32_t seed = 1, results = 0;            // results = committed results (duplicate protection)
    uint8_t arenaCursor = 0;
};

struct Book { uint16_t played[3]{}, won[3]{}; }; // per format: completed / won by a human

struct Result {
    int8_t winnerSide = -1;       // 0..sides-1, -1 = draw
    uint8_t end = EndNone;        // EndKO / EndTime / EndDraw
    uint8_t perfect = 0;          // original PURRFECT announcement for the winner (KO only)
    uint8_t drawMask = 0;         // draw: sides tied for the winning result (bit per side); 0 = all
    uint8_t simulated = 0;
};

struct Standing {
    int8_t entrant = -1;
    uint16_t ko = 0, tw = 0, d = 0, p = 0, l = 0, pts = 0, played = 0;
    uint8_t rank = 0;             // shared rank (1-based); the champion is ranked 1 alone
};

inline uint32_t Random(uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s ? s : (s = 0x9E3779B9u); }
// Non-linear 32-bit mixing (lowbias32). Xorshift is linear over GF(2), so seeding it
// with seed ^ f(match) made every tournament repeat the same pattern of picks (only
// XOR-shifted); per-match draws are hashed from (seed, match, game, serial) instead.
inline uint32_t Mix32(uint32_t h) { h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16; return h; }
inline uint32_t Hash(uint32_t a, uint32_t b, uint32_t c = 0, uint32_t d = 0) {
    uint32_t h = Mix32(a ^ 0x9E3779B9u); h = Mix32(h ^ b); h = Mix32(h ^ (c * 0x85EBCA6Bu + 0x27D4EB2Fu)); h = Mix32(h ^ (d * 0xC2B2AE35u + 0x165667B1u)); return h;
}

// ------------------------------------------------------------------ palette
// 32 distinct entrant colours, ordered so that the first four are the original
// slot colours (purple, red, yellow, green). The other 28 were chosen by greedy
// farthest-point selection in CIELAB: lightness 30..74 so the gold text (drawn with
// a dark outline) stays readable, at least dE 38 from the dark blue backdrop, and at
// least dE 27 from each other. Names, tags and frames are always shown as well.
inline uint32_t PaletteColor(unsigned i) {
    static const uint32_t c[kPaletteSize] = {
        0xFF4512C5, 0xFF83090A, 0xFFC5AB12, 0xFF12A200, 0xFF00C3FF, 0xFFFF00A5, 0xFF3C5A3C, 0xFFE1A5B4,
        0xFFFF0000, 0xFF9687F0, 0xFF00C396, 0xFF872D69, 0xFFF000FF, 0xFFFF874B, 0xFFFF005A, 0xFFB4B478,
        0xFF875A0F, 0xFFB43CC3, 0xFF5A7800, 0xFF87B4B4, 0xFFFF87D2, 0xFF784B4B, 0xFFD25A69, 0xFF0069FF,
        0xFF0000FF, 0xFF96C300, 0xFF007896, 0xFF9696C3, 0xFF00873C, 0xFFC30F69, 0xFFD28769, 0xFFF09600};
    return c[i % kPaletteSize];
}

// ------------------------------------------------------------------ helpers
inline bool Elimination(const State& t) { return t.set.format == FormatElimination; }
inline bool TeamMode(uint8_t type) { return type == TypeTeam || type == TypeTag; }
inline unsigned SideCount(const Match& m) { return std::min<unsigned>(m.sides, kMaxSides); }
inline bool HumanEntrant(const State& t, int e) {
    if (e < 0 || e >= t.entrants) return false;
    for (unsigned k = 0; k < t.ent[e].members; ++k) { const uint8_t p = t.ent[e].member[k]; if (p < t.participants && t.part[p].human) return true; }
    return false;
}
inline bool HumanMatch(const State& t, int m) {
    if (m < 0 || m >= (int)t.match.size()) return false;
    const auto& x = t.match[m];
    for (unsigned s = 0; s < SideCount(x); ++s) if (HumanEntrant(t, x.side[s])) return true;
    return false;
}
inline unsigned HumanCount(const State& t) { unsigned n = 0; for (unsigned i = 0; i < t.participants; ++i) n += t.part[i].human != 0; return n; }
// PLAYER n numbering follows participant order (not controllers): 1-based, 0 = CPU.
inline unsigned HumanNumber(const State& t, unsigned p) {
    if (p >= t.participants || !t.part[p].human) return 0;
    unsigned n = 0; for (unsigned i = 0; i <= p; ++i) n += t.part[i].human != 0; return n;
}
// CPU duplicate numbering per character (regardless of costume): 0 = unique.
inline unsigned CpuDuplicateNumber(const Participant* part, unsigned count, unsigned p) {
    if (p >= count || part[p].human) return 0;
    unsigned same = 0, before = 0;
    for (unsigned i = 0; i < count; ++i) if (!part[i].human && part[i].character == part[p].character) { ++same; if (i < p) ++before; }
    return same > 1 ? before + 1 : 0;
}
// TEAM A..Z, AA..AF (team index 0-based).
inline std::string TeamLabel(unsigned team) {
    std::string s = "TEAM ";
    if (team < 26) s += (char)('A' + team); else { s += (char)('A' + (team / 26 - 1)); s += (char)('A' + team % 26); }
    return s;
}
// Bracket positions (power of two, 2..32) for n entrants.
inline unsigned BracketSize(unsigned n) { unsigned b = 2; while (b < n && b < 32) b <<= 1; return b; }
// Standard seeding order: position -> seed (1-based) so that seeds 1 and 2 meet last.
inline std::vector<unsigned> SeedOrder(unsigned size) {
    std::vector<unsigned> order{1, 2};
    while (order.size() < size) {
        std::vector<unsigned> next; const unsigned n = (unsigned)order.size() * 2 + 1;
        for (unsigned s : order) { next.push_back(s); next.push_back(n - s); }
        order.swap(next);
    }
    return order;
}

// ------------------------------------------------------------------ construction
// Builds entrants from the roster. Melee: one entrant per participant. Team/Tag:
// participants carry a team index; every used team must have exactly two members.
inline bool BuildEntrants(State& t) {
    t.entrants = 0;
    if (!TeamMode(t.set.type)) {
        for (unsigned i = 0; i < t.participants; ++i) {
            auto& e = t.ent[t.entrants++]; e = Entrant{}; e.member[0] = (uint8_t)i; e.members = 1; e.color = t.part[i].color;
        }
        return t.entrants >= 2;
    }
    std::array<int, kMaxEntrants> slot; slot.fill(-1);
    for (unsigned i = 0; i < t.participants; ++i) {
        const uint8_t team = t.part[i].team; if (team >= kMaxEntrants) return false;
        if (slot[team] < 0) { slot[team] = t.entrants; auto& e = t.ent[t.entrants++]; e = Entrant{}; e.color = t.part[i].color; }
        auto& e = t.ent[slot[team]]; if (e.members >= 2) return false;
        e.member[e.members++] = (uint8_t)i;
    }
    for (unsigned i = 0; i < t.entrants; ++i) if (t.ent[i].members != 2) return false;
    return t.entrants >= 2;
}

// Appends an elimination bracket among `entrants` (seed order: index 0 = seed 1).
// Returns the index of its final. Byes are resolved immediately.
inline int AppendBracket(State& t, const std::vector<int>& seeds, uint8_t kind, uint8_t group) {
    const unsigned n = (unsigned)seeds.size(); if (n < 2) return -1;
    const unsigned size = BracketSize(n); const auto order = SeedOrder(size);
    const int first = (int)t.match.size();
    for (unsigned k = 0; k < size / 2; ++k) {
        Match m; m.kind = kind; m.group = group; m.round = 0;
        const unsigned sa = order[k * 2], sb = order[k * 2 + 1];
        m.side[0] = sa <= n ? (int8_t)seeds[sa - 1] : (int8_t)-1;
        m.side[1] = sb <= n ? (int8_t)seeds[sb - 1] : (int8_t)-1;
        if (m.side[0] < 0 || m.side[1] < 0) { m.state = StateBye; m.winner = m.side[0] >= 0 ? m.side[0] : m.side[1]; }
        t.match.push_back(m);
    }
    int prev = first; unsigned count = size / 2; uint8_t round = 1;
    while (count > 1) {
        const int next = (int)t.match.size();
        for (unsigned k = 0; k < count / 2; ++k) {
            Match m; m.kind = kind; m.group = group; m.round = round; m.feed[0] = (int8_t)(prev + k * 2); m.feed[1] = (int8_t)(prev + k * 2 + 1);
            for (unsigned s = 0; s < 2; ++s) { const auto& f = t.match[m.feed[s]]; if (f.state != StatePending) m.side[s] = f.winner; }
            t.match.push_back(m);
        }
        prev = next; count /= 2; ++round;
    }
    if (kind == KindRegular) t.bracket = (uint8_t)size;
    return (int)t.match.size() - 1;
}

// Seeds: entrants with humans first (participant order), then the rest shuffled.
inline std::vector<int> SeedEntrants(const State& t, uint32_t& rng) {
    std::vector<int> humans, others;
    for (unsigned e = 0; e < t.entrants; ++e) (HumanEntrant(t, (int)e) ? humans : others).push_back((int)e);
    for (size_t i = others.size(); i > 1; --i) std::swap(others[i - 1], others[Random(rng) % i]);
    humans.insert(humans.end(), others.begin(), others.end());
    return humans;
}

inline bool Create(State& t, const Settings& set, const Participant* roster, unsigned count, uint32_t seed) {
    if (count < 2 || count > kMaxParticipants || set.format == FormatNone || set.format > FormatPoints || set.type > TypeTag ||
        set.difficulty > 4 || set.arenaMode > ArenaFixed || set.cpuSelect > CpuSame || set.timeLimit >= kTimeLimits) return false;
    State s; s.set = set; s.seed = seed ? seed : 0x2545F491u; s.participants = (uint8_t)count;
    for (unsigned i = 0; i < count; ++i) {
        s.part[i] = roster[i];
        if (s.part[i].character >= kCharacters || s.part[i].costume >= kCostumes || s.part[i].color >= kPaletteSize) return false;
        s.part[i].name[sizeof s.part[i].name - 1] = 0;
    }
    if (!BuildEntrants(s)) return false;
    if (s.set.format == FormatPoints && s.entrants < 2) return false;
    uint32_t rng = s.seed;
    if (s.set.format == FormatElimination) {
        AppendBracket(s, SeedEntrants(s, rng), KindRegular, 0);
    } else {
        // Circle method: every entrant plays once per round where possible.
        const unsigned n = s.entrants + (s.entrants & 1);
        std::vector<int> ring(n); for (unsigned i = 0; i < n; ++i) ring[i] = i < s.entrants ? (int)i : -1;
        for (unsigned round = 0; round + 1 < n; ++round) {
            for (unsigned i = 0; i < n / 2; ++i) {
                int a = ring[i], b = ring[n - 1 - i]; if (a < 0 || b < 0) continue;
                if (round & 1) std::swap(a, b);
                Match m; m.side[0] = (int8_t)a; m.side[1] = (int8_t)b; m.round = (uint8_t)std::min(round, 255u); s.match.push_back(m);
            }
            const int last = ring[n - 1]; for (unsigned i = n - 1; i > 1; --i) ring[i] = ring[i - 1]; ring[1] = last;
        }
    }
    s.regular = (uint16_t)s.match.size();
    t = std::move(s);
    return true;
}

// ------------------------------------------------------------------ standings
inline std::vector<Standing> Standings(const State& t) {
    std::vector<Standing> s(t.entrants);
    for (unsigned i = 0; i < t.entrants; ++i) s[i].entrant = (int8_t)i;
    for (unsigned m = 0; m < t.regular && m < t.match.size(); ++m) {
        const auto& x = t.match[m];
        if (x.state != StateDone || x.kind != KindRegular) continue;
        for (unsigned k = 0; k < SideCount(x); ++k) {
            const int e = x.side[k]; if (e < 0 || e >= t.entrants) continue; auto& r = s[e]; ++r.played;
            if (x.end == EndDraw || x.winner < 0) {
                const bool tied = !x.drawMask || (x.drawMask >> k & 1);
                if (tied) { ++r.d; r.pts += 1; } else ++r.l;
            } else if (x.winner == e) {
                if (x.end == EndKO) { ++r.ko; r.pts += 3; if (x.perfect) { ++r.p; r.pts += 1; } }
                else { ++r.tw; r.pts += 2; }
            } else ++r.l;
        }
    }
    std::stable_sort(s.begin(), s.end(), [&](const Standing& a, const Standing& b) {
        if (a.pts != b.pts) return a.pts > b.pts;
        if (a.p != b.p) return a.p > b.p;
        if (a.ko != b.ko) return a.ko > b.ko;
        return a.entrant < b.entrant; });
    // The playoff champion leads; everyone else shares ranks on equal PTS and P.
    if (t.complete && t.champion >= 0) {
        auto it = std::find_if(s.begin(), s.end(), [&](const Standing& r) { return r.entrant == t.champion; });
        if (it != s.end()) { Standing c = *it; s.erase(it); s.insert(s.begin(), c); }
    }
    for (size_t i = 0; i < s.size(); ++i) {
        if (i == 0) { s[i].rank = 1; continue; }
        const bool championRow = t.complete && t.champion >= 0 && i == 1 && s[0].entrant == t.champion;
        if (!championRow && s[i].pts == s[i - 1].pts && s[i].p == s[i - 1].p) s[i].rank = s[i - 1].rank;
        else s[i].rank = (uint8_t)(i + 1);
    }
    return s;
}

// ------------------------------------------------------------------ progression
inline int NextMatch(const State& t) {
    if (t.complete) return -1;
    int best = -1;
    for (unsigned m = 0; m < t.match.size(); ++m) {
        const auto& x = t.match[m];
        if (x.state != StatePending) continue;
        bool ready = true; for (unsigned s = 0; s < SideCount(x); ++s) if (x.side[s] < 0) ready = false;
        if (!ready) continue;
        if (best < 0) { best = (int)m; continue; }
        const auto& b = t.match[best];
        // Regular before playoff; earlier playoff generations first; then round, then index.
        if (x.kind != b.kind) { if (x.kind < b.kind) best = (int)m; continue; }
        if (x.group != b.group) { if (x.group < b.group) best = (int)m; continue; }
        if (x.round < b.round) best = (int)m;
    }
    return best;
}
inline unsigned PlayedCount(const State& t) {
    unsigned n = 0; for (unsigned m = 0; m < t.regular && m < t.match.size(); ++m) n += t.match[m].state == StateDone; return n;
}
inline unsigned PlayableCount(const State& t) {
    unsigned n = 0; for (unsigned m = 0; m < t.regular && m < t.match.size(); ++m) n += t.match[m].state != StateBye; return n;
}
// Infinite time for every tiebreak game: series games and all playoff matches.
inline bool UnlimitedTime(const State& t, int m) {
    if (m < 0 || m >= (int)t.match.size()) return false;
    return t.match[m].series || t.match[m].kind == KindPlayoff;
}

inline void Advance(State& t, int m) {
    const auto& x = t.match[m];
    for (auto& y : t.match) for (unsigned s = 0; s < 2; ++s) if (y.feed[s] == m) y.side[s] = x.winner;
    // Resolve byes created further up (a bye feeding into a later bye never occurs
    // with standard seeding, but keep the tree consistent anyway).
    for (unsigned k = 0; k < t.match.size(); ++k) {
        auto& y = t.match[k];
        if (y.state != StatePending || y.feed[0] < 0) continue;
        const auto& fa = t.match[y.feed[0]]; const auto& fb = t.match[y.feed[1]];
        if (fa.state == StateBye && fa.winner < 0 && fb.state != StatePending) { y.state = StateBye; y.winner = fb.winner; }
        if (fb.state == StateBye && fb.winner < 0 && fa.state != StatePending) { y.state = StateBye; y.winner = fa.winner; }
    }
}

// Tied-for-first entrants after the regular league (PTS, then P).
inline std::vector<int> LeagueLeaders(const State& t) {
    const auto s = Standings(t); std::vector<int> top;
    if (s.empty()) return top;
    for (const auto& r : s) if (r.pts == s[0].pts && r.p == s[0].p) top.push_back(r.entrant);
    return top;
}

// `tied` arrives in standings order (PTS, P, KO, entrant index): that order seeds a
// mini elimination, so byes (when the count is not a power of two) go to the best
// placed entrants and the top two seeds can only meet in the playoff final.
inline void StartPlayoff(State& t, std::vector<int> tied) {
    ++t.playoffGroup;
    const bool ffa = tied.size() <= kMaxSides && (t.set.type == TypeMelee || tied.size() == 2);
    if (ffa) {
        Match m; m.kind = KindPlayoff; m.group = t.playoffGroup; m.sides = (uint8_t)tied.size();
        for (size_t i = 0; i < tied.size(); ++i) m.side[i] = (int8_t)tied[i];
        t.match.push_back(m); t.playoff = PlayoffFfa;
    } else {
        AppendBracket(t, tied, KindPlayoff, t.playoffGroup); t.playoff = PlayoffBracket;
    }
}

inline void FinishIfLeagueDone(State& t) {
    if (t.set.format != FormatPoints || t.complete) return;
    for (unsigned m = 0; m < t.match.size(); ++m) if (t.match[m].state == StatePending) return;
    if (t.playoff == PlayoffNone) {
        const auto top = LeagueLeaders(t);
        if (top.size() == 1) { t.champion = (int8_t)top[0]; t.complete = 1; return; }
        StartPlayoff(t, top);
    }
}

// Commits the result of match m exactly once. `serial` must equal t.results (the
// number of results committed so far); a stale or repeated commit is rejected.
inline bool Commit(State& t, int m, const Result& r, uint32_t serial) {
    if (t.complete || m < 0 || m >= (int)t.match.size() || serial != t.results) return false;
    auto& x = t.match[m];
    if (x.state != StatePending) return false;
    const unsigned sides = SideCount(x);
    for (unsigned s = 0; s < sides; ++s) if (x.side[s] < 0) return false;
    if (r.winnerSide >= (int)sides || r.end > EndDraw) return false;
    const bool draw = r.winnerSide < 0;
    ++t.results;
    const bool knockout = x.kind == KindRegular ? Elimination(t) : (t.playoff == PlayoffBracket && x.group == t.playoffGroup);
    if (draw) {
        if (knockout) {
            // Initial draw: start a first-to-two series. Later draws only add games.
            if (!x.series) { x.series = 1; x.winsA = x.winsB = 0; x.games = 0; }
            else if (x.games < 255) ++x.games;
            return true;
        }
        if (x.kind == KindPlayoff) {
            // Free-for-all playoff draw: replay among the entrants still tied.
            x.state = StateDone; x.end = EndDraw; x.drawMask = r.drawMask; x.simulated = r.simulated;
            std::vector<int> tied; for (unsigned s = 0; s < sides; ++s) if (!r.drawMask || (r.drawMask >> s & 1)) tied.push_back(x.side[s]);
            if (tied.size() < 2) { tied.clear(); for (unsigned s = 0; s < sides; ++s) tied.push_back(x.side[s]); }
            StartPlayoff(t, tied);
            return true;
        }
        x.state = StateDone; x.end = EndDraw; x.winner = -1; x.drawMask = (uint8_t)(r.drawMask ? r.drawMask : (1u << sides) - 1u); x.simulated = r.simulated;
        FinishIfLeagueDone(t);
        return true;
    }
    const int winner = x.side[r.winnerSide];
    if (x.series) {
        if (x.games < 255) ++x.games;
        if (r.winnerSide == 0) ++x.winsA; else ++x.winsB;
        if (x.winsA < 2 && x.winsB < 2) return true;   // series continues
    }
    x.state = StateDone; x.winner = (int8_t)winner; x.end = r.end == EndTime ? EndTime : EndKO;
    x.perfect = (x.end == EndKO && r.perfect) ? 1 : 0; x.simulated = r.simulated;
    if (knockout) {
        Advance(t, m);
        // The bracket's final decides the champion (regular) or ends the playoff.
        bool open = false; for (const auto& y : t.match) if (y.state == StatePending && y.group == x.group && y.kind == x.kind) open = true;
        if (!open) { t.champion = (int8_t)winner; t.complete = 1; if (x.kind == KindPlayoff) t.playoff = PlayoffDone; }
        return true;
    }
    if (x.kind == KindPlayoff) { t.champion = (int8_t)winner; t.complete = 1; t.playoff = PlayoffDone; return true; }
    FinishIfLeagueDone(t);
    return true;
}

// Deterministic simulated result for CPU-vs-CPU matches (decisive in knockouts).
inline Result SimulateResult(const State& t, int m) {
    Result r; r.simulated = 1;
    if (m < 0 || m >= (int)t.match.size()) return r;
    const auto& x = t.match[m];
    uint32_t s = Hash(t.seed, 0x51A1u + (uint32_t)m, x.games, t.results); if (!s) s = 1;
    const bool knockout = x.kind == KindRegular ? Elimination(t) : x.kind == KindPlayoff;
    if (!knockout && Random(s) % 100 < 8) { r.winnerSide = -1; r.end = EndDraw; return r; }
    r.winnerSide = (int8_t)(Random(s) % SideCount(x));
    r.end = Random(s) % 100 < 70 ? EndKO : EndTime;
    r.perfect = r.end == EndKO && Random(s) % 100 < 12;
    return r;
}

// allowed: bit i = arena i selectable. Picks and records the arena for match m.
// Random: uniform over the allowed arenas except `avoid` (the previous match's arena)
// when there is a choice, so the same arena is never picked twice in a row.
inline uint8_t ChooseArena(State& t, int m, uint32_t allowed, uint8_t avoid = kNone) {
    if (m < 0 || m >= (int)t.match.size()) return kNone;
    allowed &= (1u << kArenas) - 1; if (!allowed) return kNone;
    if (t.set.arenaMode == ArenaFixed && (allowed >> t.set.arenaFixed & 1)) return t.match[m].arena = t.set.arenaFixed;
    if (t.set.arenaMode != ArenaRotate && avoid < kArenas && (allowed & ~(1u << avoid))) allowed &= ~(1u << avoid);
    unsigned count = 0; for (unsigned i = 0; i < kArenas; ++i) count += allowed >> i & 1;
    unsigned pick;
    if (t.set.arenaMode == ArenaRotate) pick = t.arenaCursor++ % count;
    else pick = Hash(t.seed, 0xA7E4u + (uint32_t)m, t.match[m].games, t.results) % count;
    for (unsigned i = 0; i < kArenas; ++i) if (allowed >> i & 1) { if (!pick) return t.match[m].arena = (uint8_t)i; --pick; }
    return kNone;
}

// ------------------------------------------------------------------ persistence
// "TOR2": magic, version, payload, FNV-1a. Variable length (league up to 496 matches).
constexpr uint8_t kSaveVersion = 2;
constexpr size_t kParticipantBytes = 6 + 16, kMatchBytes = 22;
inline uint32_t Hash(const uint8_t* p, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 16777619u; } return h; }
inline void Put16(std::vector<uint8_t>& o, uint32_t v) { o.push_back((uint8_t)v); o.push_back((uint8_t)(v >> 8)); }
inline void Put32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 0; i < 4; ++i) o.push_back((uint8_t)(v >> (i * 8))); }

inline std::vector<uint8_t> Serialize(const State& t, const Book& b) {
    std::vector<uint8_t> o; o.reserve(64 + t.participants * kParticipantBytes + t.match.size() * kMatchBytes);
    o.insert(o.end(), {'T', 'O', 'R', '2'}); o.push_back(kSaveVersion); o.push_back(0);
    const Settings& s = t.set;
    for (uint8_t v : {s.format, s.type, s.difficulty, s.cpuSelect, s.sameCharacter, s.sameSkinsRandom, s.arenaMode, s.arenaFixed, s.cpuWatch, s.timeLimit}) o.push_back(v);
    for (uint8_t v : {t.participants, t.entrants, t.bracket, t.complete, t.playoff, t.playoffGroup, (uint8_t)t.champion, t.arenaCursor}) o.push_back(v);
    Put32(o, t.seed); Put32(o, t.results); Put16(o, t.regular); Put16(o, (uint32_t)t.match.size());
    for (unsigned i = 0; i < t.participants; ++i) {
        const auto& p = t.part[i];
        for (uint8_t v : {p.character, p.costume, p.human, p.color, p.team, (uint8_t)0}) o.push_back(v);
        o.insert(o.end(), p.name, p.name + 16);
    }
    for (unsigned i = 0; i < t.entrants; ++i) { const auto& e = t.ent[i]; for (uint8_t v : {e.member[0], e.member[1], e.members, e.color}) o.push_back(v); }
    for (const auto& m : t.match) {
        for (int8_t v : m.side) o.push_back((uint8_t)v);
        for (uint8_t v : {m.sides, (uint8_t)m.feed[0], (uint8_t)m.feed[1], m.round, m.kind, m.state, (uint8_t)m.winner, m.end, m.perfect,
                          m.simulated, m.drawMask, m.arena, m.series, m.winsA, m.winsB, m.games, m.group, (uint8_t)0}) o.push_back(v);
    }
    for (unsigned f = 1; f < 3; ++f) Put16(o, b.played[f]);
    for (unsigned f = 1; f < 3; ++f) Put16(o, b.won[f]);
    Put32(o, Hash(o.data(), o.size()));
    return o;
}

// Validates every field; returns false (state untouched) for anything inconsistent.
inline bool Parse(const uint8_t* in, size_t size, State& out, Book& book) {
    if (size < 6 + 10 + 8 + 12 + 8 + 4 || std::memcmp(in, "TOR2", 4) || in[4] != kSaveVersion || in[5] != 0) return false;
    uint32_t h; std::memcpy(&h, in + size - 4, 4); if (h != Hash(in, size - 4)) return false;
    const uint8_t* p = in + 6; const uint8_t* end = in + size - 4;
    auto need = [&](size_t n) { return (size_t)(end - p) >= n; };
    auto rd16 = [&]() { uint32_t v = p[0] | p[1] << 8; p += 2; return v; };
    auto rd32 = [&]() { uint32_t v = p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; p += 4; return v; };
    State t; Book b;
    if (!need(10 + 8 + 12)) return false;
    Settings& s = t.set; s.format = p[0]; s.type = p[1]; s.difficulty = p[2]; s.cpuSelect = p[3]; s.sameCharacter = p[4];
    s.sameSkinsRandom = p[5]; s.arenaMode = p[6]; s.arenaFixed = p[7]; s.cpuWatch = p[8] ? 1 : 0; s.timeLimit = p[9]; p += 10;
    t.participants = p[0]; t.entrants = p[1]; t.bracket = p[2]; t.complete = p[3] ? 1 : 0; t.playoff = p[4]; t.playoffGroup = p[5];
    t.champion = (int8_t)p[6]; t.arenaCursor = p[7]; p += 8;
    t.seed = rd32(); t.results = rd32(); t.regular = (uint16_t)rd16(); const unsigned matches = rd16();
    if (t.participants > kMaxParticipants || t.entrants > kMaxEntrants || matches > 1024 || t.regular > matches) return false;
    if (!need((size_t)t.participants * kParticipantBytes + t.entrants * 4u + (size_t)matches * kMatchBytes + 8)) return false;
    for (unsigned i = 0; i < t.participants; ++i) {
        auto& q = t.part[i]; q.character = p[0]; q.costume = p[1]; q.human = p[2] ? 1 : 0; q.color = p[3]; q.team = p[4]; p += 6;
        std::memcpy(q.name, p, 16); q.name[15] = 0; p += 16;
    }
    for (unsigned i = 0; i < t.entrants; ++i) { auto& e = t.ent[i]; e.member[0] = p[0]; e.member[1] = p[1]; e.members = p[2]; e.color = p[3]; p += 4; }
    t.match.resize(matches);
    for (auto& m : t.match) {
        for (auto& v : m.side) v = (int8_t)*p++;
        m.sides = p[0]; m.feed[0] = (int8_t)p[1]; m.feed[1] = (int8_t)p[2]; m.round = p[3]; m.kind = p[4]; m.state = p[5]; m.winner = (int8_t)p[6];
        m.end = p[7]; m.perfect = p[8] ? 1 : 0; m.simulated = p[9] ? 1 : 0; m.drawMask = p[10]; m.arena = p[11]; m.series = p[12] ? 1 : 0;
        m.winsA = p[13]; m.winsB = p[14]; m.games = p[15]; m.group = p[16]; p += 18;
    }
    b.played[1] = (uint16_t)rd16(); b.played[2] = (uint16_t)rd16(); b.won[1] = (uint16_t)rd16(); b.won[2] = (uint16_t)rd16();
    if (p != end) return false;
    // Validation (an empty slot may still carry the record book).
    if (s.format != FormatNone) {
        if (s.format > FormatPoints || s.type > TypeTag || s.difficulty > 4 || s.cpuSelect > CpuSame || s.arenaMode > ArenaFixed ||
            s.arenaFixed >= kArenas || s.sameCharacter >= kCharacters || s.timeLimit >= kTimeLimits || t.participants < 2 || t.entrants < 2 || t.playoff > PlayoffDone)
            return false;
        for (unsigned i = 0; i < t.participants; ++i) {
            const auto& q = t.part[i];
            if (q.character >= kCharacters || q.costume >= kCostumes || q.color >= kPaletteSize || (TeamMode(s.type) && q.team >= kMaxEntrants)) return false;
        }
        std::array<uint8_t, kMaxParticipants> used{};
        for (unsigned i = 0; i < t.entrants; ++i) {
            const auto& e = t.ent[i];
            if (e.members < 1 || e.members > 2 || e.members != (TeamMode(s.type) ? 2u : 1u) || e.color >= kPaletteSize) return false;
            for (unsigned k = 0; k < e.members; ++k) { if (e.member[k] >= t.participants || used[e.member[k]]++) return false; }
        }
        for (unsigned i = 0; i < t.match.size(); ++i) {
            const auto& m = t.match[i];
            if (m.sides < 2 || m.sides > kMaxSides || m.kind > KindPlayoff || m.state > StateBye || m.end > EndDraw || (m.arena != kNone && m.arena >= kArenas)) return false;
            if (m.feed[0] >= (int)i || m.feed[1] >= (int)i || m.feed[0] < -1 || m.feed[1] < -1) return false;
            for (unsigned k = 0; k < kMaxSides; ++k) if (m.side[k] < -1 || m.side[k] >= (int)t.entrants || (k >= m.sides && m.side[k] != -1)) return false;
            if (m.winner < -1 || m.winner >= (int)t.entrants) return false;
            if (m.state == StateDone && m.end != EndDraw) {
                bool found = false; for (unsigned k = 0; k < m.sides; ++k) if (m.side[k] == m.winner) found = true;
                if (!found || m.winner < 0) return false;
            }
            if (m.series && (m.winsA > 2 || m.winsB > 2)) return false;
            if ((i < t.regular) != (m.kind == KindRegular)) return false;
        }
        if (t.champion < -1 || t.champion >= (int)t.entrants || (t.complete && t.champion < 0)) return false;
    } else t = State{};
    out = std::move(t); book = b; return true;
}

// v0.90 (TOR1) tournaments resume as v2 tournaments: 1v1 Melee, default costumes,
// slot colours in entrant order. A v0.90 win had no KO/time detail: it becomes a
// KO win (3 points, the same as v0.90's 3 points), a draw stays a draw.
inline bool ConvertV1(const tj::platform::TourState& v, const tj::platform::TourBook& vb, State& out, Book& book) {
    State t; book = Book{}; for (unsigned f = 0; f < 3; ++f) { book.played[f] = vb.played[f]; book.won[f] = vb.won[f]; }
    if (v.format == tj::platform::TourNone) { out = State{}; return true; }
    t.set.format = v.format == tj::platform::TourElimination ? FormatElimination : FormatPoints;
    t.set.type = TypeMelee; t.set.difficulty = std::min<uint8_t>(v.difficulty, 4);
    t.set.arenaMode = v.arenaMode; t.set.arenaFixed = v.arenaFixed < kArenas ? v.arenaFixed : 4; t.set.cpuWatch = v.cpuWatch;
    t.set.timeLimit = 2; // v0.90 matches used the original option, typically 90 s
    t.seed = v.seed ? v.seed : 1; t.arenaCursor = v.arenaCursor; t.participants = v.entrants;
    if (v.entrants < 2 || v.entrants > tj::platform::kTourMaxEntrants) return false;
    for (unsigned i = 0; i < v.entrants; ++i) {
        auto& p = t.part[i]; p.character = v.entrant[i].character < kCharacters ? v.entrant[i].character : 0;
        p.human = v.entrant[i].player ? 1 : 0; p.color = (uint8_t)i; p.costume = 0;
    }
    if (!BuildEntrants(t)) return false;
    for (unsigned i = 0; i < v.matchCount; ++i) {
        const auto& x = v.match[i]; Match m;
        m.side[0] = x.a; m.side[1] = x.b; m.feed[0] = x.feedA; m.feed[1] = x.feedB; m.round = x.round; m.arena = x.arena;
        if (x.outcome == tj::platform::TourDraw) { m.state = StateDone; m.end = EndDraw; m.drawMask = 3; ++t.results; }
        else if (x.outcome == tj::platform::TourPlayed || x.outcome == tj::platform::TourSimulated) {
            m.state = StateDone; m.winner = x.winner; m.end = EndKO; m.simulated = x.outcome == tj::platform::TourSimulated; ++t.results;
        }
        t.match.push_back(m);
    }
    t.regular = (uint16_t)t.match.size();
    if (t.set.format == FormatElimination) t.bracket = v.entrants;
    t.complete = v.complete; t.champion = v.champion;
    if (t.set.format == FormatPoints && !t.complete) FinishIfLeagueDone(t);
    out = std::move(t); return true;
}

} // namespace tj::platform::tour
