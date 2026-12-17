#include "../src/WindField.h"
#include "../src/MaterialDB.h"
#include <cmath>
#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
struct Scene {
  static constexpr int width = 128, height = 96;
  std::vector<Particle> grid = std::vector<Particle>(width * height);
  std::vector<float> temperature = std::vector<float>(width * height, .06f);
  void wall(int left, int top, int right, int bottom) {
    for (int y = top; y < bottom; ++y)
      for (int x = left; x < right; ++x)
        grid[y * width + x].matId = 3;
  }
  void run(WindField &field, float ambient, int ticks = 180) {
    for (int i = 0; i < ticks; ++i)
      field.step(width, height, grid, temperature, ambient, 1.f / 60, i / 60.f);
  }
};
}

int main(int argc, char **argv) {
  try {
    MaterialDB::getInstance().loadMaterials("");
    if (argc > 1 && std::string(argv[1]) == "--benchmark") {
      for (auto size : {std::pair<int, int>{512, 512}, {1024, 768}})
        for (int scene = 0; scene < 3; ++scene) {
          const int w = size.first, h = size.second;
          std::vector<Particle> cells(w * h);
          std::vector<float> temperatures(w * h, .06f);
          WindField wind;
          std::vector<double> samples;
          for (int y = h / 3; y < h; ++y)
            for (int x = 0; x < w; ++x) {
              if (scene == 1 && x % 32 < 20)
                cells[y * w + x].matId = 3;
              if (scene == 2)
                cells[y * w + x].matId = 2;
            }
          for (int i = 0; i < 80; ++i) {
            wind.step(w, h, cells, temperatures, 30, 1.f / 60, i / 60.f);
            if (i >= 20)
              samples.push_back(wind.stats().stepMs);
          }
          std::sort(samples.begin(), samples.end());
          std::cout << w << 'x' << h << ' '
                    << (scene == 0   ? "empty"
                        : scene == 1 ? "dense"
                                     : "liquid")
                    << " wind-only p50=" << samples[30] << "ms p95=" << samples[57] << "ms\n";
        }
      return 0;
    }
    Scene empty;
    WindField quiet;
    empty.run(quiet, 0, 30);
    for (auto v : quiet.velocities())
      require(v.x == 0 && v.y == 0, "Still air gained energy");
    require(quiet.stats().quietFixedPoint && !quiet.stats().geometryRebuilt,
            "Quiet field did not reuse exact equilibrium");
    empty.wall(60, 40, 64, 45);
    empty.run(quiet, 0, 1);
    require(quiet.stats().geometryRebuilt, "Changed obstacle mask did not invalidate geometry");
    empty.run(quiet, 0, 1);
    require(!quiet.stats().geometryRebuilt, "Stable obstacle geometry rebuilt");
    empty.grid[40 * Scene::width + 60].volume = .49f;
    empty.run(quiet, 0, 1);
    require(quiet.stats().geometryRebuilt,
            "Partial-volume obstacle change did not invalidate faces");
    empty = Scene{};
    quiet.reset();
    empty.run(quiet, 0, 1);
    WindField right, left;
    empty.run(right, 30);
    empty.run(left, -30);
    require(right.sample(64, 48).x > 20 && left.sample(64, 48).x < -20, "Ambient direction lost");
    require(std::abs(right.sample(64, 48).x + left.sample(64, 48).x) < .001f,
            "Wind direction asymmetric");

    Scene barrier;
    barrier.wall(62, 0, 65, 96);
    WindField divided;
    barrier.run(divided, 30);
    require(divided.sample(63, 48).x == 0 && divided.sample(63, 48).y == 0,
            "Wind inside solid wall");
    Scene sealed;
    sealed.wall(38, 22, 91, 25);
    sealed.wall(38, 70, 91, 73);
    sealed.wall(38, 22, 41, 73);
    sealed.wall(88, 22, 91, 73);
    WindField sheltered;
    sealed.run(sheltered, 30);
    auto interior = sheltered.sample(64, 48);
    require(std::hypot(interior.x, interior.y) < .001f, "Wind crossed sealed vessel");
    require(sheltered.sample(16, 48).x > 10, "Closed vessel stopped exterior wind");

    Scene wake;
    wake.wall(56, 24, 59, 72);
    WindField shadow;
    wake.run(shadow, 30);
    auto upstream = shadow.sample(40, 48), downstream = shadow.sample(68, 48),
         around = shadow.sample(64, 12);
    std::cout << "wake " << upstream.x << ' ' << downstream.x << " around " << around.x << ' '
              << around.y << '\n';
    require(downstream.x < upstream.x * .85f, "Obstacle has no sheltered wake");
    require(around.x > 0, "Obstacle blocked bypass airflow");

    Scene hot;
    hot.wall(56, 64, 72, 68);
    for (int y = 64; y < 68; ++y)
      for (int x = 56; x < 72; ++x)
        hot.temperature[y * Scene::width + x] = .9f;
    WindField convection;
    hot.run(convection, 0);
    auto plume = convection.sample(64, 52);
    std::cout << "plume " << plume.x << ' ' << plume.y << '\n';
    require(plume.y < -.001f, "Heated material did not create rising air");
    quiet.addImpulse(64, 48, 24, 1, -1, 40);
    require(quiet.sample(64, 48).x > 0 && quiet.sample(64, 48).y < 0,
            "Local impulse direction lost");
    const auto saved = quiet.velocities();
    WindField loaded;
    require(loaded.restore(128, 96, saved), "Valid snapshot rejected");
    require(std::abs(loaded.sample(64, 48).x - quiet.sample(64, 48).x) < 1e-5f,
            "Snapshot changed field");
    auto invalid = saved;
    invalid[0].x = std::numeric_limits<float>::quiet_NaN();
    require(!loaded.restore(128, 96, invalid), "Nonfinite snapshot accepted");
    for (auto v : convection.velocities())
      require(std::isfinite(v.x) && std::isfinite(v.y) && std::abs(v.x) <= 200 &&
                  std::abs(v.y) <= 200,
              "Unbounded field");
    require(loaded.sample(-1, 0).x == 0, "Outside sample nonzero");
    loaded.reset();
    require(loaded.velocities().empty(), "Reset retained wind");
    std::cout << "Wind field regressions passed\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
