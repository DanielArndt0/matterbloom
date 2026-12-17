#include "SandboxValidation.h"
#include "TempPaths.h"
#include <cassert>
#include <iostream>
double exposedLiquid(float speed) {
  const auto &db = MaterialDB::getInstance();
  const int water = db.getId("Water");
  std::vector<Particle> grid(64 * 64);
  std::vector<float> temperature(grid.size(), .06f), humidity(grid.size()), nutrients(grid.size()),
      soil(grid.size());
  for (int y = 32; y < 36; ++y)
    for (int x = 25; x < 39; ++x) {
      auto &p = grid[y * 64 + x];
      p.matId = water;
      p.color = db.getMaterial(water).baseColor;
    }
  WindField wind;
  LiquidSolver solver;
  for (int step = 0; step < 60; ++step) {
    wind.step(64, 64, grid, temperature, speed, 1.f / 60, step / 60.f);
    solver.step(64, 64, grid, temperature, humidity, nutrients, soil, 0, 1.f / 60, &wind);
  }
  double volume = 0, momentum = 0;
  for (const auto &p : grid)
    if (p.matId) {
      volume += p.volume;
      momentum += p.volume * p.velocityX;
    }
  assert(std::abs(volume - 56) < 1e-3);
  return momentum;
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  World world(128, 96);
  const auto path = testTempFile("sandbox-integrated.mbw");
  const double right = exposedLiquid(100), left = exposedLiquid(-100);
  std::cout << "Exposed liquid momentum " << left << " / " << right << '\n';
  assert(right > .001 && left < -.001);
  assert(validateSandbox(world, path, std::cout));
  std::filesystem::remove(path);
}
