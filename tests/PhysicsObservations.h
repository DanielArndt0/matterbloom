#pragma once

#include "World.h"
#include <cmath>
#include <vector>

namespace physics_test {
struct Point {
  double x, y, vx, vy, volume, damage, angle;
  bool anchored;
};

inline std::vector<Point> points(const World &world, int material) {
  std::vector<Point> result;
  for (const auto &body : world.getRigidBodies().exportState()) {
    const double cosine = std::cos(body.angle), sine = std::sin(body.angle);
    for (const auto &cell : body.cells) {
      if (cell.particle.matId != material)
        continue;
      const double x = body.x + cell.localX * cosine - cell.localY * sine;
      const double y = body.y + cell.localX * sine + cell.localY * cosine;
      result.push_back({x, y, cell.particle.velocityX * 60.0, cell.particle.velocityY * 60.0,
                        cell.particle.volume, cell.particle.damage, body.angle,
                        cell.particle.anchored});
    }
  }
  if (world.getSimulationSteps() > 0 &&
      MaterialDB::getInstance().getMaterial(material).state == MatterState::Solid)
    return result;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      const auto cell = world.getParticle(x, y);
      if (cell.matId == material)
        result.push_back({x + cell.subcellX, y + cell.subcellY, cell.velocityX * 60.0,
                          cell.velocityY * 60.0, cell.volume, cell.damage, 0.0, cell.anchored});
    }
  return result;
}

inline double meanY(const World &world, int material) {
  const auto cells = points(world, material);
  double weighted = 0, volume = 0;
  for (const auto &cell : cells) {
    weighted += cell.y * cell.volume;
    volume += cell.volume;
  }
  return volume ? weighted / volume : 0;
}

inline double liquidVolume(const World &world, int material, int left = 0, int right = -1) {
  if (right < 0)
    right = world.getWidth();
  double result = 0;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = left; x < right; ++x) {
      const auto p = world.getParticle(x, y);
      if (p.matId == material)
        result += p.volume;
    }
  return result;
}

inline double vaporVolume(const World &world) {
  double result = 0;
  for (float volume : world.captureSnapshot().atmosphericVapor)
    result += volume;
  return result;
}
}
