#pragma once
#include "MaterialDB.h"
#include <algorithm>
#include <cmath>

namespace MaterialImpact {
inline float defaultYieldSpeed(const MaterialDef &m) {
  return m.name == "Glass" || m.name == "Wood" ? 3.f : 0.f;
}
inline float defaultToughness(const MaterialDef &m) {
  return m.name == "Glass"                                     ? 12.f
         : m.name == "Ice"                                     ? 20.f
         : m.name == "Brick"                                   ? 40.f
         : m.name == "Granite"                                 ? 180.f
         : m.name == "Metal" || m.name == "ReinforcedConcrete" ? 900.f
         : m.name == "Rubber" ? 10000.f
                              : 80.f + 200.f * m.cohesion + 100.f * m.pressureResistance;
}
inline float finiteRange(float value, float fallback, float lower, float upper) {
  return std::isfinite(value) && value >= lower && value <= upper ? value : fallback;
}
}
