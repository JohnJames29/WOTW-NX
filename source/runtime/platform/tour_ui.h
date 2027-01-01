#pragma once
// v0.91 tournament presentation: one UI atlas composed at run time from the user's
// installed front-end art (portraits, costume icons, fonts, bursts, medals, button
// icons) plus procedurally drawn pieces (tintable panels, gold frames, trophy,
// laurels, red X). Nothing copyrighted is embedded in the executable. Screens are
// produced as MenuQuad lists in a 1280x720 layout space (host_menu.h) so the same
// renderer serves handheld 720p and docked 1080p.
#include "host_menu.h"
#include "menu_motion.h"
#include "prompt_geometry.h"
#include "tournament2.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace tj::platform::tui {

enum Sprite : uint16_t {
    SpWhite, SpPanel, SpFrame, SpShadow, SpGlow, SpCross, SpTrophy, SpLaurel, SpCircle, SpRing, SpArrow,
    SpBurstBlue, SpBurstGold, SpVersus, SpRandom, SpStar, SpInfinity,
    SpButtonA, SpButtonB, SpButtonX, SpButtonY, SpDpad,
    SpMedal1, SpMedal2, SpMedal3,
    SpPortrait0, SpCostume0 = SpPortrait0 + 11, SpFontGold = SpCostume0 + 8, SpFontGrey, SpCount
};
// Costume icon order (original names): COBA COBE COCA COHE CONO COSC COSH COWE.
constexpr unsigned kCostumeIcons = 8, kNoCostumeIcon = 4;

struct Region { float u0 = 0, v0 = 0, u1 = 0, v1 = 0; int w = 0, h = 0; bool ok = false; PromptShape prompt{}; };
struct Glyph { uint8_t code, x0, y0, x1, y1; };

struct Atlas {
    int w = 0, h = 0;
    std::vector<uint32_t> argb;           // w*h, 0xAARRGGBB
    std::array<Region, SpCount> r{};
    std::array<Glyph, 124> glyphs{};
    bool ok = false;
    tj::assets::DecodedTexture Texture() const;
};
// root: game data root ("<root>/GFX/FE/FE.xmf" ...). metrics: the original font's
// 124 five-byte glyph records. Missing optional art degrades to procedural shapes.
bool BuildAtlas(const std::string& root, const uint8_t* metrics, size_t size, Atlas& out);

// Texture slots used by the quads: 1 = original backdrop, 3 = UI atlas.
constexpr unsigned kBackdropSlot = 1, kAtlasSlot = 3;

enum Align : uint8_t { Left = 0, Center = 1, Right = 2 };
constexpr uint32_t kGold = 0xFFFFD457, kGoldBright = 0xFFFFF0A0, kCream = 0xFFFFE9B8, kGrey = 0xFFB8B8C0,
                   kDim = 0xFF9C8E6A, kRed = 0xFFE0302A, kNavy = 0xFF0C1640, kGreen = 0xFF8CF08C;
// EXTREME / UNFAIR in red, as on the main menu's difficulty option (colour code 2:
// 255,36,24 on the game's 128 = 1.0 vertex-colour scale).
constexpr uint32_t kDifficultyRed = 0xFFFF4830;
inline uint32_t DifficultyInk(unsigned level) { return level >= 3 ? kDifficultyRed : 0; }

