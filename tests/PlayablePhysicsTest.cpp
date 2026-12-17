#include "World.h"
#include "PhysicsObservations.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>

namespace {
struct Observation {
  int count = 0;
  double x = 0, y = 0, xy = 0, volume = 0;
};
Observation observe(const World &world, int material, int left, int right) {
  Observation result;
  for (const auto &p : physics_test::points(world, material)) {
    const double px = p.x, py = p.y;
    if (px < left || px >= right)
      continue;
    result.x += px;
    result.y += py;
    result.xy += px * py;
    result.volume += p.volume;
    ++result.count;
  }
  if (result.count) {
    result.x /= result.count;
    result.y /= result.count;
    result.xy = result.xy / result.count - result.x * result.y;
  }
  return result;
}
void run(int size) {
  auto &db = MaterialDB::getInstance();
  const int metal = db.getId("Metal"), water = db.getId("Water");
  World world(size, size);
  world.createPhysicsExperiment(0);
  const auto beam = observe(world, metal, 0, size / 2);
  const auto stable = observe(world, metal, size / 2, size);
  bool tilted = false;
  for (int tick = 0; tick < 60; ++tick) {
    world.update(World::fixedTimeStep());
    const auto current = observe(world, metal, 0, size / 2);
    tilted |= current.xy > 2.0 && current.y > beam.y + 1.0;
  }
  const auto after = observe(world, metal, size / 2, size);
  const auto total = observe(world, metal, 0, size);
  assert(tilted);
  assert(total.count == beam.count + stable.count);
  assert(total.volume == beam.volume + stable.volume);
  assert(after.count == stable.count);
  assert(std::abs(after.y - stable.y) < 0.25);
  assert(std::abs(after.xy) < 0.1);
  for (int tick = 0; tick < 60; ++tick)
    world.update(World::fixedTimeStep());
  const auto fallen = observe(world, metal, 0, size);
  assert(fallen.count == beam.count + stable.count);
  assert(fallen.y >
         (beam.y * beam.count + stable.y * stable.count) / (beam.count + stable.count) + 10.0);
  world.createPhysicsExperiment(1);
  const auto initialWater = observe(world, water, 0, size);
  double initialVapor = 0;
  for (float volume : world.captureSnapshot().atmosphericVapor)
    initialVapor += volume;
  for (int tick = 0; tick < 60; ++tick)
    world.update(World::fixedTimeStep());
  const auto finalWater = observe(world, water, 0, size);
  const auto downstream = observe(world, water, size / 2 + 1, size);
  double finalVapor = 0;
  for (float volume : world.captureSnapshot().atmosphericVapor)
    finalVapor += volume;
  std::cout << "balance size=" << size << " initial=" << initialWater.volume + initialVapor
            << " final=" << finalWater.volume + finalVapor
            << " delta=" << finalWater.volume + finalVapor - initialWater.volume - initialVapor
            << std::endl;
  assert(std::abs(finalWater.volume + finalVapor - initialWater.volume - initialVapor) < 0.001);
  assert(downstream.volume >= 12.0);
  world.createPhysicsExperiment(2);
  const int chamberWidth = std::min(72, (size - 18) / 3);
  const int start = (size - chamberWidth * 3) / 2;
  const int h = db.getId("Hydrogen"), c = db.getId("CarbonDioxide");
  const auto initialH = observe(world, h, start, start + chamberWidth);
  const auto initialC = observe(world, c, start + chamberWidth, start + 2 * chamberWidth);
  for (int tick = 0; tick < 60; ++tick)
    world.update(World::fixedTimeStep());
  const auto hydrogen = observe(world, h, start, start + chamberWidth);
  const auto carbon = observe(world, c, start + chamberWidth, start + 2 * chamberWidth);
  const auto heated = observe(world, c, start + 2 * chamberWidth, start + 3 * chamberWidth);
  assert(hydrogen.count == 25 && carbon.count == 25 && heated.count == 25);
  assert(hydrogen.y < initialH.y - 5.0);
  assert(carbon.y > initialC.y + 1.0);
  assert(heated.y < carbon.y - 3.0);
  std::cout << "playable size=" << size << " beamTipped=" << tilted
            << " downstream=" << downstream.volume << '/' << initialWater.volume
            << " gasY=" << hydrogen.y << ',' << carbon.y << ',' << heated.y << '\n';
}
}
int main(int argc, char **argv) {
  MaterialDB::getInstance().loadMaterials(argc > 1 ? argv[1] : "");
  MaterialDB::getInstance().loadReactions(argc > 2 ? argv[2] : "");
  for (int size : {96, 512})
    run(size);
  std::cout << "Playable physics experiment presets passed\n";
}
