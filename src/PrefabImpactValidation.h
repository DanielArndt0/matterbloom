#pragma once
#include "World.h"
#include "SandboxObjects.h"
#include <algorithm>
#include <cmath>

namespace PrefabImpactValidation {
inline bool arrange(World &world, SandboxObjects::Kind kind, int gap, bool load = false) {
  world.resize(128, 160);
  world.createLaboratory(719);
  world.setGravityScale(1);
  const auto stamp = SandboxObjects::makeStamp(kind);
  const int top = world.getHeight() - 8 - gap - stamp.height;
  if (!Construction::pasteAtomic(world, stamp, {48, top}))
    return false;
  if (load) {
    const auto cells = Construction::shapeCells(Construction::Shape::Rectangle, {60, top - 4},
                                                {63, top - 1}, true);
    if (!Construction::paintAtomic(world, cells, MaterialDB::getInstance().getId("Metal")))
      return false;
  }
  return true;
}
inline std::size_t pieces(const World &world) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < world.getRigidBodies().bodyCount(); ++i) {
    const auto &body = world.getRigidBodies().body(i);
    if (!body.anchored && std::any_of(body.cells.begin(), body.cells.end(),
                                      [](const auto &c) { return c.particle.assemblyId == 1; }))
      ++count;
  }
  return count;
}
inline double damage(const World &world) {
  double result = 0;
  for (const auto &p : world.getParticles())
    if (p.assemblyId == 1)
      result += p.damage;
  return result;
}
inline bool conserved(const World &world, const World::Snapshot &before) {
  std::array<double, 256> a{}, b{};
  for (const auto &p : before.grid)
    if (p.matId)
      a[p.matId] += p.volume;
  for (const auto &p : world.getParticles())
    if (p.matId)
      b[p.matId] += p.volume;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (std::abs(a[i] - b[i]) > 1e-5)
      return false;
  return true;
}
}