struct Canvas {
    const Atlas* a = nullptr;
    std::vector<MenuQuad> q;
    float cx0 = 0, cy0 = 0, cx1 = 1280, cy1 = 720;   // clip (layout space)
    float s = 1, ox = 0, oy = 0;                      // view transform for zoomable content
    uint64_t tick = 0;
    explicit Canvas(const Atlas* atlas) : a(atlas) { q.reserve(4096); }
    void Clip(float x0, float y0, float x1, float y1) { cx0 = x0; cy0 = y0; cx1 = x1; cy1 = y1; }
    void NoClip() { cx0 = 0; cy0 = 0; cx1 = 1280; cy1 = 720; }
    void View(float scale, float x, float y) { s = scale; ox = x; oy = y; }
    void NoView() { s = 1; ox = oy = 0; }
    // u/v in [0,1] of the sprite region; u0>u1 mirrors.
    void Sprite(uint16_t sp, float x, float y, float w, float h, uint32_t argb = 0xFFFFFFFF,
                float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1, unsigned slot = kAtlasSlot);
    void Rect(float x, float y, float w, float h, uint32_t argb) { Sprite(SpWhite, x, y, w, h, argb, .25f, .25f, .75f, .75f); }
    // Nine-slice: the sprite's corner is `corner` texels of its region; drawn `border` units wide.
    void Nine(uint16_t sp, float x, float y, float w, float h, float border, uint32_t argb = 0xFFFFFFFF);
    float TextWidth(const std::string& s, float scale) const;
    float Text(const std::string& s, float x, float y, float scale, uint32_t argb = kGold, Align align = Left,
               bool grey = false, bool outline = true);
    // Shrinks the scale so the text fits maxWidth; returns the width drawn.
    float TextFit(const std::string& s, float x, float y, float scale, float maxWidth, uint32_t argb = kGold,
                  Align align = Left, bool grey = false, bool outline = true);
    // The original front end's text: the same FONT glyphs at the proportions its menus
    // show them (see kMenuAdvance). y is the top of the letters; k = 1 is a menu row.
    float MenuWidth(const std::string& s, float k) const;
    float MenuText(const std::string& s, float x, float y, float k, uint32_t argb = 0xFFFFFFFF, Align align = Center, bool grey = false);
    float MenuTextFit(const std::string& s, float x, float y, float k, float maxWidth, uint32_t argb = 0xFFFFFFFF, Align align = Center, bool grey = false);
    void Backdrop();
    void Title(const std::string& title, const std::string& subtitle);
    // Framed panel in the original front-end style: shadow, tinted fill, gold frame.
    void Panel(float x, float y, float w, float h, uint32_t fill, bool frame = true, float radius = 10);
    void Focus(float x, float y, float w, float h, float radius = 10); // animated selection glow
    void HLine(float x0, float x1, float y, float t, uint32_t c) { Rect(std::min(x0, x1), y - t * .5f, std::abs(x1 - x0), t, c); }
    void VLine(float x, float y0, float y1, float t, uint32_t c) { Rect(x - t * .5f, std::min(y0, y1), t, std::abs(y1 - y0), c); }
private:
    void Emit(const MenuQuad& m);
};

// ------------------------------------------------------------------ view model
// Everything a screen needs that comes from the original game at run time.
struct Names {
    std::array<std::string, 11> character;   // original character names
    std::array<std::string, 13> arena;       // original arena names
    std::array<std::array<uint8_t, 5>, 11> costumeIcon{}; // icon (0..7) per character/costume id
};
uint32_t ShadeColor(uint32_t argb, float k);           // multiply RGB
uint32_t MixColor(uint32_t a, uint32_t b, float t);    // lerp
uint32_t Desaturate(uint32_t argb, float t);
std::string ParticipantName(const tour::State& t, unsigned p, const Names& n);
std::string ParticipantTag(const tour::State& t, unsigned p);        // "1P".."32P" or "CPU"
std::string EntrantName(const tour::State& t, int e, const Names& n);
std::string EntrantTag(const tour::State& t, int e);
uint32_t EntrantColor(const tour::State& t, int e);

// Hint bar in the original layout: the back / cancel hint in the bottom-left corner,
// the select hint in the bottom-right corner, anything else centred between them.
// SpWhite as the button draws the label alone. centerY: kMenuHintY on the list
// screens (the original position), the default on the bracket / card screens, whose
// content reaches lower.
enum HintSide : uint8_t { HintCenter = 0, HintRight = 1, HintLeft = 2 };
struct Hint { uint16_t button; std::string label; uint8_t side = HintCenter; };
constexpr float kMenuHintY = 644, kBoardHintY = 684;
void Hints(Canvas& c, const std::vector<Hint>& hints, float centerY = kBoardHintY);

