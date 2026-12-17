#include "World.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
double percentile(std::vector<double> values, double rank) {
  std::sort(values.begin(), values.end());
  return values[std::max<std::size_t>(1,
                                      static_cast<std::size_t>(std::ceil(rank * values.size()))) -
                1];
}
double volume(const World &world, int material) {
  double result = 0;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      const auto p = world.getParticle(x, y);
      if (p.matId == material)
        result += p.volume;
    }
  return result;
}
struct Samples {
  std::vector<double> total, synchronize, solver, raster;
  double sum = 0;
  explicit Samples(int count) {
    total.reserve(count);
    synchronize.reserve(count);
    solver.reserve(count);
    raster.reserve(count);
  }
  void add(double milliseconds, const RigidBodySystem::Stats &stats) {
    total.push_back(milliseconds);
    synchronize.push_back(stats.synchronizeMs);
    solver.push_back(stats.solverMs);
    raster.push_back(stats.rasterMs);
    sum += milliseconds;
  }
};

void run(int width, int height, const std::string &scene, int samples) {
  std::srand(61347);
  auto &db = MaterialDB::getInstance();
  World world(width, height);
  if (world.getWidth() != width || world.getHeight() != height ||
      world.getIndex(1, 1) != width + 1 || world.inBounds(width, 0))
    throw std::runtime_error("World dimensions or linked ABI mismatch");
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.wind = 0;
  world.setGravityScale(0.70f);
  const int material = db.getId("Metal"), wall = db.getId("Wall");
  for (int y = height - 8; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      world.setParticle(x, y, wall);
      world.getParticleRef(x, y).anchored = true;
    }
  const bool large = scene == "split128" || scene == "split1152" || scene == "split9216";
  const bool massive = scene == "split9216";
  if (scene != "split32" && !large && scene != "debris128")
    throw std::runtime_error("Unknown fragmentation scene");
  const int plateWidth = massive ? 192 : large ? 96 : 64;
  const int plateHeight = massive ? 192 : large ? 48 : 32;
  const int spacing = massive || scene == "split1152" ? 2 : large ? 6 : 8;
  const int left = width / 2 - plateWidth / 2, top = height / 5;
  if (scene == "debris128") {
    for (int row = 0; row < 8; ++row)
      for (int column = 0; column < 16; ++column)
        for (int dy = 0; dy < 3; ++dy)
          for (int dx = 0; dx < 3; ++dx)
            world.setParticle(width / 2 - 64 + column * 8 + dx, top + row * 8 + dy, material);
  } else {
    for (int y = top; y < top + plateHeight; ++y)
      for (int x = left; x < left + plateWidth; ++x)
        world.setParticle(x, y, material);
  }
  constexpr float dt = World::fixedTimeStep();
  constexpr int warmup = 30;
  for (int tick = 0; tick < warmup; ++tick)
    world.update(dt);
  if (world.getSimulationSteps() != static_cast<std::uint64_t>(warmup))
    throw std::runtime_error("Missing warmup physical steps");
  const double initialVolume = volume(world, material);
  std::vector<int> cuts;
  if (scene != "debris128") {
    for (const auto &body : world.getRigidBodies().exportState()) {
      if (body.anchored || body.cells.empty() || body.cells.front().particle.matId != material)
        continue;
      float minX = body.cells.front().localX, minY = body.cells.front().localY;
      for (const auto &cell : body.cells) {
        minX = std::min(minX, cell.localX);
        minY = std::min(minY, cell.localY);
      }
      for (const auto &cell : body.cells) {
        const int x = static_cast<int>(std::lround(cell.localX - minX));
        const int y = static_cast<int>(std::lround(cell.localY - minY));
        if (x % spacing == spacing - 1 || y % spacing == spacing - 1)
          cuts.push_back(cell.gridIndex);
      }
    }
  }
  const auto before = world.getRigidBodies().stats();
  const auto editStart = Clock::now();
  double removedVolume = 0;
  for (int index : cuts) {
    const int x = index % width, y = index / width;
    const auto p = world.getParticle(x, y);
    if (p.matId != material)
      throw std::runtime_error("Cut no longer maps to its source material");
    removedVolume += p.volume;
    world.setParticle(x, y, 0);
  }
  const double editMs = elapsed(editStart);
  const double expectedVolume = initialVolume - removedVolume;
  const auto stepsBefore = world.getSimulationSteps();
  Samples timings(samples);
  std::size_t peakBodies = 0, peakShapes = 0;
  std::uint64_t peakRebuildsPerStep = 0;
  double refreshMs = 0, splitMs = 0, createMs = 0, discoverMs = 0, terrainMs = 0, matchingMs = 0,
         displacementMs = 0;
  std::size_t cellsRefreshed = 0, fragmentsCreated = 0, matchingVisits = 0;
  auto previousRebuilds = before.geometryRebuilds;
  for (int tick = 0; tick < samples; ++tick) {
    const auto start = Clock::now();
    world.update(dt);
    const double milliseconds = elapsed(start);
    const auto &stats = world.getRigidBodies().stats();
    timings.add(milliseconds, stats);
    peakBodies = std::max(peakBodies, stats.bodies);
    peakShapes = std::max(peakShapes, stats.dynamicShapes);
    peakRebuildsPerStep = std::max(peakRebuildsPerStep, stats.geometryRebuilds - previousRebuilds);
    previousRebuilds = stats.geometryRebuilds;
#ifndef MATTERBLOOM_LEGACY_PROFILE
    refreshMs += stats.refreshMs;
    splitMs += stats.splitMs;
    createMs += stats.createMs;
    discoverMs += stats.discoverMs;
    terrainMs += stats.terrainMs;
    matchingMs += stats.matchingMs;
    displacementMs += stats.displacementMs;
    cellsRefreshed += stats.cellsRefreshed;
    fragmentsCreated += stats.fragmentsCreated;
    matchingVisits += stats.matchingVisits;
#endif
  }
  const double finalVolume = volume(world, material);
  const auto after = world.getRigidBodies().stats();
  if (std::abs(finalVolume - expectedVolume) > 1e-6)
    throw std::runtime_error("Fragmentation changed material volume without an editor source");
  if (world.getSimulationSteps() - stepsBefore != static_cast<std::uint64_t>(samples))
    throw std::runtime_error("Benchmark did not execute every requested physical step");
  std::cout << width << ',' << height << ',' << scene << ",61347,60," << warmup << ',' << samples
            << ',' << editMs << ',' << timings.total.front() << ','
            << percentile(timings.total, .50) << ',' << percentile(timings.total, .95) << ','
            << percentile(timings.total, .99) << ','
            << *std::max_element(timings.total.begin(), timings.total.end()) << ','
            << timings.sum / samples << ',' << samples * 1000.0 / timings.sum << ','
            << percentile(timings.synchronize, .95) << ',' << percentile(timings.solver, .95) << ','
            << percentile(timings.raster, .95) << ',' << peakBodies << ',' << peakShapes << ','
            << after.geometryRebuilds - before.geometryRebuilds << ',' << peakRebuildsPerStep << ','
            << after.rejectedSteps - before.rejectedSteps << ',' << initialVolume << ','
            << removedVolume << ',' << finalVolume << ',' << refreshMs / samples << ','
            << splitMs / samples << ',' << createMs / samples << ',' << discoverMs / samples << ','
            << terrainMs / samples << ',' << matchingMs / samples << ',' << displacementMs / samples
            << ',' << cellsRefreshed << ',' << fragmentsCreated << ',' << matchingVisits
            << std::endl;
}
}

