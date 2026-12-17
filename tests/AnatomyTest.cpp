#include "Anatomy.h"
#include "World.h"
#include "Units.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <set>

namespace {
const MaterialDB &db() { return MaterialDB::getInstance(); }
double mass(const World &world) {
  double total = 0;
  for (const auto &p : world.getParticles())
    if (p.matId)
      total += db().getMaterial(p.matId).density * 1000. * p.volume * Units::CellMeters *
               Units::CellMeters;
  return total;
}
double volume(const World &world, int material) {
  double total = 0;
  for (const auto &p : world.getParticles())
    if (p.matId == material)
      total += p.volume;
  return total;
}
void spawningAndArticulation() {
  const auto preview = Anatomy::previewStamp();
  assert(preview.width == 17 && preview.height == 44 && !preview.empty());
  std::set<int> parts;
  int boneCells = 0;
  for (const auto &c : preview.cells) {
    parts.insert(c.particle.partId);
    boneCells += c.particle.tissue == 2;
  }
  assert(parts.size() == 13 && boneCells > 20);
  World world(128, 128);
  world.createLaboratory(7);
  Anatomy anatomy;
  assert(anatomy.spawn(world, 64, 10));
  assert(world.getRigidBodies().connections().size() == 12);
  for (const auto &c : world.getRigidBodies().connections())
    assert(c.limitEnabled && c.lowerAngle < c.upperAngle);
  const auto initial = world.captureSnapshot();
  const double initialMass = mass(world);
  assert(!anatomy.spawn(world, 64, 10));
  assert(mass(world) == initialMass);
  assert(!anatomy.spawn(world, 2, 10));
  assert(!anatomy.spawn(world, 64, 120));
  std::size_t anatomicalBodies = 0;
  bool composite = false;
  for (const auto &b : initial.rigidBodies) {
    if (!b.cells.front().particle.assemblyId)
      continue;
    ++anatomicalBodies;
    const auto id = b.cells.front().particle.partId;
    bool flesh = false, bone = false;
    for (const auto &c : b.cells) {
      assert(c.particle.partId == id);
      flesh |= c.particle.matId == db().getId("Flesh");
      bone |= c.particle.matId == db().getId("Bone");
    }
    composite = composite || (flesh && bone);
  }
  assert(anatomicalBodies == 13 && composite);
  for (int step = 0; step < 30; ++step)
    world.update(World::fixedTimeStep());
  assert(std::abs(mass(world) - initialMass) < .002);
  assert(world.getAnatomy().stats().humans == 1 && world.getAnatomy().stats().parts == 13);
  assert(world.getRigidBodies().connections().size() == 12);
  world.restoreSnapshot(initial);
  assert(world.getRigidBodies().connections().size() == 12);
  for (const auto &c : world.getRigidBodies().connections())
    assert(c.limitEnabled);
}
void distinctPartsCannotFuse() {
  World world(64, 64);
  world.clear();
  auto state = world.captureSnapshot();
  const int flesh = db().getId("Flesh"), bone = db().getId("Bone");
  for (int x = 20; x < 24; ++x) {
    auto &p = state.grid[20 * 64 + x];
    p.matId = x == 21 ? bone : flesh;
    p.assemblyId = 1;
    p.partId = x < 22 ? 1 : 2;
    p.tissue = x == 21 ? 2 : 1;
  }
  world.restoreSnapshot(state);
  const auto snapshot = world.captureSnapshot();
  assert(snapshot.rigidBodies.size() == 2);
  assert(snapshot.rigidBodies[0].cells.size() == 2 && snapshot.rigidBodies[1].cells.size() == 2);
}
void finiteBleedingAndSkeleton() {
  World world(128, 128);
  world.createLaboratory(11);
  world.setGravityScale(0);
  Anatomy anatomy;
  assert(anatomy.spawn(world, 64, 10));
  const double beforeMass = mass(world), fleshBefore = volume(world, db().getId("Flesh"));
  const double boneBefore = volume(world, db().getId("Bone"));
  for (int y = 0; y < 128; ++y)
    for (int x = 0; x < 128; ++x) {
      const auto p = world.getParticle(x, y);
      if (p.matId == db().getId("Flesh") && p.partId == 5)
        world.getParticleRef(x, y).damage = 2;
    }
  for (int i = 0; i < 4; ++i)
    world.update(World::fixedTimeStep());
  const double emitted = volume(world, db().getId("Blood"));
  assert(emitted > 0 && volume(world, db().getId("Flesh")) < fleshBefore);
  assert(volume(world, db().getId("Bone")) == boneBefore);
  assert(std::abs(mass(world) - beforeMass) < .002);
  for (int i = 0; i < 60; ++i)
    world.update(World::fixedTimeStep());
  assert(volume(world, db().getId("Blood")) <=
         fleshBefore * db().getMaterial("Flesh").density / db().getMaterial("Blood").density +
             .001);
  assert(std::abs(mass(world) - beforeMass) < .002);
}
void thermalAndElectricalInjury() {
  World world(128, 128);
  world.createLaboratory(13);
  Anatomy anatomy;
  assert(anatomy.spawn(world, 64, 10));
  int index = -1;
  for (int i = 0; i < 128 * 128; ++i)
    if (world.getParticles()[i].matId == db().getId("Flesh")) {
      index = i;
      break;
    }
  assert(index >= 0);
  const int x = index % 128, y = index / 128;
  world.changeTemperature(x, y, Units::normalizedTemperature(400) - world.getTemperature(x, y));
  anatomy.step(world, World::fixedTimeStep());
  assert(world.getParticle(x, y).damage > 0);
  world.changeTemperature(x, y, Units::normalizedTemperature(37) - world.getTemperature(x, y));
  world.electrify(x, y, 0, 5000);
  const double before = world.getElectricity().energy(world.getParticle(x, y));
  const float injury = world.getParticle(x, y).damage;
  anatomy.step(world, World::fixedTimeStep());
  const auto p = world.getParticle(x, y);
  assert(world.getElectricity().energy(p) < before && p.damage > injury);
  assert(std::isfinite(p.electricCharge) &&
         world.getTemperature(x, y) > Units::normalizedTemperature(37));
}
}
int main() {
  auto &materials = MaterialDB::getInstance();
  materials.loadMaterials("");
  materials.loadReactions("");
  spawningAndArticulation();
  distinctPartsCannotFuse();
  finiteBleedingAndSkeleton();
  thermalAndElectricalInjury();
  std::cout << "Anatomy: thirteen physical composite parts, constrained joints, finite bleeding, "
               "skeleton, heat and electrical energy passed\n";
}
