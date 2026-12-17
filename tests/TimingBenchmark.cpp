#include "World.h"
#include "SandboxObjects.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
double secondsNow() {
#ifdef _WIN32
  static const double frequency = [] {
    LARGE_INTEGER value;
    QueryPerformanceFrequency(&value);
    return static_cast<double>(value.QuadPart);
  }();
  LARGE_INTEGER value;
  QueryPerformanceCounter(&value);
  return static_cast<double>(value.QuadPart) / frequency;
#else
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

double percentile(std::vector<double> values, double fraction) {
  std::sort(values.begin(), values.end());
  const auto rank = static_cast<std::size_t>(std::ceil(fraction * values.size()));
  return values[std::max<std::size_t>(1, rank) - 1];
}

void run(int width, int height, const std::string &scene, int warmup, int samples) {
  if (width < 64 || height < 64 || width > 1024 || height > 1024 || warmup < 0 || samples < 1 ||
      samples > 1200)
    throw std::runtime_error("Invalid benchmark dimensions or sample count");
  std::srand(12345);
  auto &db = MaterialDB::getInstance();
  World world(width, height);
  if (world.getWidth() != width || world.getHeight() != height ||
      world.getIndex(1, 1) != width + 1 || world.inBounds(width, 0))
    throw std::runtime_error("World dimensions or linked ABI mismatch");
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.wind = 0.0f;
  const int stone = db.getId("Stone");
  const int water = db.getId("Water");
  if (scene == "prefabs") {
    world.createLaboratory(12345);
    world.setGravityScale(.7f);
    int column = 0;
    for (const auto kind : {SandboxObjects::Kind::Bottle, SandboxObjects::Kind::Vase,
                            SandboxObjects::Kind::Hammer, SandboxObjects::Kind::Table}) {
      const auto stamp = SandboxObjects::makeStamp(kind);
      for (int row = 0; row < 3; ++row)
        if (!Construction::pasteAtomic(world, stamp,
                                       {width / 2 - 80 + column * 40, height - 100 - row * 35}))
          throw std::runtime_error("Cannot arrange prefab benchmark");
      ++column;
    }
  } else if (scene == "dense") {
    for (int y = height / 3; y < height; ++y)
      for (int x = 0; x < width; ++x)
        world.setParticle(x, y, stone);
  } else if (scene == "fluids") {
    for (int y = height - 8; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        world.setParticle(x, y, stone);
        world.getParticleRef(x, y).anchored = true;
      }
    for (int y = height / 3; y < height / 2; ++y)
      for (int x = width / 4; x < width * 3 / 4; ++x)
        world.setParticle(x, y, water);
  } else if (scene == "representative") {
    world.createPhysicsExperiment(1, 12345);
    for (int row = 0; row < 8; ++row)
      for (int column = 0; column < 16; ++column)
        for (int dy = 0; dy < 3; ++dy)
          for (int dx = 0; dx < 3; ++dx)
            world.setParticle(width / 2 - 64 + column * 8 + dx, height / 8 + row * 5 + dy,
                              db.getId("Metal"));
  } else if (scene == "gases") {
    for (int y = height / 3; y < height / 2; y += 2)
      for (int x = width / 4; x < width * 3 / 4; x += 2)
        world.setParticle(x, y, db.getId("CarbonDioxide"));
  } else if (scene == "rigid") {
    for (int row = 0; row < 4; ++row)
      for (int column = 0; column < 8; ++column)
        for (int dy = 0; dy < 4; ++dy)
          for (int dx = 0; dx < 8; ++dx)
            world.setParticle(width / 2 - 64 + column * 16 + dx, height / 4 + row * 12 + dy,
                              db.getId("Metal"));
  } else if (scene != "empty") {
    throw std::runtime_error("Unknown scene");
  }
  constexpr float dt = 1.0f / 60.0f;
  for (int step = 0; step < warmup; ++step)
    world.update(dt);
  if (world.getSimulationSteps() != static_cast<std::uint64_t>(warmup))
    throw std::runtime_error("Missing warmup physical steps");
  std::vector<double> timings;
  std::vector<double> synchronization, rigidSolver, rigidRaster;
  timings.reserve(samples);
  double total = 0;
  double liquidSubsteps = 0, pressureIterations = 0;
  double liquidPreparation = 0, liquidPressure = 0, liquidAdvection = 0, liquidCapacity = 0;
  std::size_t liquidActivePeak = 0, capacityVisits = 0;
  float maxLiquidVelocity = 0;
  const auto rigidBefore = world.getRigidBodies().stats();
  const auto stepsBefore = world.getSimulationSteps();
  synchronization.reserve(samples);
  rigidSolver.reserve(samples);
  rigidRaster.reserve(samples);
  World::StepTimings cost;
  for (int step = 0; step < samples; ++step) {
    const double start = secondsNow();
    world.update(dt);
    const double elapsed = (secondsNow() - start) * 1000.0;
    timings.push_back(elapsed);
    total += elapsed;
    const auto &liquid = world.getLiquidSolver().stats();
    liquidSubsteps += liquid.substeps;
    pressureIterations += liquid.pressureIterations;
    liquidActivePeak = std::max(liquidActivePeak, liquid.activeCells);
#ifndef MATTERBLOOM_LEGACY_PROFILE
    liquidPreparation += liquid.preparationMs;
    liquidPressure += liquid.pressureMs;
    liquidAdvection += liquid.advectionMs;
    liquidCapacity += liquid.capacityMs;
    capacityVisits += liquid.capacityVisits;
    maxLiquidVelocity = std::max(maxLiquidVelocity, liquid.maxVelocity);
#endif
    const auto &rigid = world.getRigidBodies().stats();
    synchronization.push_back(rigid.synchronizeMs);
    rigidSolver.push_back(rigid.solverMs);
    rigidRaster.push_back(rigid.rasterMs);
    const auto &stepCost = world.getStepTimings();
    cost.environmentMs += stepCost.environmentMs;
    cost.structuresMs += stepCost.structuresMs;
    cost.transportMs += stepCost.transportMs;
    cost.fieldsMs += stepCost.fieldsMs;
  }
  const auto physicalSteps = world.getSimulationSteps() - stepsBefore;
  if (physicalSteps != static_cast<std::uint64_t>(samples))
    throw std::runtime_error("Missing physical steps");
  const auto rigidAfter = world.getRigidBodies().stats();
  double vapor = 0;
  const auto snapshot = world.captureSnapshot();
  for (float amount : snapshot.atmosphericVapor)
    vapor += amount;
  std::cout << width << ',' << height << ',' << scene << ",12345,60," << warmup << ',' << samples
            << ',' << percentile(timings, 0.50) << ',' << percentile(timings, 0.95) << ','
            << percentile(timings, 0.99) << ',' << total / samples << ','
            << world.getStats().particles << ',' << world.elapsedTime << ','
            << physicalSteps * 1000.0 / total << ',' << cost.environmentMs / samples << ','
            << cost.structuresMs / samples << ',' << cost.transportMs / samples << ','
            << cost.fieldsMs / samples << ',' << liquidSubsteps / samples << ','
            << pressureIterations / samples << ',' << liquidPreparation / samples << ','
            << liquidPressure / samples << ',' << liquidAdvection / samples << ','
            << liquidCapacity / samples << ',' << maxLiquidVelocity << ',' << capacityVisits << ','
            << liquidActivePeak << ',' << percentile(synchronization, .95) << ','
            << percentile(rigidSolver, .95) << ',' << percentile(rigidRaster, .95) << ','
            << rigidAfter.geometryRebuilds - rigidBefore.geometryRebuilds << ','
            << rigidAfter.rejectedSteps - rigidBefore.rejectedSteps << ',' << rigidAfter.bodies
            << ',' << rigidAfter.dynamicShapes << ',' << world.getLiquidSolver().stats().totalVolume
            << ',' << vapor << ',' << physicalSteps << std::endl;
}
}

