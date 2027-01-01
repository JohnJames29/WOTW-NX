#include "runtime/platform/tour_ui.h"
#include <cctype>
#include <cstdlib>
using namespace tj::platform;
static tui::Names names() {
    tui::Names n; const char* c[11] = {"TOM", "JERRY", "SPIKE", "BUTCH", "NIBBLES", "DUCKLING", "TYKE", "EAGLE", "MONSTER JERRY", "ROBOT CAT", "LION"};
    for (int i = 0; i < 11; ++i) n.character[i] = c[i];
    const char* a[13] = {"A FRIDGE TOO FAR", "HAUNTED MOUSE", "SCRAP YARD SCRAPE UP", "THAT SINKING FELINE", "SNOW FIGHT", "LUNCHEONS AND DRAGONS", "PAWS", "TOWERING INFURNO", "FRANKENMOUSE", "UNFURGIVEN", "RAGING MOUSE", "CIAO MEOW", "SOME LIKE IT HOTTER"};
    for (int i = 0; i < 13; ++i) n.arena[i] = a[i];
    return n;
}
static tour::State make(unsigned count, unsigned humans, uint8_t format, uint8_t type, unsigned played, uint32_t seed = 7) {
    std::vector<tour::Participant> r(count);
    for (unsigned i = 0; i < count; ++i) { r[i].character = (i * 7 + 3) % 11; r[i].human = i < humans; r[i].color = i; r[i].team = (uint8_t)(i / 2); r[i].costume = 0; }
    if (type != tour::TypeMelee) for (unsigned i = 0; i < count; ++i) r[i].color = (uint8_t)(i / 2);
    tour::Settings s; s.format = format; s.type = type;
    tour::State t; if (!tour::Create(t, s, r.data(), count, seed)) { std::printf("create failed\n"); std::exit(1); }
    for (unsigned k = 0; k < played; ++k) { const int m = tour::NextMatch(t); if (m < 0) break; tour::Commit(t, m, tour::SimulateResult(t, m), t.results); }
    return t;
}
void PreviewScene(tui::Canvas& c, const std::string& scene) {
    c.Backdrop(); const auto n = names();
    auto hints = [&]() { tui::Hints(c, {{tui::SpButtonB, "FIGHT"}, {tui::SpButtonX, "MENU"}, {tui::SpButtonA, "SAVE AND EXIT", true}}); };
    if (scene.rfind("bracket", 0) == 0) {
        // bracketN[_played][_vV][_champ]
        unsigned size = std::atoi(scene.c_str() + 7); unsigned played = 0; int view = 0; bool champ = false; uint8_t type = tour::TypeMelee;
        if (auto p = scene.find("_p"); p != std::string::npos) played = std::atoi(scene.c_str() + p + 2);
        if (auto p = scene.find("_v"); p != std::string::npos) view = std::atoi(scene.c_str() + p + 2);
        if (scene.find("_champ") != std::string::npos) { champ = true; played = 999; }
        if (scene.find("_team") != std::string::npos) type = tour::TypeTeam;
        auto t = make(size, 2, tour::FormatElimination, type, played);
        c.Title("TOURNAMENT", "ELIMINATION TOURNAMENT");
        tui::BracketOptions o; o.highlight = tour::NextMatch(t); o.view = view; o.champion = champ;
        tui::DrawBracket(c, t, n, o, 104, 640);
        hints();
    } else if (scene.rfind("league", 0) == 0) {
        unsigned size = std::atoi(scene.c_str() + 6); unsigned played = 0; int page = 0;
        if (auto p = scene.find("_p"); p != std::string::npos) played = std::atoi(scene.c_str() + p + 2);
        if (auto p = scene.find("_g"); p != std::string::npos) page = std::atoi(scene.c_str() + p + 2);
        auto t = make(size, 1, tour::FormatPoints, tour::TypeMelee, played);
        c.Title("TOURNAMENT", "LEAGUE TOURNAMENT");
        tui::StandingsOptions o; o.page = page; o.champion = t.complete;
        tui::DrawStandings(c, t, n, o, 104, 600);
        c.TextFit("NEXT: PLAYER 1 VS CPU \x01 TOM 2  -  A FRIDGE TOO FAR", 640, 606, .55f, 1150, tui::kGoldBright, tui::Center);
        hints();
    } else if (scene.rfind("roster", 0) == 0) {
        auto t = make(12, 3, tour::FormatElimination, tour::TypeMelee, 0);
        t.part[3].character = 0; t.part[5].character = 0; t.part[6].character = 0; std::snprintf(t.part[1].name, 16, "JIMMY");
        c.Title("TOURNAMENT", "CHOOSE FIGHTERS");
        c.Text("PAGE 1 OF 3", 1236, 76, .5f, tui::kCream, tui::Right);
        for (unsigned i = 0; i < 4; ++i) {
            std::vector<tui::CardField> f = {{"FIGHTER", n.character[t.part[i].character]}, {"SKIN", "DEFAULT", false, tui::SpCostume0 + 4},
                {"COLOR", std::to_string(t.part[i].color + 1), false, -1, tour::PaletteColor(t.part[i].color)}, {"NAME", t.part[i].name[0] ? "RENAME" : "DEFAULT"}};
            if (i == 3) { f[0].locked = true; f[0].value = "RANDOM"; }
            tui::DrawCard(c, t, i, n, 34 + i * 307.f, 104, 290, 470, i == 1, 1, f);
        }
        tui::DrawMenu(c, {{"START TOURNAMENT", "", "", false, true, true}}, scene.find("start") != std::string::npos ? 0 : -1, 604, 640, .85f);
        c.TextFit("SAME CHARACTER: CPU SKINS CAN BE CHANGED", 44, 598, .4f, 290, tui::kDim, tui::Left);
        tui::Hints(c, {{tui::SpButtonY, "RENAME"}, {tui::SpWhite, "L/R PLAYER"}, {tui::SpButtonA, "BACK", tui::HintLeft}, {tui::SpButtonB, "CHANGE", tui::HintRight}});
    } else if (scene == "rows") {
        c.Title("TOURNAMENT", "TOURNAMENT SETTINGS");
        std::vector<tui::Row> rows = {{"CPU DIFFICULTY", "EXTREME", "", true}, {"TIME LIMIT", "90 SECONDS", "", true}, {"ROUNDS", "3", "", true},
            {"ARENA", "ROTATE", "", true}, {"CPU VS CPU MATCHES", "SIMULATE", "", true}, {"CPU FIGHTERS", "RANDOM", "", true},
            {"CONTINUE", "", "", false, true, true}, {"BACK", "", "", false, true, true}};
        tui::DrawRows(c, rows, 1, 112, 760, 50, 10);
        c.TextFit("TIME LIMIT FOR REGULAR MATCHES. TIEBREAK GAMES HAVE NO TIME LIMIT.", 640, 616, .5f, 1150, tui::kCream, tui::Center);
        tui::Hints(c, {{tui::SpDpad, "CHANGE"}, {tui::SpButtonA, "BACK", true}, {tui::SpButtonB, "SELECT", true}});
    } else if (scene == "fight") { // the original FIGHT SETTINGS screen rebuilt with the menu style (calibration)
        tui::MenuTitle(c, "FIGHT SETTINGS");
        tui::DrawMenu(c, {{"TIME", "90"}, {"ROUNDS", "3"}, {"DIFFICULTY", "MEDIUM"}, {"VIBRATION", "ON"}, {"PLAYER MARKERS", "ON"},
                          {"CONFIRM", "", "", false, true, true}}, 2);
        tui::Hints(c, {{tui::SpButtonA, "CANCEL", tui::HintLeft}, {tui::SpButtonB, "SELECT", tui::HintRight}}, tui::kMenuHintY);
    } else if (scene.rfind("menu", 0) == 0) { // tournament settings in the menu style
        const bool same = scene.find("same") != std::string::npos; const size_t sp = scene.rfind("_s"); const int sel = sp != std::string::npos && sp + 2 < scene.size() && std::isdigit((unsigned char)scene[sp + 2]) ? std::atoi(scene.c_str() + sp + 2) : 0;
        tui::MenuTitle(c, "ELIMINATION TOURNAMENT SETTINGS");
        std::vector<tui::Row> rows = {{"CPU DIFFICULTY", "UNFAIR", "", true, true, false, tui::DifficultyInk(4)}, {"TIME LIMIT", "90 SECONDS", "", true},
            {"ARENA", "HAUNTED MOUSE", "", true}, {"CPU VS CPU MATCHES", "SIMULATE", "", true}, {"CPU FIGHTERS", same ? "SAME CHARACTER" : "RANDOM", "", true}};
        if (same) { rows.push_back({"SAME CHARACTER", "MONSTER JERRY", "", true}); rows.push_back({"CPU SKINS", "RANDOM", "", true}); }
        // v0.93: no CONTINUE / BACK rows; the description where the original has CONFIRM
        tui::DrawMenu(c, rows, sel, tui::kMenuTop, same ? 548 : 560);
        tui::MenuDescription(c, {"RANDOM, ROTATE THROUGH YOUR UNLOCKED ARENAS, OR ONE ARENA."});
        tui::Hints(c, {{tui::SpButtonB, "BACK", tui::HintLeft}, {tui::SpButtonA, "SELECT", tui::HintRight}}, tui::kMenuHintY);
    } else if (scene.rfind("mode", 0) == 0) { // v0.93 tournament mode page
        tui::MenuTitle(c, "TOURNAMENT");
        const int sel = scene.size() > 4 ? std::atoi(scene.c_str() + 4) : 0;
        tui::DrawMenu(c, {{"CLASSIC TOURNAMENT", "", "", false, true, true}, {"ELIMINATION TOURNAMENT", "", "", false, true, true}, {"LEAGUE TOURNAMENT", "", "", false, true, true}}, sel, tui::kMenuTop, 500);
        static const char* line[3] = {"THE ORIGINAL TOURNAMENT: FIRST TO 2, 3, 4, OR 5 WINS.", "WIN EACH MATCH AND ADVANCE THROUGH THE BRACKET TO BECOME CHAMPION.",
                                      "EARN POINTS FROM MATCH RESULTS AND FINISH TOP OF THE STANDINGS."};
        tui::MenuDescription(c, {line[std::min(sel, 2)]});
        tui::Hints(c, {{tui::SpButtonB, "BACK", tui::HintLeft}, {tui::SpButtonA, "SELECT", tui::HintRight}}, tui::kMenuHintY);
    } else if (scene.rfind("intro", 0) == 0) {
        const bool team = scene.find("team") != std::string::npos;
        auto t = make(team ? 8 : 8, 3, tour::FormatElimination, team ? tour::TypeTeam : tour::TypeMelee, 0);
        const int m = tour::NextMatch(t);
        tui::MatchIntro mi; mi.title = "QUARTER-FINAL 1"; mi.arena = "LUNCHEONS AND DRAGONS"; mi.rules = "TIME 90  -  3 ROUNDS  -  CPU EXTREME";
        mi.controller = {"CONTROLLER 1", "CPU"}; if (scene.find("series") != std::string::npos) mi.series = "TIEBREAK SERIES 1 - 0  -  FIRST TO 2 WINS  -  UNLIMITED TIME";
        c.Title("TOURNAMENT", "NEXT MATCH");
        tui::DrawMatchIntro(c, t, m, n, mi, 100);
        tui::Hints(c, {{tui::SpButtonX, "CONTROLLERS"}, {tui::SpButtonA, "BACK", true}, {tui::SpButtonB, "FIGHT", true}});
    }
}
