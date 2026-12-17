#include "World.h"
#include "Units.h"
#include "LiquidMixture.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
struct Observation {
  double water = 0, granite = 0, waterBudget = 0, rockY = 0, energy = 0, crestVolume = 0,
         potentialUncertainty = 0;
  double upward = 0, maxSpeed = 0;
};
Observation observe(const World &world, int surface) {
  const auto &db = MaterialDB::getInstance();
  const int water = db.getId("Water"), granite = db.getId("Granite"), steam = db.getId("Steam");
  Observation result;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      const auto p = world.getParticle(x, y);
      if (!p.matId)
        continue;
      assert(std::isfinite(p.volume) && p.volume > 0 && p.volume <= 1.00001f);
      assert(std::isfinite(p.velocityX) && std::isfinite(p.velocityY));
      if (p.matId == water || p.matId == steam)
        result.waterBudget += p.volume;
      if (p.matId != water && p.matId != granite)
        continue;
      const double vx = p.velocityX * Units::CellMeters * Units::SimulationHz;
      const double vy = p.velocityY * Units::CellMeters * Units::SimulationHz;
      const double mass = db.getMaterial(p.matId).density * 1000. * Units::CellMeters *
                          Units::CellMeters * p.volume;
      result.energy +=
          mass * (.5 * (vx * vx + vy * vy) +
                  9.81 * .7 * Units::CellMeters * (world.getHeight() - 1 - y - p.subcellY));
      result.maxSpeed = std::max(result.maxSpeed, std::hypot(vx, vy));
      if (p.matId == water) {
        result.potentialUncertainty +=
            mass * .5 * (1 - std::clamp(p.volume, 0.f, 1.f)) * Units::CellMeters * 9.81 * .7;
        result.water += p.volume;
        result.upward = std::max(result.upward, -vy);
        if (y < surface - 6)
          result.crestVolume += p.volume;
      } else {
        result.granite += p.volume;
        result.rockY += (y + p.subcellY) * p.volume;
      }
    }
  if (result.granite > 0)
    result.rockY /= result.granite;
  const auto snapshot = world.captureSnapshot();
  for (float volume : snapshot.atmosphericVapor)
    result.waterBudget += volume;
  for (float volume : snapshot.atmosphericCloud)
    result.waterBudget += volume;
  return result;
}
void mixedImpact() {
  auto &db = MaterialDB::getInstance();
  const LiquidMixture mixture(db);
  const int water = db.getId("Water"), oil = db.getId("Oil"), granite = db.getId("Granite");
  World world(128, 128);
  world.createPhysicsExperiment(4, 719);
  world.setGravityScale(.7f);
  const int surface = 128 - 12 - 32;
  for (int y = surface; y < surface + 6; ++y)
    for (int x = 0; x < 128; ++x)
      if (world.getParticle(x, y).matId == water)
        world.setParticle(x, y, oil);
  auto budget = [&] {
    std::array<double, 5> result{};
    for (int y = 0; y < 128; ++y)
      for (int x = 0; x < 128; ++x) {
        const auto p = world.getParticle(x, y);
        result[0] += mixture.componentVolume(p, water);
        result[1] += mixture.componentVolume(p, oil);
        if (p.matId == granite)
          result[2] += p.volume;
        if (mixture.mixed(p))
          result[3] += p.volume;
        if (p.matId == db.getId("Steam"))
          result[0] += p.volume;
        if ((p.matId == water || p.matId == oil || mixture.mixed(p)) && y < surface - 1)
          result[4] += p.volume;
      }
    const auto state = world.captureSnapshot();
    for (float volume : state.atmosphericVapor)
      result[0] += volume;
    for (float volume : state.atmosphericCloud)
      result[0] += volume;
    return result;
  };
  const auto initial = budget();
  double mixed = 0, crest = 0;
  for (int step = 0; step < 120; ++step) {
    world.update(World::fixedTimeStep());
    const auto now = budget();
    assert(std::abs(now[0] - initial[0]) < .02 && std::abs(now[1] - initial[1]) < .02 &&
           std::abs(now[2] - initial[2]) < 1e-6);
    assert(world.getRigidBodies().stats().rejectedSteps == 0);
    mixed = std::max(mixed, now[3]);
    crest = std::max(crest, now[4]);
  }
  std::cout << "Mixed water/oil impact mixed_volume=" << mixed << " crest_volume=" << crest << '\n';
  assert(mixed > 1 && crest > .05);
}
}

int main() {
  std::cout << std::unitbuf;
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  std::srand(719);
  World world(256, 192);
  world.createPhysicsExperiment(4, 719);
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.rainEnabled = false;
  world.wind = 0;
  world.setGravityScale(.7f);
  const int surface = world.getHeight() - 12 - std::min(56, world.getHeight() / 4);
  const auto initial = observe(world, surface);
  const double floatingBudget = initial.energy * 1e-6;
  double peakEnergy = initial.energy, peakUpward = 0, peakSpeed = 0, peakCrest = 0,
         maxRockY = initial.rockY, maxWaterError = 0, peakUncertainty = 0;
  for (int tick = 0; tick < 240; ++tick) {
    try {
      world.update(World::fixedTimeStep());
    } catch (const std::exception &error) {
      std::cerr << "splash tick=" << tick << " " << error.what() << '\n';
      return 1;
    }
    const auto current = observe(world, surface);
    peakEnergy = std::max(peakEnergy, current.energy);
    peakUpward = std::max(peakUpward, current.upward);
    peakSpeed = std::max(peakSpeed, current.maxSpeed);
    peakCrest = std::max(peakCrest, current.crestVolume);
    maxRockY = std::max(maxRockY, current.rockY);
    maxWaterError = std::max(maxWaterError, std::abs(current.waterBudget - initial.waterBudget));
    peakUncertainty = std::max(peakUncertainty, current.potentialUncertainty);

    const double energyLimit = initial.energy + initial.potentialUncertainty +
                               current.potentialUncertainty + floatingBudget;
    if (current.energy > energyLimit)
      std::cerr << "splash energy violation tick=" << tick + 1 << " initial=" << initial.energy
                << " current=" << current.energy << " limit=" << energyLimit
                << " centroid_uncertainty=" << current.potentialUncertainty << std::endl;
    assert(current.energy <= energyLimit);
    assert(std::abs(current.granite - initial.granite) < 1e-6);
    assert(world.getRigidBodies().stats().rejectedSteps == 0);
    if (tick % 30 == 29)
      std::cout << "splash tick=" << tick + 1 << " rockY=" << current.rockY
                << " upward=" << current.upward << " crestVolume=" << current.crestVolume
                << " energyRatio=" << current.energy / initial.energy
                << " waterError=" << maxWaterError << '\n';
  }
  std::cout << "splash peak: energyRatio=" << peakEnergy / initial.energy
            << " upward=" << peakUpward << " speed=" << peakSpeed << " crestVolume=" << peakCrest
            << " rockY=" << maxRockY << " waterError=" << maxWaterError
            << " maxCentroidUncertainty=" << peakUncertainty << '\n';
  assert(world.getSimulationSteps() == 240);
  assert(maxWaterError < .02);
  assert(maxRockY > surface);
  assert(peakCrest > .25 && peakUpward > .05);
  mixedImpact();
  std::cout << "Integrated stone impact preserves volume and produces bounded physical waves\n";
}