int main(int argc, char **argv) {
  try {
    auto &db = MaterialDB::getInstance();
    db.loadMaterials("");
    db.loadReactions("");
    std::cout
        << std::fixed << std::setprecision(6)
        << "width,height,scene,seed,hz,warmup,samples,p50_ms,p95_ms,p99_ms,mean_ms,particles,sim_"
           "seconds,steps_per_second,environment_ms,structures_ms,transport_ms,fields_ms,liquid_"
           "substeps,pressure_iterations,liquid_preparation_ms,liquid_pressure_ms,liquid_advection_"
           "ms,liquid_capacity_ms,liquid_max_velocity,capacity_visits,liquid_active_peak,rigid_"
           "sync_p95_ms,rigid_solver_p95_ms,rigid_raster_p95_ms,rigid_geometry_rebuilds,rigid_"
           "rejected_steps,rigid_bodies,dynamic_shapes,liquid_volume,vapor_volume,physical_steps\n";
    if (argc >= 4) {
      run(std::stoi(argv[1]), std::stoi(argv[2]), argv[3], argc > 4 ? std::stoi(argv[4]) : 30,
          argc > 5 ? std::stoi(argv[5]) : 180);
      return 0;
    }
    for (const auto &size : {std::pair<int, int>{512, 512}, {1024, 768}})
      for (const std::string scene : {"empty", "dense", "fluids"})
        run(size.first, size.second, scene, 30, 180);
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
