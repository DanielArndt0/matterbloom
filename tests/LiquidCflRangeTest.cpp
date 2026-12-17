#include "LiquidSolver.h"
#include "MaterialDB.h"
#include "Units.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void coupledSpeedRange(int material, float volume) {
  constexpr int width = 256, height = 48;
  std::vector<Particle> grid(width * height);
  std::array<std::vector<float>, 4> fields;
  for (auto &f : fields)
    f.assign(grid.size(), .31f);
  auto &p = grid[24 * width + 40];
  p.matId = material;
  p.volume = volume;
  p.velocityX = 400 / (Units::CellMeters * Units::SimulationHz);
  const double initialEnergy = .5 * volume * p.velocityX * p.velocityX;
  LiquidSolver solver;
  solver.step(width, height, grid, fields[0], fields[1], fields[2], fields[3], 0);
  assert(solver.stats().substeps > 128 && solver.stats().substeps <= LiquidSolver::maximumSubsteps);
  double amount = 0, energy = 0;
  for (std::size_t i = 0; i < grid.size(); ++i)
    if (grid[i].matId) {
      const auto &q = grid[i];
      assert(q.matId == material && q.volume > 0 && q.volume <= 1);
      assert(std::isfinite(q.velocityX) && std::isfinite(q.velocityY));
      amount += q.volume;
      energy += .5 * q.volume * (q.velocityX * q.velocityX + q.velocityY * q.velocityY);
      assert(std::abs(fields[0][i] - .31f) < 1e-5f);
    }
  assert(std::abs(amount - volume) <= volume * 5e-5);
  assert(energy <= initialEnergy * (1 + 1e-4));
  std::cout << "400m/s material=" << material << " volume=" << volume
            << " substeps=" << solver.stats().substeps << " conserved=" << amount
            << " energy=" << initialEnergy << " -> " << energy << '\n';
}
void unsupportedRange() {
  constexpr int width = 16, height = 16;
  for (float velocity : {600.f, std::numeric_limits<float>::max()}) {
    std::vector<Particle> grid(width * height);
    std::array<std::vector<float>, 4> fields;
    for (auto &f : fields)
      f.resize(grid.size());
    auto &p = grid[8 * width + 8];
    p.matId = MaterialDB::getInstance().getId("Water");
    p.velocityX = velocity / (Units::CellMeters * Units::SimulationHz);
    const auto before = grid;
    LiquidSolver solver;
    bool rejected = false;
    try {
      solver.step(width, height, grid, fields[0], fields[1], fields[2], fields[3], 0);
    } catch (const std::runtime_error &) {
      rejected = true;
    }
    assert(rejected);
    for (std::size_t i = 0; i < grid.size(); ++i)
      assert(grid[i].matId == before[i].matId && grid[i].volume == before[i].volume &&
             grid[i].velocityX == before[i].velocityX);
  }
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  for (const char *name : {"Water", "Lava"})
    for (float volume : {1.f, 1e-20f, 1e-34f})
      coupledSpeedRange(db.getId(name), volume);
  unsupportedRange();
  std::cout << "Liquid CFL range covers rigid speed without dropping mass or clamping velocity\n";
}
