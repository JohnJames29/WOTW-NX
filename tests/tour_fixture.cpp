// Writes v0.91 tournament.dat fixtures (TOR2) for harness resume scenarios.
#include "runtime/platform/tournament2.h"
#include <cstdio>
#include <string>
using namespace tj::platform;
static tour::Result win(int side, uint8_t end = tour::EndKO) { tour::Result r; r.winnerSide = (int8_t)side; r.end = end; return r; }
static tour::Result draw() { tour::Result r; r.winnerSide = -1; r.end = tour::EndDraw; return r; }
static bool commit(tour::State& t, int m, const tour::Result& r) { return tour::Commit(t, m, r, t.results); }
static void put(const tour::State& t, const char* path) {
    tour::Book b; auto bytes = tour::Serialize(t, b); FILE* f = std::fopen(path, "wb"); std::fwrite(bytes.data(), 1, bytes.size(), f); std::fclose(f);
    std::printf("%s: format=%u type=%u participants=%u matches=%zu playoff=%u next=%d bytes=%zu\n", path, t.set.format, t.set.type, t.participants, t.match.size(), t.playoff, tour::NextMatch(t), bytes.size());
}
int main(int argc, char** argv) {
    const std::string which = argc > 1 ? argv[1] : "", out = argc > 2 ? argv[2] : "tournament.dat";
    tour::Settings s; s.difficulty = 1; s.timeLimit = 2;
    if (which == "ffa") { // league tie of three (incl. the human) -> 3-way free-for-all playoff
        s.format = tour::FormatPoints; tour::Participant r[4];
        for (int i = 0; i < 4; ++i) { r[i].character = (uint8_t)(i * 3 % 11); r[i].human = i == 0; r[i].color = (uint8_t)i; }
        tour::State t; tour::Create(t, s, r, 4, 99);
        int m; while ((m = tour::NextMatch(t)) >= 0 && t.playoff == tour::PlayoffNone) {
            const auto& x = t.match[m]; const int a = x.side[0], b = x.side[1];
            if (a == 3) commit(t, m, win(1)); else if (b == 3) commit(t, m, win(0)); else commit(t, m, draw());
        }
        put(t, out.c_str()); return 0;
    }
    if (which == "teamplayoff") { // team league, three teams tied -> mini elimination (2v2 cannot be a 3-way FFA)
        s.format = tour::FormatPoints; s.type = tour::TypeTeam; tour::Participant r[8];
        for (int i = 0; i < 8; ++i) { r[i].character = (uint8_t)(i * 5 % 11); r[i].human = i < 2; r[i].team = (uint8_t)(i / 2); r[i].color = (uint8_t)(i / 2); }
        tour::State t; tour::Create(t, s, r, 8, 7);
        int m; while ((m = tour::NextMatch(t)) >= 0 && t.playoff == tour::PlayoffNone) {
            const auto& x = t.match[m]; const int a = x.side[0], b = x.side[1];
            if (a == 3) commit(t, m, win(1)); else if (b == 3) commit(t, m, win(0)); else commit(t, m, draw());
        }
        put(t, out.c_str()); return 0;
    }
    if (which == "elim32") { // 32 fighters, 2 humans; CPU matches simulated up to the first human match
        s.format = tour::FormatElimination; tour::Participant r[32];
        for (int i = 0; i < 32; ++i) { r[i].character = (uint8_t)(i * 7 % 11); r[i].human = i < 2; r[i].color = (uint8_t)i; }
        tour::State t; tour::Create(t, s, r, 32, 1234);
        int m; while ((m = tour::NextMatch(t)) >= 0 && !tour::HumanMatch(t, m)) commit(t, m, tour::SimulateResult(t, m));
        put(t, out.c_str()); return 0;
    }
    if (which == "hotseat") { // two humans meet in the final (needs two controllers)
        s.format = tour::FormatElimination; tour::Participant r[4];
        for (int i = 0; i < 4; ++i) { r[i].character = (uint8_t)(i * 4 % 11); r[i].human = i < 2; r[i].color = (uint8_t)i; }
        tour::State t; tour::Create(t, s, r, 4, 5);
        int m; while ((m = tour::NextMatch(t)) >= 0 && !(tour::HumanEntrant(t, t.match[m].side[0]) && tour::HumanEntrant(t, t.match[m].side[1])))
            commit(t, m, win(tour::HumanEntrant(t, t.match[m].side[0]) ? 0 : 1));
        put(t, out.c_str()); return 0;
    }
    std::fprintf(stderr, "usage: tour_fixture ffa|teamplayoff|elim32 out\n"); return 2;
}
