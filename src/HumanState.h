#pragma once
#include <array>
#include <cstdint>

struct HumanState {
  std::uint32_t assemblyId = 0;
  float blood = 1, pain = 0, oxygen = 1, shock = 0, cold = 0;
  double chemicalEnergyJ = 0, excitationEnergyJ = 0;
  float initialFleshVolume = 0, remainingFleshVolume = 0, elapsedSeconds = 0;
  std::array<float, 13> initialPartVolume{};
};
namespace HumanFlags {
constexpr std::uint32_t Bleeding = 1, Shock = 2, Frozen = 4, Burning = 8, Submerged = 16,
                        Unconscious = 32, Missing = 64, Unsupported = 128;
}
struct HumanPartView {
  std::uint16_t partId = 0;
  bool present = false, connected = false;
  float health = 0, strength = 0, temperatureC = 37, x = 0, y = 0;
  std::uint32_t flags = 0;
};
struct HumanView {
  HumanState state;
  std::array<HumanPartView, 13> parts{};
  float x = 0, y = 0, vitality = 0, balance = 0;
  bool supported = false;
  std::uint32_t flags = 0;
};
