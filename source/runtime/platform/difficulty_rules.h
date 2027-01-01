#pragma once
#include "adaptive_ai.h"
#include <array>
#include <cmath>
#include <cstdint>

namespace tj::platform {
enum class Difficulty : uint8_t { Easy, Medium, Hard, Extreme, Unfair };
inline const char* DifficultyName(unsigned n){static const char* names[]={"EASY","MEDIUM","HARD","EXTREME","UNFAIR"};return n<5?names[n]:"MEDIUM";}
inline float HealthScale(Difficulty d,bool cpu,bool cpuMatch){return d==Difficulty::Unfair&&cpuMatch?(cpu?1.25f:.75f):1.f;}
inline float DamageScale(Difficulty d,bool cpu,bool cpuMatch){return HealthScale(d,cpu,cpuMatch);}
}
