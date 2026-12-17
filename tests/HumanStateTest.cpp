#include "Anatomy.h"
#include "World.h"
#include "Units.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {
const MaterialDB &db() { return MaterialDB::getInstance(); }
double mass(const World &world) {
  double value = 0;
  for (const auto &p : world.getParticles())
    if (p.matId) {
      value += db().getMaterial(p.matId).density * 1000. * p.volume * Units::CellMeters *
               Units::CellMeters;
    }
  return value;
}
double heat(const World &world) {
  double value = 0;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      const auto p = world.getParticle(x, y);
      if (p.tissue)
        value += db().getMaterial(p.matId).density * 1000. * p.volume * Units::CellMeters *
                 Units::CellMeters * std::max(.05f, db().getMaterial(p.matId).heatCapacity) * 1000 *
                 Units::celsius(world.getTemperature(x, y));
    }
  return value;
}
void physiologyAndHealing() {
  World world(128, 128);
  world.createLaboratory(917);
  assert(world.spawnHuman(64, 20));
  Anatomy anatomy;
  anatomy.beforePhysics(world, World::fixedTimeStep());
  assert(anatomy.states().size() == 1);
  const auto initial = anatomy.states().front();
  assert(initial.chemicalEnergyJ > 0 && anatomy.views().front().vitality > .99f);
  const double before = mass(world);
  for (int y = 0; y < 128; ++y)
    for (int x = 0; x < 128; ++x) {
      auto &p = world.getParticleRef(x, y);
      if (p.tissue && p.partId == 5)
        p.damage = .65f;
    }
  anatomy.step(world, World::fixedTimeStep());
  assert(anatomy.views().front().parts[4].strength < .5f && anatomy.states().front().pain > .4f);
  assert(anatomy.views().front().parts[4].flags & HumanFlags::Bleeding);
  auto snapshot = world.captureSnapshot();
  snapshot.connections.erase(
      std::remove_if(snapshot.connections.begin(), snapshot.connections.end(),
                     [&](const auto &c) {
                       for (const auto &body : snapshot.rigidBodies)
                         if (!body.cells.empty() && body.cells.front().particle.partId == 5) {
                           if (c.bodyA == body.id || c.bodyB == body.id)
                             return true;
                         }
                       return false;
                     }),
      snapshot.connections.end());
  world.restoreSnapshot(snapshot);
  anatomy.step(world, World::fixedTimeStep());
  assert(!anatomy.views().front().parts[4].connected);
  assert(anatomy.views().front().parts[4].flags & HumanFlags::Missing);
  const auto connectionCount = world.getRigidBodies().connections().size();
  assert(anatomy.heal(world, 64, 30, 20) == 1);
  assert(mass(world) == before && world.getRigidBodies().connections().size() == connectionCount);
  const auto &healed = anatomy.views().front();
  assert(healed.state.pain == 0 && healed.state.shock == 0 && healed.state.oxygen == 1);
  assert(!healed.parts[4].connected && healed.parts[4].strength == 0 &&
         (healed.parts[4].flags & HumanFlags::Missing));
  auto empty = world.captureSnapshot();
  for (auto &p : empty.grid)
    if (p.assemblyId)
      p = {};
  empty.rigidBodies.clear();
  empty.connections.clear();
  world.restoreSnapshot(empty);
  anatomy.beforePhysics(world, World::fixedTimeStep());
  assert(anatomy.states().empty() && anatomy.views().empty());
  assert(world.spawnHuman(64, 20));
  anatomy.beforePhysics(world, World::fixedTimeStep());
  assert(anatomy.states().size() == 1 && anatomy.views().front().parts[4].strength > .99f);
}
void excitationBudget() {
  World world(128, 128);
  world.createLaboratory(918);
  assert(world.spawnHuman(64, 20));
  Anatomy anatomy;
  anatomy.beforePhysics(world, World::fixedTimeStep());
  auto states = anatomy.states();
  states.front().chemicalEnergyJ = 0;
  states.front().excitationEnergyJ = 100000;
  assert(anatomy.restore(states));
  const double beforeHeat = heat(world);
  anatomy.step(world, .25f);
  const double remaining = anatomy.states().front().excitationEnergyJ;
  assert(remaining > 0 && remaining < 100000 && anatomy.states().front().chemicalEnergyJ == 0);
  assert(std::abs(remaining - 100000 * std::exp(-.5)) < .01);
  const double released = 100000 - remaining;
  assert(std::abs(anatomy.stats().muscleHeatJ + anatomy.stats().environmentEnergyJ - released) <
         .01);
  assert(std::abs(heat(world) - beforeHeat - released) < released * .001);
  int index = -1;
  for (int i = 0; i < 128 * 128; ++i)
    if (world.getParticles()[i].tissue == 1) {
      index = i;
      break;
    }
  assert(index >= 0);
  world.electrify(index % 128, index / 128, 0, 1000);
  const double electricBefore = world.getElectricity().energy(world.getParticles()[index]);
  const double excitationBefore = anatomy.states().front().excitationEnergyJ;
  anatomy.step(world, World::fixedTimeStep());
  const double electricAfter = world.getElectricity().energy(world.getParticles()[index]);
  assert(electricAfter >= 0 && electricAfter < electricBefore);
  assert(anatomy.states().front().shock > 0);
  assert(anatomy.states().front().excitationEnergyJ <=
         excitationBefore + (electricBefore - electricAfter) * .15 + .01);
}
void restoreValidation() {
  World world(128, 128);
  world.createLaboratory(919);
  assert(world.spawnHuman(64, 20));
  Anatomy anatomy;
  anatomy.beforePhysics(world, World::fixedTimeStep());
  const auto valid = anatomy.states();
  auto invalid = valid;
  invalid.front().blood = std::numeric_limits<float>::quiet_NaN();
  assert(!anatomy.restore(invalid));
  invalid = valid;
  invalid.front().chemicalEnergyJ = -1;
  assert(!anatomy.restore(invalid));
  invalid = valid;
  invalid.front().excitationEnergyJ = std::numeric_limits<double>::infinity();
  assert(!anatomy.restore(invalid));
  invalid = valid;
  invalid.front().remainingFleshVolume = invalid.front().initialFleshVolume + 1;
  assert(!anatomy.restore(invalid));
  invalid = valid;
  invalid.push_back(valid.front());
  assert(!anatomy.restore(invalid));
  assert(anatomy.states().front().chemicalEnergyJ == valid.front().chemicalEnergyJ);
  assert(anatomy.restore({}) && anatomy.states().empty());
}
}
int main() {
  auto &materials = MaterialDB::getInstance();
  materials.loadMaterials("");
  materials.loadReactions("");
  physiologyAndHealing();
  excitationBudget();
  restoreValidation();
  std::cout << "HumanState: regional injury, detached healing, bounded excitation heat, stale "
               "identity pruning and atomic validation passed\n";
}