// ------------------------------------------------------------------ original menu style
// The original list screens (OPTIONS, FIGHT SETTINGS): a centred title, centred
// LABEL:VALUE rows with the label in the font's own gold and the value in orange, the
// selected row 15 % larger on the blue SPRK burst, a blank row before the buttons
// (CONFIRM), no panels or arrows. Measured from the original screens in 1280x720
// layout units (the game lays out 640x480, stretched to 16:9): each letter 1.36 x
// its glyph cell wide and 0.96 x high with no extra spacing, rows 50.25 apart from
// y 216.7, title 1.36 x a row at y 109, burst ~180 units past the text each side.
constexpr float kMenuAdvance = 1.36f, kMenuHeight = .96f, kMenuPitch = 50.25f, kMenuTop = 216.7f, kMenuSelected = 1.15f;
constexpr uint32_t kMenuLabel = 0xFFFFFFFF, kMenuValue = 0xFFFFC808;
void MenuTitle(Canvas& c, const std::string& title);
// rows from `top`; spacing shrinks (down to 0.7 x) so the last row ends above
// `bottom`; `scale` makes the text smaller (a single button under other content).
// Returns the bottom of the last row.
struct Row;
// motion: the original selection animation (menu_motion.h); null draws it settled.
float DrawMenu(Canvas& c, const std::vector<Row>& rows, int selected, float top = kMenuTop, float bottom = 560, float scale = 1,
               MenuMotion* motion = nullptr);
// A centred line of explanation under a menu (smaller text, the same font).
void MenuNote(Canvas& c, const std::string& text, float y, uint32_t argb = kMenuLabel, float k = .56f);
// v0.93: a menu's description one row under the last row of the last DrawMenu (its
// CONTINUE / START row), further lines below it; kept above the hint bar.
void MenuDescription(Canvas& c, const std::vector<std::string>& lines, const std::vector<uint32_t>& inks = {}, float k = .56f);

// Bracket: regular elimination (group 0) or a league's playoff bracket (group g).
struct BracketOptions {
    uint8_t kind = tour::KindRegular, group = 0;
    int highlight = -1;          // match to highlight as NEXT
    int view = 0;                // 0 = whole bracket; 1.. = zoomed regions
    bool champion = false;       // draw the WINNER panel (only when decided)
};
int BracketViewCount(const tour::State& t, const BracketOptions& o);
std::string BracketViewName(const tour::State& t, const BracketOptions& o);
void DrawBracket(Canvas& c, const tour::State& t, const Names& n, const BracketOptions& o, float top, float bottom);

// League victory screen (cup, champion panel, final points, podium).
void DrawLeagueChampion(Canvas& c, const tour::State& t, const Names& n, float top, float bottom);

struct StandingsOptions { int page = 0; bool champion = false; int highlightEntrant = -1; };
int StandingsPages(const tour::State& t);
void DrawStandings(Canvas& c, const tour::State& t, const Names& n, const StandingsOptions& o, float top, float bottom);

// Generic option rows (label + value), used by setup/settings/menus.
struct Row { std::string label, value, note; bool arrows = false, enabled = true, button = false; uint32_t valueInk = 0; bool gapBefore = false; };
void DrawRows(Canvas& c, const std::vector<Row>& rows, int selected, float top, float width, float height, float gap);

// Roster card for one participant (setup pages).
struct CardField { std::string label, value; bool locked = false; int icon = -1; uint32_t swatch = 0; bool cycle = true; };
void DrawCard(Canvas& c, const tour::State& draft, unsigned p, const Names& n, float x, float y, float w, float h,
              bool focusedCard, int focusField, const std::vector<CardField>& fields);

// Next-match presentation (sides with portraits, controller assignments).
struct MatchIntro { std::string title, arena, rules, series; std::vector<std::string> controller; };
void DrawMatchIntro(Canvas& c, const tour::State& t, int m, const Names& n, const MatchIntro& mi, float top);

} // namespace tj::platform::tui
