#include "LiquidSolver.h"
#include "MaterialDB.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <vector>
#include <cmath>

int main(int argc, char **argv) {
  const int w = argc > 1 ? std::stoi(argv[1]) : 512, h = argc > 2 ? std::stoi(argv[2]) : 512;
  const int ticks = argc > 3 ? std::stoi(argv[3]) : 60;
  if (w < 64 || h < 64 || w > 1024 || h > 1024 || ticks < 1)
    return 2;
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  std::vector<Particle> grid(w * h);
  std::vector<float> heat(w * h, .1f), humidity(w * h, .2f), food(w * h, .7f), soil(w * h, .05f);
  for (int y = h / 3; y < h / 2; ++y)
    for (int x = w / 4; x < w * 3 / 4; ++x) {
      auto &p = grid[y * w + x];
      p.matId = db.getId("Water");
      p.color = db.getMaterial(p.matId).baseColor;
      p.velocityX = static_cast<float>((x * 13 + y * 7) % 17 - 8) * .001f;
      p.velocityY = static_cast<float>((x * 3 + y * 11) % 13 - 6) * .001f;
      heat[y * w + x] += (x % 11) * .002f;
    }
  for (int x = 0; x < w; ++x)
    grid[(h - 1) * w + x].matId = db.getId("Wall");
  LiquidSolver solver;
  std::vector<double> times;
  double prep = 0, pressure = 0, advection = 0;
  int iterations = 0, substeps = 0;
  for (int tick = 0; tick < ticks; ++tick) {
    const auto begin = std::chrono::steady_clock::now();
    solver.step(w, h, grid, heat, humidity, food, soil, .7f);
    times.push_back(
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin)
            .count());
    prep += solver.stats().preparationMs;
    pressure += solver.stats().pressureMs;
    advection += solver.stats().advectionMs;
    iterations += solver.stats().pressureIterations;
    substeps += solver.stats().substeps;
  }
  std::uint64_t hash = 1469598103934665603ULL;
  int subnormalVolumes = 0, subnormalVelocities = 0;
  std::ofstream state;
  if (argc > 4)
    state.open(argv[4], std::ios::binary);
  auto append = [&](std::uint32_t value) {
    for (int byte = 0; byte < 4; ++byte) {
      hash ^= (value >> (byte * 8)) & 255;
      hash *= 1099511628211ULL;
    }
    if (state)
      state.write(reinterpret_cast<const char *>(&value), 4);
  };
  for (int i = 0; i < w * h; ++i) {
    subnormalVolumes += std::fpclassify(grid[i].volume) == FP_SUBNORMAL;
    subnormalVelocities += std::fpclassify(grid[i].velocityX) == FP_SUBNORMAL ||
                           std::fpclassify(grid[i].velocityY) == FP_SUBNORMAL;
    append(static_cast<std::uint32_t>(grid[i].matId));
    for (float f : {grid[i].volume, grid[i].velocityX, grid[i].velocityY, heat[i], humidity[i],
                    food[i], soil[i]}) {
      std::uint32_t bits;
      std::memcpy(&bits, &f, 4);
      append(bits);
    }
  }
  double mean = 0;
  for (double t : times)
    mean += t / times.size();
  std::sort(times.begin(), times.end());
  std::cerr << "subnormal_volumes=" << subnormalVolumes
            << " subnormal_velocities=" << subnormalVelocities << '\n';
  std::cout << std::fixed << std::setprecision(6)
            << "width,height,ticks,p50_ms,p95_ms,mean_ms,preparation_ms,pressure_ms,advection_ms,"
               "iterations,substeps,volume,hash\n"
            << w << ',' << h << ',' << ticks << ',' << times[times.size() / 2] << ','
            << times[(times.size() - 1) * 95 / 100] << ',' << mean << ',' << prep / ticks << ','
            << pressure / ticks << ',' << advection / ticks << ',' << iterations << ',' << substeps
            << ',' << solver.stats().totalVolume << ',' << hash << '\n';
}
