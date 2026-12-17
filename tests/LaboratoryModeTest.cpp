#include "World.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  World world(128, 96);
  assert(world.getEnvironment() == World::Environment::Laboratory);
  assert(!world.dayNightEnabled && !world.automaticWeather && !world.rainEnabled &&
         world.wind == 0);
  world.createLaboratory();
  const int wall = db.getId("Wall");
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      const auto p = world.getParticle(x, y);
      const bool boundary = x < 5 || x >= world.getWidth() - 5 || y >= world.getHeight() - 8;
      assert(p.matId == (boundary ? wall : 0));
      if (boundary)
        assert(p.anchored);
    }
  world.rainEnabled = true;
  world.automaticWeather = true;
  world.dayNightEnabled = true;
  world.cloudiness = .9f;
  world.daylight = .61f;
  const float phase = world.timeOfDay;
  for (int step = 0; step < 120; ++step)
    world.update(World::fixedTimeStep());
  assert(world.getEnvironment() == World::Environment::Laboratory);
  assert(!world.rainEnabled && !world.automaticWeather && !world.dayNightEnabled);
  assert(world.cloudiness == 0 && world.getRainIntensity() == 0 && world.getStormIntensity() == 0);
  assert(world.timeOfDay == phase && world.daylight == .61f);
  for (int y = 0; y < world.getHeight() - 8; ++y)
    for (int x = 5; x < world.getWidth() - 5; ++x)
      assert(world.getParticle(x, y).matId == 0);

  const int water = db.getId("Water");
  for (int y = 20; y < 24; ++y)
    for (int x = 60; x < 64; ++x) {
      world.setParticle(x, y, water);
      world.changeTemperature(x, y, .2f - world.getTemperature(x, y));
    }
  double volume = 0, initialY = 0;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      const auto p = world.getParticle(x, y);
      if (p.matId == water) {
        volume += p.volume;
        initialY += y * p.volume;
      }
    }
  assert(volume == 16);
  initialY /= volume;
  for (int step = 0; step < 24; ++step)
    world.update(World::fixedTimeStep());
  double finalVolume = 0, finalY = 0;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      const auto p = world.getParticle(x, y);
      if (p.matId == water) {
        finalVolume += p.volume;
        finalY += y * p.volume;
      }
    }
  assert(finalVolume > 15 && finalVolume <= 16.001);
  assert(finalY / finalVolume > initialY + 1);
  assert(world.getSimulationSteps() == 144);
  assert(std::isfinite(world.getTemperature(60, 30)));
  std::cout << "Laboratory boundaries, fixed lighting, disabled climate and active liquid physics "
               "passed\n";
}
