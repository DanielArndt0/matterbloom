#include "World.h"
#include "LiquidMixture.h"
#include "Units.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

double World::electrify(int x, int y, float radius, double volts) {
  if (!inBounds(x, y) || !std::isfinite(radius) || radius < 0 || !std::isfinite(volts))
    return 0;
  synchronizeRigidCache();
  radius = std::min(radius, 128.f);
  const int r = static_cast<int>(std::ceil(radius));
  double energy = 0;
  for (int cy = std::max(0, y - r); cy <= std::min(height - 1, y + r); ++cy)
    for (int cx = std::max(0, x - r); cx <= std::min(width - 1, x + r); ++cx) {
      if ((cx - x) * (cx - x) + (cy - y) * (cy - y) > radius * radius)
        continue;
      auto &p = grid[getIndex(cx, cy)];
      if (!p.matId)
        continue;
      energy += electricity.setVoltage(p, volts);
      wakeAt(cx, cy);
    }
  electricity.refreshActive(grid);
  ++visualRevision;
  surfaceDirty = true;
  return energy;
}

double World::discharge(int x, int y, float radius) {
  if (!inBounds(x, y) || !std::isfinite(radius) || radius < 0)
    return 0;
  synchronizeRigidCache();
  radius = std::min(radius, 128.f);
  const int r = static_cast<int>(std::ceil(radius));
  double energy = 0;
  for (int cy = std::max(0, y - r); cy <= std::min(height - 1, y + r); ++cy)
    for (int cx = std::max(0, x - r); cx <= std::min(width - 1, x + r); ++cx) {
      if ((cx - x) * (cx - x) + (cy - y) * (cy - y) > radius * radius)
        continue;
      const double removed = electricity.discharge(grid[getIndex(cx, cy)]);
      electricity.recordDischarge(float(cx), float(cy), removed, elapsedTime);
      energy += removed;
      wakeAt(cx, cy);
    }
  electricity.refreshActive(grid);
  ++visualRevision;
  surfaceDirty = true;
  return energy;
}

bool World::connect(RigidBodySystem::ConnectionType type, float ax, float ay, float bx, float by,
                    float maxForce, float stiffness, float damping) {
  auto view = rigidGrid();
  const bool connected =
      rigidBodies.connect(view, type, ax, ay, bx, by, maxForce, stiffness, damping, maxForce);
  if (connected) {
    ++visualRevision;
    surfaceDirty = true;
  }
  return connected;
}

int World::disconnectAt(float x, float y, float radius) {
  const int removed = static_cast<int>(rigidBodies.disconnectAt(x, y, radius));
  if (removed) {
    ++visualRevision;
    surfaceDirty = true;
  }
  return removed;
}

MaterialCuring::MixResult World::mixConcrete(int x, int y, int radius, float batchKg) {
  return materialCuring.mix(*this, x, y, radius, batchKg);
}

int World::applyLoad(int x, int y, float radius, float forceNewtons, float dx, float dy) {
  if (!inBounds(x, y) || !std::isfinite(radius) || radius < 0 || !std::isfinite(forceNewtons) ||
      !std::isfinite(dx) || !std::isfinite(dy))
    return 0;
  const float length = std::hypot(dx, dy);
  if (length < 1e-6f || forceNewtons == 0)
    return 0;
  dx /= length;
  dy /= length;
  radius = std::min(radius, 128.f);
  forceNewtons = std::clamp(forceNewtons, -1e8f, 1e8f);
  synchronizeRigidCache();
  struct Target {
    int index;
    std::uint64_t body;
    double mass, mx, my;
  };
  std::vector<Target> targets;
  std::unordered_map<std::uint64_t, std::size_t> bodies;
  const LiquidMixture mixture(MaterialDB::getInstance());
  const int r = static_cast<int>(std::ceil(radius));
  double totalMass = 0;
  int cells = 0;
  for (int cy = std::max(0, y - r); cy <= std::min(height - 1, y + r); ++cy)
    for (int cx = std::max(0, x - r); cx <= std::min(width - 1, x + r); ++cx) {
      if ((cx - x) * (cx - x) + (cy - y) * (cy - y) > radius * radius)
        continue;
      const int index = getIndex(cx, cy);
      const auto &p = grid[index];
      if (!p.matId || p.anchored || p.volume <= 0)
        continue;
      const auto *body = rigidBodies.bodyAt(index);
      if (body && body->anchored)
        continue;
      const double mass = mixture.density(p) * p.volume * Units::CellMeters * Units::CellMeters;
      if (!std::isfinite(mass) || mass <= 0)
        continue;
      if (body) {
        auto inserted = bodies.emplace(body->id, targets.size());
        if (inserted.second)
          targets.push_back({index, body->id, 0, 0, 0});
        auto &target = targets[inserted.first->second];
        target.mass += mass;
        target.mx += mass * cx;
        target.my += mass * cy;
      } else
        targets.push_back({index, 0, mass, mass * cx, mass * cy});
      totalMass += mass;
      ++cells;
      wakeAt(cx, cy);
    }
  if (totalMass <= 0)
    return 0;
  auto view = rigidGrid();
  for (const auto &target : targets) {
    const float impulse =
        static_cast<float>(forceNewtons * fixedTimeStep() * target.mass / totalMass);
    if (target.body) {
      float px = static_cast<float>(target.mx / target.mass),
            py = static_cast<float>(target.my / target.mass);
      const int cx = static_cast<int>(std::round(px)), cy = static_cast<int>(std::round(py));
      const auto *owner = inBounds(cx, cy) ? rigidBodies.bodyAt(getIndex(cx, cy)) : nullptr;
      if (!owner || owner->id != target.body) {
        px = float(target.index % width);
        py = float(target.index / width);
      }
      rigidBodies.applyImpulse(view, px, py, dx * impulse, dy * impulse);
    } else {
      auto &p = grid[target.index];
      const float velocity =
          impulse / static_cast<float>(target.mass * Units::CellMeters * Units::SimulationHz);
      p.velocityX += dx * velocity;
      p.velocityY += dy * velocity;
    }
  }
  structuralActivityTicks = 240;
  structuralTickCounter = 3;
  ++visualRevision;
  surfaceDirty = true;
  return cells;
}

