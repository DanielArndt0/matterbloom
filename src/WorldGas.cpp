#include "World.h"
#include "Units.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {
std::uint32_t mix(std::uint32_t value) {
  value ^= value >> 16;
  value *= 0x7feb352du;
  value ^= value >> 15;
  value *= 0x846ca68bu;
  return value ^ (value >> 16);
}
float noise(std::uint32_t value) {
  return static_cast<float>(mix(value) & 65535u) / 32767.5f - 1.0f;
}
bool gaseous(MatterState state) {
  return state == MatterState::Gas || state == MatterState::Plasma;
}
}

bool World::updateGasMotion(int x, int y, const MaterialDef &material) {
  if (!gaseous(material.state))
    return false;
  const int origin = getIndex(x, y);
  auto &particle = grid[origin];
  if (particle.anchored)
    return true;
  wakeAt(x, y);
  particle.updated_this_frame = true;
  const float kelvin = Units::temperature(getTemperature(x, y), Units::Temperature::Kelvin);
  const float ambientKelvin =
      Units::temperature(ambientTemperature + climateOffset, Units::Temperature::Kelvin);
  const float relativeDensity = std::max(0.02f, material.gasDensityRatio * ambientKelvin / kelvin);
  const float gravity =
      9.81f * gravityScale / (Units::CellMeters * Units::SimulationHz * Units::SimulationHz);
  const float buoyancy = std::clamp(gravity * (1.0f - 1.0f / relativeDensity), -0.12f, 0.12f);
  const auto &db = MaterialDB::getInstance();
  auto pressure = [&](int nx, int ny) {
    if (!inBounds(nx, ny))
      return pressureField[origin];
    const int index = getIndex(nx, ny);
    if (grid[index].matId && !gaseous(db.getMaterial(grid[index].matId).state))
      return pressureField[origin];
    return pressureField[index];
  };
  const float response = material.pressureResponse * 0.25f / std::max(0.2f, relativeDensity);
  const float drag = std::clamp(0.04f + material.viscosity * 0.12f, 0.04f, 0.16f);
  const auto localWind = windField.sample(x, y);
  constexpr float velocityUnit = Units::CellMeters * Units::SimulationHz;
  particle.velocityX =
      std::clamp(particle.velocityX + (localWind.x / velocityUnit - particle.velocityX) * drag +
                     (pressure(x - 1, y) - pressure(x + 1, y)) * response,
                 -2.0f, 2.0f);
  particle.velocityY =
      std::clamp(particle.velocityY + (localWind.y / velocityUnit - particle.velocityY) * drag +
                     buoyancy + (pressure(x, y - 1) - pressure(x, y + 1)) * response,
                 -2.0f, 2.0f);
  const std::uint32_t key = seed ^ static_cast<std::uint32_t>(simulationSteps) * 83492791u ^
                            static_cast<std::uint32_t>(origin) * 73856093u;

  const float diffusion =
      std::sqrt(6.0f * std::max(0.0f, material.dispersionRate) / Units::SimulationHz);
  particle.subcellX =
      std::clamp(particle.subcellX + particle.velocityX + diffusion * noise(key), -2.0f, 2.0f);
  particle.subcellY = std::clamp(
      particle.subcellY + particle.velocityY + diffusion * noise(key ^ 0x9e3779b9u), -2.0f, 2.0f);
  int cx = x, cy = y;

  const bool horizontalFirst = std::abs(particle.subcellX) > std::abs(particle.subcellY);
  for (int pass = 0; pass < 2; ++pass) {
    const bool horizontal = pass == 0 ? horizontalFirst : !horizontalFirst;
    auto &current = grid[getIndex(cx, cy)];
    const float offset = horizontal ? current.subcellX : current.subcellY;
    if (std::abs(offset) < 1.0f)
      continue;
    const int direction = offset > 0.0f ? 1 : -1;
    const int nx = cx + (horizontal ? direction : 0);
    const int ny = cy + (horizontal ? 0 : direction);
    bool open = inBounds(nx, ny);
    if (open) {
      const auto &target = grid[getIndex(nx, ny)];
      open = !target.matId || (gaseous(db.getMaterial(target.matId).state) && !target.anchored &&
                               !target.updated_this_frame);
    }
    if (!open) {
      if (horizontal) {
        current.subcellX = 0.0f;
        current.velocityX = 0.0f;
      } else {
        current.subcellY = 0.0f;
        current.velocityY = 0.0f;
      }
      continue;
    }
    if (horizontal)
      current.subcellX -= direction;
    else
      current.subcellY -= direction;
    swapParticles(cx, cy, nx, ny);
    grid[getIndex(cx, cy)].updated_this_frame = true;
    cx = nx;
    cy = ny;
  }
  return true;
}
