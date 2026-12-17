#include "World.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
double nowSeconds() {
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
  assert(!values.empty());
  std::sort(values.begin(), values.end());
  return values[static_cast<std::size_t>(std::ceil(fraction * values.size())) - 1];
}

int topOfPlate(const World &world, int concrete) {
  for (int y = 0; y < 100; ++y)
    if (world.getParticle(64, y).matId == concrete)
      return y;
  return -1;
}

void run(int width, int height, bool dense) {
  auto &db = MaterialDB::getInstance();
  const int concrete = db.getId("Concrete");
  const int stone = db.getId("Stone");
  constexpr int replays = 30;
  constexpr int steps = 6;
  std::vector<double> tickTimes, motionTimes, replayTimes;
  int finalTop = -1;
  float finalVelocity = 0;
  std::size_t expectedMass = 200;
  if (dense)
    expectedMass += static_cast<std::size_t>(width) * (height - height / 2);
  for (int replay = 0; replay < replays; ++replay) {
    std::srand(12345);
    World world(width, height);
    world.automaticWeather = false;
    world.dayNightEnabled = false;
    world.wind = 0;
    if (dense)
      for (int y = height / 2; y < height; ++y)
        for (int x = 0; x < width; ++x)
          world.setParticle(x, y, stone);
    for (int y = 20; y < 30; ++y)
      for (int x = 64; x < 84; ++x)
        world.setParticle(x, y, concrete);
    double replayMs = 0;
    for (int step = 0; step < steps; ++step) {
      const int beforeY = topOfPlate(world, concrete);
      const double start = nowSeconds();
      world.update(1.0f / 60.0f);
      const double elapsed = (nowSeconds() - start) * 1000.0;
      replayMs += elapsed;
      tickTimes.push_back(elapsed);
      if (topOfPlate(world, concrete) != beforeY)
        motionTimes.push_back(elapsed);
    }
    replayTimes.push_back(replayMs);
    assert(world.getStats().particles == expectedMass);
    const int top = topOfPlate(world, concrete);
    assert(top >= 20 && top + 10 < height / 2);
    if (replay == 0) {
      finalTop = top;
      finalVelocity = world.getParticle(64, top).velocityY;
    } else {
      assert(top == finalTop);
      assert(world.getParticle(64, top).velocityY == finalVelocity);
    }
  }
  std::cout << width << ',' << height << ',' << (dense ? "dense+plate" : "plate") << ",12345,60,"
            << replays << ',' << steps << ',' << expectedMass << ',' << finalTop << ','
            << finalVelocity << ',' << motionTimes.size() << ',' << percentile(tickTimes, 0.5)
            << ',' << percentile(tickTimes, 0.95) << ',' << percentile(tickTimes, 0.99) << ','
            << percentile(motionTimes, 0.5) << ',' << percentile(motionTimes, 0.95) << ','
            << percentile(replayTimes, 0.5) << ',' << percentile(replayTimes, 0.95) << std::endl;
}
}

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  std::cout << std::fixed << std::setprecision(6)
            << "width,height,scene,prng_seed,hz,replays,steps_per_replay,particles,final_top_y,"
               "final_vy,motion_samples,tick_p50_ms,tick_p95_ms,tick_p99_ms,motion_step_p50_ms,"
               "motion_step_p95_ms,replay_p50_ms,replay_p95_ms\n";
  for (const auto &size : {std::pair<int, int>{512, 512}, {1024, 768}})
    for (bool dense : {false, true})
      run(size.first, size.second, dense);
}
