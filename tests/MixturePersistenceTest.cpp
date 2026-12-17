#include "World.h"
#include "LiquidMixture.h"
#include "TempPaths.h"
#include <cassert>
#include <cmath>
#include <iostream>

namespace {
double amount(const World &world, int id) {
  const LiquidMixture mixture(MaterialDB::getInstance());
  double sum = 0;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x)
      sum += mixture.componentVolume(world.getParticle(x, y), id);
  return sum;
}
double vapor(const World &world) {
  const auto state = world.captureSnapshot();
  double result = 0;
  for (float value : state.atmosphericVapor)
    result += value;
  for (float value : state.atmosphericCloud)
    result += value;
  return result;
}
void freezingAndBlockedTransition() {
  auto &db = MaterialDB::getInstance();
  const LiquidMixture mixture(db);
  const int water = db.getId("Water"), resin = db.getId("Resin"), ice = db.getId("Ice"),
            wall = db.getId("Wall");
  World world(32, 32);
  world.createLaboratory(331);
  for (const auto p : {std::pair<int, int>{15, 16}, {17, 16}, {16, 15}, {16, 17}}) {
    world.setParticle(p.first, p.second, wall);
    world.getParticleRef(p.first, p.second).anchored = true;
  }
  world.setParticle(16, 16, resin);
  mixture.setComponents(world.getParticleRef(16, 16), resin, .4f, water, .2f);
  for (int step = 0; step < 30; ++step) {
    world.changeTemperature(16, 16, -.9f - world.getTemperature(16, 16));
    world.update(World::fixedTimeStep());
  }
  assert(std::abs(amount(world, water) - .2) < 1e-6 && std::abs(amount(world, resin) - .4) < 1e-6 &&
         amount(world, ice) == 0);
  world.setParticle(16, 15, 0);
  for (int step = 0; step < 120 && amount(world, ice) < .15; ++step) {
    for (int y = 0; y < 32; ++y)
      for (int x = 0; x < 32; ++x)
        if (mixture.componentVolume(world.getParticle(x, y), water) > 0)
          world.changeTemperature(x, y, -.9f - world.getTemperature(x, y));
    world.update(World::fixedTimeStep());
  }
  assert(amount(world, ice) > .15 && std::abs(amount(world, resin) - .4) < 1e-5);
  std::cout << "mixed freeze water=" << amount(world, water) << " ice=" << amount(world, ice)
            << " vapor=" << vapor(world) << '\n';
  assert(std::abs(amount(world, water) + amount(world, ice) + vapor(world) - .2) < 1e-5);
}
void mixedEvaporation() {
  auto &db = MaterialDB::getInstance();
  const LiquidMixture mixture(db);
  const int water = db.getId("Water"), resin = db.getId("Resin"), steam = db.getId("Steam");
  World world(32, 32);
  world.createLaboratory(442);
  world.setParticle(16, 16, resin);
  mixture.setComponents(world.getParticleRef(16, 16), resin, .1f, water, .02f);
  for (int step = 0; step < 50; ++step)
    world.update(World::fixedTimeStep());
  const auto state = world.captureSnapshot();
  double vapor = 0;
  for (float value : state.atmosphericVapor)
    vapor += value;
  for (float value : state.atmosphericCloud)
    vapor += value;
  assert(std::abs(amount(world, resin) - .1) < 1e-6);
  assert(std::abs(amount(world, water) + amount(world, steam) + vapor - .02) < 1e-5);
  assert(world.save(testTempFile("mixed-evaporation.mbw")));
  World loaded(16, 16);
  assert(loaded.load(testTempFile("mixed-evaporation.mbw")));
  assert(std::abs(amount(loaded, resin) - amount(world, resin)) < 1e-7);
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  freezingAndBlockedTransition();
  mixedEvaporation();
  std::cout << "Mixed phase transitions, blocked capacity, hydrology and save preserve the other "
               "material\n";
}