int World::healHuman(int x, int y, float radius) { return anatomy.heal(*this, x, y, radius); }

bool World::spawnHuman(int x, int y, int scale) { return anatomy.spawn(*this, x, y, scale); }

bool World::aimWeapon(float gripX, float gripY, float angle) {
  weaponGripX = gripX;
  weaponGripY = gripY;
  auto view = rigidGrid();
  return rigidBodies.aimAt(view, gripX, gripY, angle, 15000);
}

bool World::fireWeapon(float x, float y, float dx, float dy, ProjectileSystem::Weapon weapon) {
  if (!projectileSystem.fire(*this, x, y, dx, dy, weapon))
    return false;
  if (rigidBodies.isDragging()) {
    const auto &def = ProjectileSystem::specification(weapon);
    const float length = std::hypot(dx, dy);
    if (length > 1e-6f) {
      const float recoil = def.mass * def.muzzleSpeed * def.pellets / length;
      auto view = rigidGrid();
      rigidBodies.applyImpulse(view, weaponGripX, weaponGripY, -dx * recoil, -dy * recoil);
    }
  }
  return true;
}

void World::applyProjectileHit(int x, int y, float energyJ, float ix, float iy) {
  if (!inBounds(x, y) || !std::isfinite(energyJ) || energyJ <= 0 || !std::isfinite(ix) ||
      !std::isfinite(iy))
    return;
  const int index = getIndex(x, y);
  auto &p = grid[index];
  if (!p.matId || p.volume <= 0)
    return;
  const auto &db = MaterialDB::getInstance();
  const auto &material = db.getMaterial(p.matId);
  const LiquidMixture mixture(db);
  const double mass = mixture.density(p) * p.volume * Units::CellMeters * Units::CellMeters;
  if (!std::isfinite(mass) || mass <= 0)
    return;
  if (!p.anchored) {
    const double a = (double(ix) * ix + double(iy) * iy) / (2 * mass);
    const double b =
        (p.velocityX * ix + p.velocityY * iy) * Units::CellMeters * Units::SimulationHz;
    const double scale =
        a > 0 ? std::clamp((-b + std::sqrt(b * b + 4 * a * .15 * energyJ)) / (2 * a), 0., 1.) : 0;
    ix *= static_cast<float>(scale);
    iy *= static_cast<float>(scale);

    p.velocityX += static_cast<float>(ix / (mass * Units::CellMeters * Units::SimulationHz));
    p.velocityY += static_cast<float>(iy / (mass * Units::CellMeters * Units::SimulationHz));
  }
  const float specific = material.name == "Flesh"   ? 10.f
                         : material.name == "Bone"  ? 80.f
                         : material.name == "Glass" ? 15.f
                         : material.name == "Metal" ? 900.f
                         : material.name == "Wood"  ? 100.f
                                                    : 180.f;
  p.damage = std::min(
      8.f, p.damage + static_cast<float>((p.anchored ? .88 : .73) * energyJ / (mass * specific)));
  const double capacity = mass * std::max(.05f, material.heatCapacity) * 1000;
  const float temperature =
      Units::normalizedTemperature(Units::celsius(getTemperature(x, y)) + .12 * energyJ / capacity);
  tempA[index] = tempB[index] = temperature;
  structuralActivityTicks = 240;
  wakeAt(x, y);
  surfaceDirty = true;
}
