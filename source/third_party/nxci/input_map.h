// SPDX-License-Identifier: BSD-3-Clause
// nxci: the action -> original button -> physical Switch button chain, and the prompts derived from it.
//
// ONE table answers every question, so prompts cannot drift from input:
//   * input:   which physical Switch buttons press original button O in context C        (MapToOriginal)
//   * prompts: which physical Switch button the player must press for original button O  (PrimarySwitchButton)
//   * docs:    which physical button performs game action "Shoot" under preset P          (ActionTable::Physical)
// Platform independent, no allocation, no I/O.
#pragma once

#include <array>
#include <cstdint>

#include "buttons.h"

namespace nxci {

// Input contexts. Menus follow Nintendo's convention (A confirm, B back); gameplay keeps the original positions.
enum class Context : uint8_t { kMenu = 0, kGameplay = 1, kCustom0 = 2, kCustom1 = 3 };
constexpr int kContextCount = 4;

using OrigMask = uint32_t;  // bit i = OrigButton i
constexpr OrigMask Bit(OrigButton b) { return OrigMask(1) << static_cast<int>(b); }

// Which physical Switch buttons press each original button.
struct BindingTable {
  std::array<uint64_t, kOrigButtonCount> sw{};

  constexpr uint64_t& operator[](OrigButton b) { return sw[static_cast<int>(b)]; }
  constexpr uint64_t operator[](OrigButton b) const { return sw[static_cast<int>(b)]; }

  // Gameplay default: every original button on the Switch button in the SAME PLACE.
  // Xbox A (bottom) -> Switch B (bottom), B (right) -> A, X (left) -> Y, Y (top) -> X; LB/RB/LT/RT -> L/R/ZL/ZR.
  static constexpr BindingTable Positional() {
    BindingTable t{};
    t.sw = {kSwB, kSwA, kSwY, kSwX, kSwL, kSwR, kSwZL, kSwZR, kSwPlus, kSwMinus, kSwStickL, kSwStickR,
            kSwUp, kSwDown, kSwLeft, kSwRight};
    return t;
  }
  // Menu default for Xbox-family originals: by printed letter, so the game's own "A Select / B Back" prompts are already
  // true on Switch and A confirms, B cancels (Street12-NX's menu table).
  static constexpr BindingTable ByXboxLetter() {
    BindingTable t = Positional();
    t[OrigButton::kFaceBottom] = kSwA;
    t[OrigButton::kFaceRight] = kSwB;
    t[OrigButton::kFaceLeft] = kSwX;
    t[OrigButton::kFaceTop] = kSwY;
    return t;
  }
  // Menu default for originals whose confirm/cancel are other positions (PlayStation, Japanese-region games):
  // the confirm button onto Switch A, cancel onto Switch B, the other two face buttons keep their places.
  static constexpr BindingTable ConfirmCancelOnAB(OrigButton confirm, OrigButton cancel) {
    BindingTable t = Positional();
    // Whatever was on A and B moves to the positions confirm/cancel vacate.
    uint64_t vacated_confirm = t[confirm], vacated_cancel = t[cancel];
    for (auto& m : t.sw) {
      if (m == kSwA) m = vacated_confirm;
      else if (m == kSwB) m = vacated_cancel;
    }
    t[confirm] = kSwA;
    t[cancel] = kSwB;
    return t;
  }

  // Original buttons held, from physical Switch buttons held. Runs every frame: 16 AND/OR, no branches on data.
  OrigMask MapToOriginal(uint64_t switch_held) const {
    OrigMask m = 0;
    for (int i = 0; i < kOrigButtonCount; ++i) m |= OrigMask((switch_held & sw[i]) != 0) << i;
    return m;
  }

  // The physical button a prompt for `b` must show (the lowest bit when an override binds several), 0 if unbound.
  uint64_t PrimarySwitchButton(OrigButton b) const { return LowestBit(sw[static_cast<int>(b)]); }

  // True when no physical button presses two original buttons and every original button is reachable.
  bool IsBijective() const {
    uint64_t seen = 0;
    for (uint64_t m : sw) {
      if (m == 0 || (seen & m)) return false;
      seen |= m;
    }
    return true;
  }
};

// One table per context per player, switched safely: a context change takes effect for a player only once none of
// the face buttons that change meaning are held, so a held button never changes meaning under the player's thumb.
template <int Players>
class ContextMapper {
 public:
  ContextMapper() {
    for (auto& per : tables_) {
      per[0] = BindingTable::ByXboxLetter();
      per[1] = BindingTable::Positional();
      per[2] = per[3] = BindingTable::Positional();
    }
    applied_.fill(Context::kMenu);
  }

  void SetTable(int player, Context c, const BindingTable& t) { tables_[player][static_cast<int>(c)] = t; }
  void SetTableAll(Context c, const BindingTable& t) {
    for (int p = 0; p < Players; ++p) SetTable(p, c, t);
  }
  const BindingTable& Table(int player, Context c) const { return tables_[player][static_cast<int>(c)]; }

  void Request(Context c) { requested_ = c; }
  Context Requested() const { return requested_; }
  Context Applied(int player) const { return applied_[player]; }

