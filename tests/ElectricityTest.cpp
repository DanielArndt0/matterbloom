#include "Electricity.h"
#include "LiquidSolver.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

static Particle material(const char *name) {
  Particle p;
  p.matId = MaterialDB::getInstance().getId(name);
  assert(p.matId > 0);
  return p;
}
static bool near(double a, double b, double tolerance = 1e-6) {
  return std::abs(a - b) <= tolerance * std::max({1., std::abs(a), std::abs(b)});
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  Electricity electricity(db);
  std::vector<Particle> cells(8, material("Metal"));
  std::vector<float> temperature(8, 0);
  electricity.setVoltage(cells.front(), 2000);
  const double q = cells.front().electricCharge, energy = electricity.energy(cells.front());
  electricity.step(8, 1, cells, temperature, 1. / 60);
  auto result = electricity.stats();
  assert(cells.back().electricCharge > 0);
  assert(near(q, result.chargeAfterC + result.leakedChargeC));
  assert(near(energy, result.energyAfterJ + result.depositedHeatJ + result.environmentEnergyJ));
  assert(result.jouleHeatJ > 0 && temperature.front() > 0);
  assert(electricity.potential(cells.front()) < 2000);

  cells.assign(3, material("Metal"));
  temperature.assign(3, 0);
  cells[1] = material("Glass");
  electricity.setVoltage(cells[0], 1000);
  electricity.step(3, 1, cells, temperature, 1);
  assert(cells[1].electricCharge == 0 && cells[2].electricCharge == 0);
  cells[1] = Particle{};
  electricity.step(3, 1, cells, temperature, 1);
  assert(cells[2].electricCharge == 0);

  auto flow = [&](const char *name) {
    cells.assign(2, material(name));
    temperature.assign(2, 0);
    electricity.setVoltage(cells[0], 1000);
    electricity.step(2, 1, cells, temperature, .0001);
    return cells[1].electricCharge;
  };
  assert(flow("Saltwater") > flow("Water") * 10);
  Particle fresh = material("Water"), salt = material("Saltwater"), resin = material("Resin");
  LiquidMixture mixture(db);
  Particle mixed;
  mixture.setComponents(mixed, fresh.matId, .5f, resin.matId, .5f, 1);
  assert(electricity.conductivity(mixed) > electricity.conductivity(fresh));
  assert(electricity.conductivity(mixed) < electricity.conductivity(salt));
  const auto before = mixture.components(mixed);
  electricity.setVoltage(mixed, 1000);
  cells = {mixed};
  temperature = {0};
  electricity.step(1, 1, cells, temperature, 1);
  assert(before[0].volume == mixture.components(cells[0])[0].volume);
  result = electricity.stats();
  assert(result.jouleHeatJ == 0);
  assert(near(result.energyBeforeJ, result.energyAfterJ + result.environmentEnergyJ));

  Particle charged = material("Metal");
  electricity.setVoltage(charged, 1e12);
  assert(near(electricity.potential(charged), Electricity::MaxVoltage));
  const double removed = electricity.discharge(charged);
  assert(removed > 0 && charged.electricCharge == 0);
  Particle empty;
  electricity.setVoltage(empty, 1000);
  assert(empty.electricCharge == 0);
  cells.assign(2, material("Metal"));
  temperature.assign(2, 1);
  electricity.setVoltage(cells[0], Electricity::MaxVoltage);
  electricity.step(2, 1, cells, temperature, .1);
  result = electricity.stats();
  assert(result.depositedHeatJ == 0 && result.environmentEnergyJ > 0);
  assert(near(result.energyBeforeJ, result.energyAfterJ + result.environmentEnergyJ));
  cells[0].electricCharge = std::numeric_limits<float>::infinity();
  electricity.step(2, 1, cells, temperature, .1);
  assert(std::isfinite(cells[0].electricCharge));
  {
    constexpr int width = 18, height = 18;
    cells.assign(width * height, Particle{});
    temperature.assign(cells.size(), 0);
    std::vector<float> humidity(cells.size()), nutrients(cells.size()), moisture(cells.size());
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
        if (x == 0 || y == 0 || x == width - 1 || y == height - 1)
          cells[y * width + x] = material("Wall");
    for (int y = 2; y < 7; ++y)
      for (int x = 5; x < 12; ++x) {
        auto &p = cells[y * width + x];
        p = material(y < 4 ? "Oil" : "Saltwater");
        p.electricCharge = .001f * (x - 4);
        p.velocityY = .3f;
      }
    auto totals = [&]() {
      double charge = 0, dose = 0;
      for (const auto &p : cells) {
        charge += p.electricCharge;
        dose += mixture.componentVolume(p, db.getId("FreshConcrete")) *
                std::max(0.f, p.lifetime_counter);
      }
      return std::array<double, 2>{charge, dose};
    };
    const auto initial = totals();
    LiquidSolver solver;
    for (int tick = 0; tick < 60; ++tick)
      solver.step(width, height, cells, temperature, humidity, nutrients, moisture, 1);
    assert(near(initial[0], totals()[0], 1e-7));
    for (auto &p : cells)
      if (p.matId == db.getId("Saltwater")) {
        p = material("FreshConcrete");
        p.lifetime_counter = .1f + .01f * float(&p - cells.data());
      }
    const auto hydrated = totals();
    assert(hydrated[1] > 0);
    for (int tick = 0; tick < 30; ++tick)
      solver.step(width, height, cells, temperature, humidity, nutrients, moisture, 1);
    assert(near(hydrated[1], totals()[1], 1e-5));
  }
  std::cout
      << "Electricity contact, insulation, salinity, mixtures and charge/energy budgets passed\n";
}
