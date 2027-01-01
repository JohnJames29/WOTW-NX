// SPDX-License-Identifier: BSD-3-Clause
// NX Controller Integration (nxci): physical Nintendo Switch buttons and original-controller buttons.
//
// Platform independent. The Switch button bits deliberately equal libnx's HidNpadButton values, so the Switch
// backend passes padGetButtons() through without conversion (switch/controller_manager.cpp static_asserts this).
#pragma once

#include <cstdint>

namespace nxci {

// Physical Switch buttons (bit values == HidNpadButton_*).
enum SwitchButton : uint64_t {
  kSwA = 1ull << 0,
  kSwB = 1ull << 1,
  kSwX = 1ull << 2,
  kSwY = 1ull << 3,
  kSwStickL = 1ull << 4,
  kSwStickR = 1ull << 5,
  kSwL = 1ull << 6,
  kSwR = 1ull << 7,
  kSwZL = 1ull << 8,
  kSwZR = 1ull << 9,
  kSwPlus = 1ull << 10,
  kSwMinus = 1ull << 11,
  kSwLeft = 1ull << 12,
  kSwUp = 1ull << 13,
  kSwRight = 1ull << 14,
  kSwDown = 1ull << 15,
  kSwLeftSL = 1ull << 24,
  kSwLeftSR = 1ull << 25,
  kSwRightSL = 1ull << 26,
  kSwRightSR = 1ull << 27,
};

constexpr uint64_t kSwFace = kSwA | kSwB | kSwX | kSwY;
constexpr uint64_t kSwShoulders = kSwL | kSwR | kSwZL | kSwZR;
constexpr uint64_t kSwDpad = kSwLeft | kSwUp | kSwRight | kSwDown;
constexpr uint64_t kSwAnySL = kSwLeftSL | kSwRightSL;
constexpr uint64_t kSwAnySR = kSwLeftSR | kSwRightSR;

// The original game's controller buttons, named by ROLE/POSITION, not by printed letter. One enum serves Xbox 360,
// Xbox, PlayStation and GameCube-style originals: an Xbox 360 "A" and a PlayStation "Cross" are both kFaceBottom.
enum class OrigButton : uint8_t {
  kFaceBottom,  // Xbox A, PlayStation Cross
  kFaceRight,   // Xbox B, PlayStation Circle
  kFaceLeft,    // Xbox X, PlayStation Square
  kFaceTop,     // Xbox Y, PlayStation Triangle
  kShoulderL,   // LB / L1 (original Xbox: White, see kXboxWhite)
  kShoulderR,   // RB / R1 (original Xbox: Black, see kXboxBlack)
  kTriggerL,    // LT / L2
  kTriggerR,    // RT / R2
  kStart,       // Start / Options
  kBack,        // Back / Select / Share
  kStickClickL, // LS / L3
  kStickClickR, // RS / R3
  kDpadUp,
  kDpadDown,
  kDpadLeft,
  kDpadRight,
  kCount
};
constexpr int kOrigButtonCount = static_cast<int>(OrigButton::kCount);

// Original Xbox (Duke / Controller S) has no LB/RB. Its White and Black buttons take those two roles, as Xbox 360
// backward compatibility and common emulator defaults map them (White -> LB, Black -> RB). They are aliases, not new
// enum values, so every table keeps 16 entries and Xbox 360 callers are unaffected. White/Black (like the original
// Xbox's A/B/X/Y and triggers) are pressure-sensitive; Switch buttons are digital: 0xFF when held, 0 otherwise.
constexpr OrigButton kXboxWhite = OrigButton::kShoulderL;
constexpr OrigButton kXboxBlack = OrigButton::kShoulderR;

enum class OrigPlatform : uint8_t { kXbox360, kXbox, kPlayStation, kGeneric };

// The original platform's printed label (for tooling, logs and the "original style" prompt family).
constexpr const char* OrigLabel(OrigPlatform p, OrigButton b) {
  const bool ps = p == OrigPlatform::kPlayStation;
  const bool xbox1 = p == OrigPlatform::kXbox;  // original Xbox: White/Black instead of LB/RB
  switch (b) {
    case OrigButton::kFaceBottom: return ps ? "Cross" : "A";
    case OrigButton::kFaceRight: return ps ? "Circle" : "B";
    case OrigButton::kFaceLeft: return ps ? "Square" : "X";
    case OrigButton::kFaceTop: return ps ? "Triangle" : "Y";
    case OrigButton::kShoulderL: return ps ? "L1" : xbox1 ? "White" : "LB";
    case OrigButton::kShoulderR: return ps ? "R1" : xbox1 ? "Black" : "RB";
    case OrigButton::kTriggerL: return ps ? "L2" : "LT";
    case OrigButton::kTriggerR: return ps ? "R2" : "RT";
    case OrigButton::kStart: return ps ? "Start" : "Start";
    case OrigButton::kBack: return ps ? "Select" : "Back";
    case OrigButton::kStickClickL: return ps ? "L3" : "LS";
    case OrigButton::kStickClickR: return ps ? "R3" : "RS";
    case OrigButton::kDpadUp: return "D-pad Up";
    case OrigButton::kDpadDown: return "D-pad Down";
    case OrigButton::kDpadLeft: return "D-pad Left";
    case OrigButton::kDpadRight: return "D-pad Right";
    default: return "?";
  }
}

// The Switch's printed label of one physical button bit ("A", "ZL", "+", "L stick press", ...).
constexpr const char* SwitchLabel(uint64_t bit) {
  switch (bit) {
    case kSwA: return "A";
    case kSwB: return "B";
    case kSwX: return "X";
    case kSwY: return "Y";
    case kSwL: return "L";
    case kSwR: return "R";
    case kSwZL: return "ZL";
    case kSwZR: return "ZR";
    case kSwPlus: return "+";
    case kSwMinus: return "-";
    case kSwStickL: return "L stick press";
    case kSwStickR: return "R stick press";
    case kSwUp: return "D-pad Up";
    case kSwDown: return "D-pad Down";
    case kSwLeft: return "D-pad Left";
    case kSwRight: return "D-pad Right";
    case kSwLeftSL: case kSwRightSL: return "SL";
    case kSwLeftSR: case kSwRightSR: return "SR";
    default: return "?";
  }
}

// Lowest set bit of a mask (the "primary" button of a multi-button binding), 0 for none.
constexpr uint64_t LowestBit(uint64_t m) { return m & (~m + 1); }

}  // namespace nxci
