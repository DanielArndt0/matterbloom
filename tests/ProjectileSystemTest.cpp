#include "ProjectileSystem.h"
#include "World.h"
#include "Units.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {
using Weapon = ProjectileSystem::Weapon;
void quiet(World &world) {
  world.clear();
  world.setGravityScale(0);
  world.wind = 0;
}
void wall(World &world, int x, int material) {
  for (int y = 4; y < world.getHeight() - 4; ++y) {
    world.setParticle(x, y, material);
    world.getParticleRef(x, y).anchored = true;
  }
}
void thinWall() {
  World world(128, 96);
  quiet(world);
  wall(world, 40, MaterialDB::getInstance().getId("Metal"));
  ProjectileSystem system;
  assert(system.fire(world, 10.5f, 24.5f, 1, 0, Weapon::Rifle));
  const double energy = system.stats().injectedEnergyJ;
  system.step(world, 1.f / 60);
  assert(system.projectiles().empty() && system.stats().hits == 1);
  assert(std::abs(system.stats().absorbedEnergyJ - energy) < .001);
  assert(world.getParticle(40, 24).damage > 0);
  assert(world.getParticle(41, 24).matId == 0);
}
void penetrationAndWater() {
  auto &db = MaterialDB::getInstance();
  World world(128, 96);
  quiet(world);
  wall(world, 40, db.getId("Glass"));
  wall(world, 70, db.getId("Metal"));
  ProjectileSystem glass;
  assert(glass.fire(world, 10.5f, 24.5f, 1, 0, Weapon::Pistol));
  glass.step(world, 1.f / 60);
  assert(glass.projectiles().size() == 1 && glass.stats().hits == 1);
  assert(glass.projectiles()[0].x > 40 && glass.projectiles()[0].x < 70);
  for (int i = 0; i < 5 && !glass.projectiles().empty(); ++i)
    glass.step(world, 1.f / 60);
  assert(glass.projectiles().empty() && world.getParticle(70, 24).damage > 0);
  World dry(128, 96), wet(128, 96);
  quiet(dry);
  quiet(wet);
  for (int x = 20; x < 60; ++x)
    for (int y = 20; y < 30; ++y)
      wet.setParticle(x, y, db.getId("Water"));
  ProjectileSystem air, water;
  assert(air.fire(dry, 10.5f, 24.5f, 1, 0, Weapon::Pistol));
  assert(water.fire(wet, 10.5f, 24.5f, 1, 0, Weapon::Pistol));
  air.step(dry, 1.f / 60);
  water.step(wet, 1.f / 60);
  assert(!air.projectiles().empty() && !water.projectiles().empty());
  assert(water.projectiles()[0].x < air.projectiles()[0].x &&
         water.projectiles()[0].energy < air.projectiles()[0].energy);
  assert(water.stats().absorbedEnergyJ > 0);
}
void cornersAndBoundaries() {
  World world(128, 96);
  quiet(world);
  const int metal = MaterialDB::getInstance().getId("Metal");
  world.setParticle(11, 10, metal);
  world.setParticle(10, 11, metal);
  world.getParticleRef(11, 10).anchored = world.getParticleRef(10, 11).anchored = true;
  ProjectileSystem corner;
  assert(corner.fire(world, 10.5f, 10.5f, 1, 1, Weapon::Pistol));

  auto state = corner.state();
  auto &p = state.projectiles[0];
  p.vx = p.vy = ProjectileSystem::specification(Weapon::Pistol).muzzleSpeed / std::sqrt(2.f);
  p.energy = .5f * p.mass * (p.vx * p.vx + p.vy * p.vy);
  assert(corner.restore(state));
  corner.step(world, 1.f / 60);
  assert(corner.projectiles().empty() && corner.stats().hits == 2);
  World empty(64, 64);
  quiet(empty);
  ProjectileSystem exits;
  assert(exits.fire(empty, 62, 20, 1, 0, Weapon::Rifle));
  exits.step(empty, 1.f / 60);
  assert(exits.projectiles().empty() && exits.stats().expiredEnergyJ > 0);
}
void accumulatedRigidMomentum() {
  World world(64, 96);
  quiet(world);
  world.setGravityScale(0);
  const auto &db = MaterialDB::getInstance();
  const int metal = db.getId("Metal");
  for (int y = 35; y < 39; ++y)
    for (int x = 30; x < 38; ++x)
      world.setParticle(x, y, metal);
  world.captureSnapshot();
  const auto *before = world.getRigidBodies().bodyAt(world.getIndex(30, 36));
  assert(before);
  const float centerX = before->x, centerY = before->y;
  double mass = 0, inertia = 0;
  for (const auto &cell : before->cells) {
    const double m = db.getMaterial(metal).density * 1000 * Units::CellMeters * Units::CellMeters *
                     cell.particle.volume;
    mass += m;
    inertia += m * (cell.localX * cell.localX + cell.localY * cell.localY + 1. / 6) *
               Units::CellMeters * Units::CellMeters;
  }
  world.applyProjectileHit(30, 36, 100, 1.2f, .3f);
  world.applyProjectileHit(37, 37, 100, .4f, -.1f);
  const double angular =
      ((30 - centerX) * .3 - (36 - centerY) * 1.2 + (37 - centerX) * (-.1) - (37 - centerY) * .4) *
      Units::CellMeters;
  world.update(World::fixedTimeStep());
  const auto *after = world.getRigidBodies().bodyAt(world.getIndex(30, 36));
  assert(after);
  std::cout << "Batched impact momentum " << after->vx * Units::CellMeters * mass << ","
            << after->vy * Units::CellMeters * mass << " angular=" << after->omega * inertia
            << " expected=" << angular << std::endl;
  assert(std::abs(after->vx * Units::CellMeters * mass - 1.6) < 1e-4);
  const double gravityImpulse = mass * 9.81 * world.getGravityScale() * World::fixedTimeStep();
  assert(std::abs(after->vy * Units::CellMeters * mass - (.2 + gravityImpulse)) < 1e-4);
  assert(std::abs(after->omega * inertia - angular) < 1e-4);
  assert(after->cells.size() == 32);
}
void cadenceAmmoAndState() {
  World world(1024, 96);
  quiet(world);
  ProjectileSystem system;
  assert(!system.fire(world, 20, 20, 0, 0, Weapon::Pistol));
  assert(!system.fire(world, -1, 20, 1, 0, Weapon::Pistol));
  assert(system.fire(world, 20, 20, 1, 0, Weapon::Shotgun));
  assert(system.projectiles().size() == 7 && system.ammo(Weapon::Shotgun) == 23);
  assert(!system.fire(world, 20, 20, 1, 0, Weapon::Shotgun));
  const auto snapshot = system.state();
  ProjectileSystem restored;
  assert(restored.restore(snapshot));
  system.step(world, 1.f / 60);
  restored.step(world, 1.f / 60);
  assert(system.projectiles().size() == restored.projectiles().size());
  for (std::size_t i = 0; i < system.projectiles().size(); ++i)
    assert(system.projectiles()[i].x == restored.projectiles()[i].x);
  auto invalid = snapshot;
  invalid.projectiles[0].energy = std::numeric_limits<float>::quiet_NaN();
  assert(!restored.restore(invalid));
  invalid = snapshot;
  invalid.ammunition[0] = -1;
  assert(!restored.restore(invalid));
  invalid = snapshot;
  invalid.cooldown[1] = 10;
  assert(!restored.restore(invalid));
  for (int n = 0; n < 60; ++n)
    system.step(world, 1.f / 60);
  assert(system.fire(world, 20, 20, 1, 0, Weapon::Shotgun));
  system.reload(Weapon::Shotgun);
  assert(system.ammo(Weapon::Shotgun) == 24);
  auto depleted = system.state();
  depleted.ammunition[0] = 0;
  assert(system.restore(depleted));
  assert(!system.fire(world, 20, 20, 1, 0, Weapon::Pistol));
  system.reset();
  assert(system.projectiles().empty() && system.ammo(Weapon::Pistol) == 120);
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  thinWall();
  penetrationAndWater();
  cornersAndBoundaries();
  accumulatedRigidMomentum();
  cadenceAmmoAndState();
  std::cout << "Projectile swept collision, penetration, water resistance, finite ammo, cadence "
               "and state passed\n";
}