  // Per player per frame.
  OrigMask Map(int player, uint64_t switch_held) {
    if (applied_[player] != requested_) {
      const uint64_t changing = Differs(Table(player, applied_[player]), Table(player, requested_));
      if ((switch_held & changing) == 0) applied_[player] = requested_;
    }
    return Table(player, applied_[player]).MapToOriginal(switch_held);
  }

 private:
  static uint64_t Differs(const BindingTable& a, const BindingTable& b) {
    uint64_t d = 0;
    for (int i = 0; i < kOrigButtonCount; ++i)
      if (a.sw[i] != b.sw[i]) d |= a.sw[i] | b.sw[i];
    return d;
  }
  std::array<std::array<BindingTable, kContextCount>, Players> tables_{};
  std::array<Context, Players> applied_{};
  Context requested_ = Context::kMenu;
};

// ---------------------------------------------------------------------------------------------------------------------
// Prompts
// ---------------------------------------------------------------------------------------------------------------------

// The player's visual choice (first launch, then Settings). It NEVER changes a BindingTable.
enum class PromptStyle : uint8_t {
  kUnset = 0,     // first launch: ask
  kNintendo = 1,  // Kenney Nintendo Switch glyphs
  kOriginal = 2,  // the original game's glyph art, showing the Switch button's letter
};

constexpr const char* PromptStyleName(PromptStyle s) {
  return s == PromptStyle::kNintendo ? "nintendo" : s == PromptStyle::kOriginal ? "original" : "unset";
}

// Identifier of the glyph to draw for a physical button in a style, e.g. "nintendo/a", "original/zl".
// The game integration maps these keys to its own textures / font codes / atlas cells.
inline const char* GlyphKey(PromptStyle style, uint64_t physical_bit) {
  static constexpr struct { uint64_t bit; const char* n; const char* o; } kKeys[] = {
      {kSwA, "nintendo/a", "original/a"},           {kSwB, "nintendo/b", "original/b"},
      {kSwX, "nintendo/x", "original/x"},           {kSwY, "nintendo/y", "original/y"},
      {kSwL, "nintendo/l", "original/l"},           {kSwR, "nintendo/r", "original/r"},
      {kSwZL, "nintendo/zl", "original/zl"},        {kSwZR, "nintendo/zr", "original/zr"},
      {kSwPlus, "nintendo/plus", "original/plus"},  {kSwMinus, "nintendo/minus", "original/minus"},
      {kSwStickL, "nintendo/stick_l_press", "original/stick_l_press"},
      {kSwStickR, "nintendo/stick_r_press", "original/stick_r_press"},
      {kSwUp, "nintendo/dpad_up", "original/dpad_up"},       {kSwDown, "nintendo/dpad_down", "original/dpad_down"},
      {kSwLeft, "nintendo/dpad_left", "original/dpad_left"}, {kSwRight, "nintendo/dpad_right", "original/dpad_right"},
      {kSwLeftSL, "nintendo/sl", "original/sl"},    {kSwRightSL, "nintendo/sl", "original/sl"},
      {kSwLeftSR, "nintendo/sr", "original/sr"},    {kSwRightSR, "nintendo/sr", "original/sr"},
  };
  for (const auto& k : kKeys)
    if (k.bit == physical_bit) return style == PromptStyle::kOriginal ? k.o : k.n;
  return "missing";
}

// What a prompt for original button `b` shows, given the table of the context the PROMPT describes. That is usually
// the current input context, but a controls diagram or loading card shown from a menu describes gameplay: pass the
// gameplay table there (Street12-NX's "glyph markers").
struct Prompt {
  uint64_t physical = 0;      // the Switch button the player must press
  const char* label = "?";    // its printed label
  const char* glyph = "missing";
};
inline Prompt ResolvePrompt(const BindingTable& described, OrigButton b, PromptStyle style) {
  Prompt p;
  p.physical = described.PrimarySwitchButton(b);
  p.label = SwitchLabel(p.physical);
  p.glyph = GlyphKey(style == PromptStyle::kUnset ? PromptStyle::kNintendo : style, p.physical);
  return p;
}

// ---------------------------------------------------------------------------------------------------------------------
// Game actions and presets: what control screens, loading cards and tutorials describe.
// ---------------------------------------------------------------------------------------------------------------------
struct ActionDef {
  const char* id;     // stable key, e.g. "shoot"
  const char* label;  // display text, e.g. "Shoot"
  Context context;    // where the action happens (gameplay for match actions, menu for menu actions)
};

// presets[p][a]: the original button the ORIGINAL GAME binds action a to under its preset p (as the game's own
// control-preset data says; read it from the game, never guess). The Switch side follows from the BindingTable.
template <int Actions, int Presets>
struct ActionTable {
  std::array<ActionDef, Actions> actions;
  std::array<const char*, Presets> preset_names;
  std::array<std::array<OrigButton, Actions>, Presets> presets;

  uint64_t Physical(int preset, int action, const BindingTable& table_for_context) const {
    return table_for_context.PrimarySwitchButton(presets[preset][action]);
  }
};

}  // namespace nxci