int main(int argc, char **argv) {
  try {
    auto &db = MaterialDB::getInstance();
    db.loadMaterials("");
    db.loadReactions("");
    const int width = argc > 1 ? std::stoi(argv[1]) : 512;
    const int height = argc > 2 ? std::stoi(argv[2]) : 512;
    const std::string scene = argc > 3 ? argv[3] : "split128";
    const int samples = argc > 4 ? std::stoi(argv[4]) : 180;
    if (width < 256 || height < 256 || width > 1024 || height > 1024 || samples < 1 ||
        samples > 1200)
      throw std::runtime_error("Bounds: dimensions256-1024, samples1-1200");
    std::cout
        << std::fixed << std::setprecision(6)
        << "width,height,scene,seed,hz,warmup,samples,edit_ms,first_step_ms,p50_ms,p95_ms,p99_ms,"
           "max_ms,mean_ms,steps_per_second,rigid_sync_p95_ms,rigid_solver_p95_ms,rigid_raster_p95_"
           "ms,peak_bodies,peak_dynamic_shapes,geometry_rebuilds,peak_rebuilds_per_step,rejected_"
           "steps,initial_volume,editor_removed_volume,final_volume,refresh_mean_ms,split_mean_ms,"
           "create_mean_ms,discover_mean_ms,terrain_mean_ms,matching_mean_ms,displacement_mean_ms,"
           "cells_refreshed,fragments_created,matching_visits\n";
    run(width, height, scene, samples);
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
