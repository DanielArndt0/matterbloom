#include "World.h"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
struct Result {
  double x = 0.0, y = 0.0, volume = 0.0;
  int count = 0;
};
Result observe(const World &world, int material) {
  Result result;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      const auto p = world.getParticle(x, y);
      if (p.matId != material)
        continue;
      result.x += x;
      result.y += y;
      result.volume += p.volume;
      ++result.count;
    }
  if (result.count) {
    result.x /= result.count;
    result.y /= result.count;
  }
  return result;
}

World::Snapshot transport(int material, float temperature, float wind, int hz) {
  std::srand(9173);
  World world(128, 128);
  world.createLaboratory(9173);
  world.wind = wind;
  for (int y = 57; y < 62; ++y)
    for (int x = 52; x < 57; ++x) {
      world.setParticle(x, y, material);
      world.changeTemperature(x, y, temperature - world.getTemperature(x, y));
    }
  for (int call = 0; call < hz; ++call)
    world.update(1.0f / hz);
  const auto result = observe(world, material);
  assert(result.count == 25);
  assert(std::abs(result.volume - 25.0) < 1e-6);
  return world.captureSnapshot();
}

Result observation(const World::Snapshot &state, int material) {
  World world(128, 128);
  world.restoreSnapshot(state);
  return observe(world, material);
}
}

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  const int light = db.getId("Hydrogen"), heavy = db.getId("CarbonDioxide");
  assert(db.getMaterial(light).gasDensityRatio < 1.0f);
  assert(db.getMaterial(heavy).gasDensityRatio > 1.0f);
  const auto hydrogen = transport(light, 0.06f, 0.0f, 60);
  const auto carbon = transport(heavy, 0.06f, 0.0f, 60);
  const auto hotCarbon = transport(heavy, 0.80f, 0.0f, 60);
  const auto right = transport(heavy, 0.06f, 2.0f, 60);
  const auto h = observation(hydrogen, light);
  const auto c = observation(carbon, heavy);
  const auto hot = observation(hotCarbon, heavy);
  const auto blown = observation(right, heavy);
  std::cout << "gas centers H=" << h.y << " CO2=" << c.y << " hotCO2=" << hot.y
            << " windX=" << blown.x << " stillX=" << c.x << '\n';
  assert(h.y < 55.0);
  assert(c.y > 59.0);
  assert(hot.y < c.y - 2.0);
  assert(blown.x > c.x + 8.0);
  for (int hz : {30, 120}) {
    const auto state = transport(heavy, 0.80f, 0.0f, hz);
    assert(state.simulationSteps == hotCarbon.simulationSteps);
    for (std::size_t i = 0; i < state.grid.size(); ++i) {
      assert(state.grid[i].matId == hotCarbon.grid[i].matId);
      assert(state.grid[i].velocityX == hotCarbon.grid[i].velocityX);
      assert(state.grid[i].velocityY == hotCarbon.grid[i].velocityY);
      assert(state.grid[i].subcellX == hotCarbon.grid[i].subcellX);
      assert(state.grid[i].subcellY == hotCarbon.grid[i].subcellY);
    }
  }
  World wall(96, 96);
  wall.createLaboratory(431);
  wall.wind = 2.8f;
  const int stone = db.getId("Stone");
  for (int y = 0; y < wall.getHeight(); ++y) {
    wall.setParticle(48, y, stone);
    wall.getParticleRef(48, y).anchored = true;
  }
  for (int y = 30; y < 60; ++y) {
    wall.setParticle(46, y, heavy);
    wall.getParticleRef(46, y).velocityX = 2.0f;
    wall.getParticleRef(46, y).volume = 0.75f;
  }
  for (int tick = 0; tick < 90; ++tick)
    wall.update(1.0f / 60.0f);
  assert(observe(wall, heavy).count == 30);
  assert(std::abs(observe(wall, heavy).volume - 22.5) < 1e-6);
  for (int y = 0; y < wall.getHeight(); ++y)
    for (int x = 49; x < wall.getWidth(); ++x)
      assert(wall.getParticle(x, y).matId != heavy);
  World payload(96, 96);
  payload.createLaboratory(123);
  payload.setParticle(32, 32, heavy);
  payload.getParticleRef(32, 32).velocityX = 2.0f;
  payload.getParticleRef(32, 32).volume = 0.37f;
  payload.changeTemperature(32, 32, 0.3f - payload.getTemperature(32, 32));
  payload.update(1.0f / 60.0f);
  const auto moved = observe(payload, heavy);
  assert(moved.count == 1 && moved.x == 33.0);
  assert(std::abs(payload.getTemperature(static_cast<int>(moved.x), static_cast<int>(moved.y)) -
                  0.3f) < 1e-6f);
  assert(std::abs(moved.volume - 0.37) < 1e-6);
  World pressure(96, 96);
  pressure.createLaboratory(527);
  for (int x = 46; x <= 48; ++x)
    pressure.setParticle(x, 40, heavy);
  pressure.changeTemperature(48, 40, 0.8f);
  pressure.restoreSnapshot(pressure.captureSnapshot());
  assert(pressure.getPressure(48, 40) > pressure.getPressure(46, 40));
  pressure.update(1.0f / 60.0f);
  assert(pressure.getParticle(47, 40).matId == heavy);
  assert(pressure.getParticle(47, 40).velocityX < -0.001f);
  std::cout << "Gas buoyancy, thermal response, wind, conservation, walls and fixed-step passed\n";
}
