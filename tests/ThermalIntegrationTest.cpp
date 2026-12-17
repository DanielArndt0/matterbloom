#include "World.h"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
void phaseState() {
  auto &db = MaterialDB::getInstance();
  bool froze = false;
  for (int seed = 0; seed < 128 && !froze; ++seed) {
    std::srand(seed);
    World world(64, 64);
    world.automaticWeather = false;
    world.dayNightEnabled = false;
    world.wind = 0;
    world.setParticle(30, 30, db.getId("Water"));
    auto &water = world.getParticleRef(30, 30);
    water.volume = .125f;
    water.velocityX = .73f;
    water.velocityY = -.21f;
    water.subcellX = .17f;
    water.subcellY = -.22f;
    world.changeTemperature(30, 30, -.80f - world.getTemperature(30, 30));
    world.update(World::fixedTimeStep());
    const auto ice = world.getParticle(30, 30);
    if (ice.matId != db.getId("Ice"))
      continue;
    froze = true;
    assert(std::abs(world.getTemperature(30, 30) - (-.80f + .04f)) < 1e-6f);
    assert(ice.volume == .125f && ice.velocityX == .73f && ice.velocityY == -.21f);
    assert(ice.subcellX == .17f && ice.subcellY == -.22f);
  }
  assert(froze);
}

void sleepingThreshold() {
  auto &db = MaterialDB::getInstance();
  std::srand(718);
  World world(64, 64);
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.wind = 0;
  world.setParticle(30, 30, db.getId("Ice"));
  world.getParticleRef(30, 30).anchored = true;
  auto snapshot = world.captureSnapshot();
  std::fill(snapshot.temperature.begin(), snapshot.temperature.end(), -.151f);
  world.restoreSnapshot(snapshot);
  bool melted = false;
  for (int tick = 0; tick < 120; ++tick) {
    world.update(World::fixedTimeStep());
    for (int y = 0; y < 64; ++y)
      for (int x = 0; x < 64; ++x)
        melted |= world.getParticle(x, y).matId == db.getId("Water");
  }
  assert(melted);
}

void partialReaction() {
  auto &db = MaterialDB::getInstance();
  std::srand(331);
  World world(64, 64);
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.wind = 0;
  const int water = db.getId("Water"), lava = db.getId("Lava");
  world.setParticle(30, 30, water);
  world.setParticle(31, 30, lava);
  world.getParticleRef(30, 30).volume = .125f;
  world.getParticleRef(30, 30).velocityX = .61f;
  world.getParticleRef(31, 30).volume = .25f;
  world.getParticleRef(31, 30).velocityY = -.17f;
  world.changeTemperature(30, 30, .10f - world.getTemperature(30, 30));
  world.changeTemperature(31, 30, .90f - world.getTemperature(31, 30));
  const auto *reaction = db.getReaction(water, lava);
  assert(reaction && reaction->probability == 1);
  world.update(World::fixedTimeStep());
  const auto vapor = world.getParticle(30, 30), rock = world.getParticle(31, 30);
  assert(vapor.matId == db.getId("Steam") && rock.matId == db.getId("Obsidian"));
  assert(vapor.volume == .125f && rock.volume == .25f);
  assert(vapor.velocityX == .61f && rock.velocityY == -.17f);
  assert(std::abs(world.getTemperature(30, 30) - (.10f + reaction->heatDelta)) < 1e-6f);
  assert(std::abs(world.getTemperature(31, 30) - (.90f + reaction->heatDelta)) < 1e-6f);
}
void partialFracture() {
  auto &db = MaterialDB::getInstance();
  for (const char *name : {"Granite", "Concrete", "Glass", "Ice"}) {
    std::srand(731);
    World world(64, 64);
    const int material = db.getId(name);
    world.setParticle(30, 30, material);
    auto &source = world.getParticleRef(30, 30);
    source.volume = .125f;
    source.subcellX = .13f;
    source.subcellY = -.21f;
    world.changeTemperature(30, 30, .37f - world.getTemperature(30, 30));
    for (int hit = 0; hit < 24 && world.getParticle(30, 30).matId == material; ++hit)
      world.applyForce(30, 30, 1, 12, World::ForceMode::Impulse, 1, 0, 0, true);
    const auto fragment = world.getParticle(30, 30);
    assert(fragment.matId != material);
    assert(fragment.volume == .125f);
    assert(fragment.subcellX == .13f && fragment.subcellY == -.21f);
    assert(std::abs(world.getTemperature(30, 30) - .37f) < 1e-6f);
  }
}
}

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  sleepingThreshold();
  phaseState();
  partialReaction();
  partialFracture();
  std::uint64_t constraints = 0;
  for (int seed = 0; seed < 8; ++seed) {
    std::srand(seed);
    World world(96, 96);
    world.automaticWeather = false;
    world.dayNightEnabled = false;
    world.wind = 0;
    const int wall = db.getId("Wall"), ice = db.getId("Ice"), lava = db.getId("Lava");
    for (int x = 8; x < 88; ++x) {
      world.setParticle(x, 85, wall);
      world.getParticleRef(x, 85).anchored = true;
    }
    for (int y = 62; y < 85; ++y)
      for (int x = 22; x < 60; ++x)
        world.setParticle(x, y, lava);
    for (int y = 45; y < 62; ++y)
      for (int x = 32; x < 52; ++x)
        world.setParticle(x, y, ice);
    bool melted = false;
    for (int tick = 0; tick < 360; ++tick) {
      try {
        world.update(World::fixedTimeStep());
      } catch (const std::exception &e) {
        std::cerr << "seed=" << seed << " tick=" << tick << " " << e.what() << std::endl;
        float largest = 0;
        int location = 0;
        const auto state = world.captureSnapshot();
        for (std::size_t i = 0; i < state.grid.size(); ++i) {
          const auto &p = state.grid[i];
          const float speed = std::max(std::abs(p.velocityX), std::abs(p.velocityY));
          if (p.matId && speed > largest) {
            largest = speed;
            location = static_cast<int>(i);
          }
        }
        const auto &p = state.grid[location];
        std::cerr << "max cell=" << location % 96 << ',' << location / 96 << " material=" << p.matId
                  << " volume=" << p.volume << " velocity=" << p.velocityX << ',' << p.velocityY
                  << std::endl;
        return 1;
      }
      for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 96; ++x) {
          const auto p = world.getParticle(x, y);
          melted |= p.matId == db.getId("Water") || p.matId == db.getId("Steam");
          assert(std::isfinite(p.volume) && p.volume >= 0 && p.volume <= 1.00001f);
          if (!std::isfinite(p.velocityX) || !std::isfinite(p.velocityY))
            std::cerr << "Non-finite thermal motion seed=" << seed << " tick=" << tick
                      << " cell=" << x << ',' << y << " material=" << p.matId
                      << " volume=" << p.volume << " velocity=" << p.velocityX << ',' << p.velocityY
                      << std::endl;
          assert(std::isfinite(p.velocityX) && std::isfinite(p.velocityY));
        }
    }
    assert(melted && world.getSimulationSteps() == 360);
    assert(world.getRigidBodies().stats().rejectedSteps == 0);
    constraints += world.getRigidBodies().stats().rasterConstraints;
  }
  assert(constraints > 0);
  std::cout << "Ice/lava melting integration passed\n";
}
