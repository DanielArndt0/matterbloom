#include "../src/World.h"
#include "TempPaths.h"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
void partialSingleProduct() {
  auto &db = MaterialDB::getInstance();
  const int water = db.getId("Water"), salt = db.getId("Salt"), brine = db.getId("Saltwater");
  for (bool mirrored : {false, true}) {
    World world(32, 32);
    world.createLaboratory();
    const int waterX = mirrored ? 12 : 13, saltX = mirrored ? 13 : 12;
    world.setParticle(saltX, 16, salt);
    world.getParticleRef(saltX, 16).volume = .004f;
    world.setParticle(waterX, 16, water);
    world.getParticleRef(waterX, 16).volume = .125f;
    world.changeTemperature(waterX, 16, .43f - world.getTemperature(waterX, 16));
    const auto reactions = world.getStats().reactions;
    world.update(World::fixedTimeStep());
    double liquid = 0, heat = 0, remainingSalt = 0, product = 0;
    for (int y = 0; y < 32; ++y)
      for (int x = 0; x < 32; ++x) {
        const auto p = world.getParticle(x, y);
        if (p.matId == water || p.matId == brine) {
          liquid += p.volume;
          heat += p.volume * world.getTemperature(x, y);
          if (p.matId == brine)
            product += p.volume;
        }
        if (p.matId == salt)
          remainingSalt += p.volume;
      }
    assert(world.getStats().reactions > reactions && product > .12 && remainingSalt == 0);
    assert(std::abs(liquid - .125) < 1e-6);
    assert(std::abs(heat - .125 * .43) < 1e-6);
  }
  std::cout
      << "Single-product reaction preserves partial volume and temperature in both orientations\n";
}
}

int main() {
  std::srand(4401);
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");

  assert(db.getId("MoltenMetal") != 0);
  assert(db.getId("Obsidian") != 0);
  assert(db.getTransitions(db.getId("Water")).size() == 2);
  assert(db.getMaterial("Water").heatCapacity > db.getMaterial("Fire").heatCapacity);
  partialSingleProduct();

  World world(64, 64);
  world.setParticle(25, 30, db.getId("Metal"));
  world.getParticleRef(25, 30).anchored = true;
  world.changeTemperature(25, 30, 0.99f);
  bool metalMelted = false;
  for (int tick = 0; tick < 150; ++tick) {
    world.update(1.0f / 60.0f);
    for (int y = 0; y < world.getHeight(); ++y)
      for (int x = 0; x < world.getWidth(); ++x)
        metalMelted |= world.getParticle(x, y).matId == db.getId("MoltenMetal");
  }
  assert(metalMelted);

  world.clear();
  world.automaticWeather = false;
  world.setGravityScale(0);
  world.setParticle(30, 30, db.getId("Water"));
  world.getParticleRef(30, 30).volume = .125f;
  bool evaporated = false;
  for (int tick = 0; tick < 80 && !evaporated; ++tick) {
    double amount = 0;
    for (int y = 0; y < 64; ++y)
      for (int x = 0; x < 64; ++x) {
        const auto &p = world.getParticle(x, y);
        if (p.matId == db.getId("Water") || p.matId == db.getId("Steam")) {
          amount += p.volume;
          evaporated |= p.matId == db.getId("Steam");
          if (!evaporated)
            world.changeTemperature(x, y, .99f - world.getTemperature(x, y));
        }
      }
    assert(std::abs(amount - .125) < 1e-5);
    if (!evaporated)
      world.update(1.0f / 60.0f);
  }
  assert(evaporated);
  world.setGravityScale(.70f);

  world.clear();
  world.setParticle(12, 35, db.getId("Wood"));
  world.setParticle(12, 35, db.getId("Fire"));
  const int residue = db.getId("Charcoal");
  assert(world.getParticle(12, 35).burnResidue == residue);
  assert(world.save(testTempFile("antigravity-chemistry.agw")));
  const auto snapshot = world.captureSnapshot();
  world.clear();
  assert(world.load(testTempFile("antigravity-chemistry.agw")));
  assert(world.getParticle(12, 35).burnResidue == residue);
  world.restoreSnapshot(snapshot);
  assert(world.getParticle(12, 35).burnResidue == residue);
  bool charcoalAppeared = false;
  for (int tick = 0; tick < 80; ++tick) {
    world.update(1.0f / 60.0f);
    charcoalAppeared |= world.getParticle(12, 35).matId == residue;
  }
  assert(charcoalAppeared);

  world.clear();
  world.setParticle(12, 30, db.getId("Acid"));
  world.setParticle(13, 30, db.getId("Metal"));
  const auto reactionsBefore = world.getStats().reactions;
  world.update(1.0f / 60.0f);
  assert(world.getParticle(13, 30).matId == db.getId("Rust"));
  assert(world.getStats().reactions > reactionsBefore);

  world.clear();
  world.setParticle(12, 30, db.getId("Fire"));
  world.setParticle(13, 30, db.getId("Hydrogen"));
  world.update(1.0f / 60.0f);
  assert(world.getStats().reactions > 0);

  world.clear();
  world.setParticle(24, 28, db.getId("Wall"));
  world.setParticle(25, 28, db.getId("Wall"));
  world.setParticle(24, 29, db.getId("Metal"));
  world.getParticleRef(24, 29).anchored = true;
  world.changeTemperature(24, 29, 0.80f);
  world.setParticle(25, 29, db.getId("Metal"));
  world.getParticleRef(25, 29).anchored = true;
  const float coldNeighbor = world.getTemperature(25, 29);
  for (int tick = 0; tick < 12; ++tick)
    world.update(1.0f / 60.0f);
  assert(world.getTemperature(25, 29) > coldNeighbor);

  std::cout << "Advanced chemistry tests passed\n";
}
