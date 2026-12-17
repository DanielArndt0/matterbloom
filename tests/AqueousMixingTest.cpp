#include "LiquidSolver.h"
#include "MaterialDB.h"
#include "Units.h"
#include "LiquidMixture.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

namespace {
struct Board {
  int width = 64, height = 32;
  int water = MaterialDB::getInstance().getId("Water");
  int brine = MaterialDB::getInstance().getId("Saltwater");
  std::vector<Particle> grid = std::vector<Particle>(width * height);
  std::vector<float> temperature = std::vector<float>(width * height);
  std::vector<float> humidity = temperature, nutrients = temperature, soil = temperature;
  LiquidSolver solver;
  void set(int x, int y, int id, float amount = 1, float vx = 0) {
    const int i = y * width + x;
    auto &p = grid[i];
    p = Particle{};
    p.matId = id;
    p.volume = amount;
    p.velocityX = vx;
    p.color = MaterialDB::getInstance().getMaterial(id).baseColor;
    temperature[i] = .2f + .003f * x;
    humidity[i] = .1f + .002f * x;
    nutrients[i] = .6f - .001f * x;
    soil[i] = .05f + .001f * x;
  }
  void wall(int x, int y) {
    set(x, y, MaterialDB::getInstance().getId("Wall"));
    grid[y * width + x].anchored = true;
  }
  bool aqueous(const Particle &p) const {
    return p.matId == water || p.matId == brine || p.secondaryMatId == water ||
           p.secondaryMatId == brine;
  }
  double fraction(const Particle &p) const {
    return LiquidMixture(MaterialDB::getInstance()).aqueousFraction(p);
  }
  std::array<double, 6> totals() const {
    std::array<double, 6> sums{};
    for (int i = 0; i < width * height; ++i)
      if (aqueous(grid[i])) {
        const LiquidMixture mixture(MaterialDB::getInstance());
        const double amount =
            mixture.componentVolume(grid[i], water) + mixture.componentVolume(grid[i], brine);
        sums[0] += amount;
        sums[1] += amount * fraction(grid[i]);
        sums[2] += amount * temperature[i];
        sums[3] += amount * humidity[i];
        sums[4] += amount * nutrients[i];
        sums[5] += amount * soil[i];
      }
    return sums;
  }
  void tick(int ticks, float gravity = 0) {
    for (int n = 0; n < ticks; ++n) {
      solver.step(width, height, grid, temperature, humidity, nutrients, soil, gravity);
      for (int i = 0; i < width * height; ++i)
        if (aqueous(grid[i])) {
          const auto &p = grid[i];
          assert(std::isfinite(p.volume) && p.volume > 0 && p.volume <= 1.00001f);
          assert(std::isfinite(p.velocityX) && std::isfinite(p.velocityY));
          assert(std::isfinite(p.brineFraction) && p.brineFraction >= -1 && p.brineFraction <= 1);
          for (float value : {temperature[i], humidity[i], nutrients[i], soil[i]})
            assert(std::isfinite(value) && value >= 0 && value <= 1);
        }
    }
  }
  void conserved(const std::array<double, 6> &before) const {
    const auto after = totals();
    for (int i = 0; i < 6; ++i)
      assert(std::abs(after[i] - before[i]) < 2e-5);
  }
};

void traceCurtain() {
  Board b;
  for (int x = 3; x < 61; ++x) {
    b.wall(x, 11);
    b.wall(x, 13);
  }
  b.wall(3, 12);
  b.wall(60, 12);
  for (int x = 6; x < 18; ++x)
    b.set(x, 12, b.water, 1, .35f);
  b.set(18, 12, b.brine, .004f);
  const auto initial = b.totals();
  b.tick(45);
  b.conserved(initial);
  double downstream = 0, mixed = 0;
  for (int x = 0; x < b.width; ++x) {
    const auto &p = b.grid[12 * b.width + x];
    if (!b.aqueous(p))
      continue;
    if (x > 18)
      downstream += p.volume;
    const double f = b.fraction(p);
    if (f > 0 && f < 1)
      mixed += p.volume;
  }
  std::cout << "trace curtain: downstream=" << downstream << " mixed=" << mixed
            << " volume=" << b.totals()[0] << " brine=" << b.totals()[1] << '\n';
  assert(downstream > 4);
  assert(mixed > 1);
  for (int x = 3; x < 61; ++x) {
    assert(!b.aqueous(b.grid[11 * b.width + x]));
    assert(!b.aqueous(b.grid[13 * b.width + x]));
  }
}

void partialContact() {
  Board b;
  for (int y = 9; y < 15; ++y)
    for (int x = 12; x < 20; ++x)
      b.set(x, y, x < 16 ? b.water : b.brine, .4f, .18f);
  const auto initial = b.totals();
  b.tick(60);
  b.conserved(initial);
  double mixed = 0, center = 0;
  for (int i = 0; i < b.width * b.height; ++i)
    if (b.aqueous(b.grid[i])) {
      const auto &p = b.grid[i];
      const double f = b.fraction(p);
      if (f > .01 && f < .99)
        mixed += p.volume;
      center += (i % b.width) * p.volume;
    }
  center /= b.totals()[0];
  std::cout << "partial contact: mixed=" << mixed << " center=" << center << '\n';
  assert(mixed > 1);
  assert(center > 20);
}

void compositionControlsMotion() {
  Board plain, labeled;
  for (int y = 8; y < 14; ++y)
    for (int x = 16; x < 24; ++x) {
      plain.set(x, y, plain.water, 1, .18f);
      labeled.set(x, y, (x + y) % 2 ? labeled.brine : labeled.water, 1, .18f);
      const int i = y * plain.width + x;
      plain.grid[i].brineFraction = labeled.grid[i].brineFraction = .35f;
      plain.grid[i].velocityY = labeled.grid[i].velocityY = .08f;
    }
  const auto initial = plain.totals();
  plain.tick(30, .7f);
  labeled.tick(30, .7f);
  plain.conserved(initial);
  labeled.conserved(initial);
  for (int i = 0; i < plain.width * plain.height; ++i) {
    const auto &a = plain.grid[i];
    const auto &b = labeled.grid[i];
    assert(plain.aqueous(a) == labeled.aqueous(b));
    if (!plain.aqueous(a))
      continue;
    assert(std::abs(a.volume - b.volume) < 1e-6f);
    assert(std::abs(a.velocityX - b.velocityX) < 1e-6f);
    assert(std::abs(a.velocityY - b.velocityY) < 1e-6f);
    assert(std::abs(plain.fraction(a) - labeled.fraction(b)) < 1e-6);
  }
  std::cout << "Same aqueous composition follows the same motion across material labels\n";
}

void advectedMomentum() {
  Board b;
  auto &db = MaterialDB::getInstance();
  auto &fresh = const_cast<MaterialDef &>(db.getMaterial(b.water));
  auto &salty = const_cast<MaterialDef &>(db.getMaterial(b.brine));
  const float freshViscosity = fresh.viscosity, saltyViscosity = salty.viscosity;
  fresh.viscosity = salty.viscosity = 0;
  for (int y : {8, 14, 20})
    for (int x : {12, 28}) {
      b.set(x, y, b.water, .1f, .2f);
      b.set(x + 1, y, b.brine, .2f, -.1f);
    }
  auto kinetic = [&]() {
    std::array<double, 2> result{};
    for (const auto &p : b.grid)
      if (b.aqueous(p)) {
        const double density =
            1000 * (fresh.density + (salty.density - fresh.density) * b.fraction(p));
        const double mass = density * Units::CellMeters * Units::CellMeters * p.volume;
        const double vx = p.velocityX * Units::CellMeters * Units::SimulationHz;
        const double vy = p.velocityY * Units::CellMeters * Units::SimulationHz;
        result[0] += mass * vx;
        result[1] += .5 * mass * (vx * vx + vy * vy);
      }
    return result;
  };
  const auto conserved = b.totals();
  const auto before = kinetic();
  b.tick(1);
  b.conserved(conserved);
  const auto after = kinetic();
  const double damping =
      1 + 4e-6 * (1. / Units::SimulationHz) / (Units::CellMeters * Units::CellMeters);
  const double expected = before[0] / damping;
  const double relative = std::abs(after[0] - expected) / std::abs(expected);
  std::cout << "advected momentum: initial=" << before[0] << " expected=" << expected
            << " actual=" << after[0] << " relative=" << relative << " kinetic=" << before[1]
            << " -> " << after[1] << '\n';
  assert(b.solver.stats().pressureIterations == 0);
  assert(relative < 1e-5);
  assert(after[1] <= before[1]);
  fresh.viscosity = freshViscosity;
  salty.viscosity = saltyViscosity;
}

void immiscibleAndWall() {
  Board b;
  const int oil = MaterialDB::getInstance().getId("Oil");
  for (int y = 0; y < b.height; ++y)
    b.wall(32, y);
  for (int y = 8; y < 16; ++y)
    for (int x = 24; x < 32; ++x)
      b.set(x, y, b.water, 1, .3f);
  for (int y = 8; y < 16; ++y)
    for (int x = 33; x < 39; ++x)
      b.set(x, y, oil, 1, -.2f);
  const auto before = b.totals();
  double initialOil = 0;
  for (const auto &p : b.grid)
    if (p.matId == oil)
      initialOil += p.volume;
  b.tick(40);
  b.conserved(before);
  double finalOil = 0;
  for (int y = 0; y < b.height; ++y)
    for (int x = 0; x < b.width; ++x) {
      const auto &p = b.grid[y * b.width + x];
      if (p.matId == oil) {
        finalOil += p.volume;
        assert(x > 32);
      }
      if (b.aqueous(p))
        assert(x < 32);
    }
  assert(std::abs(finalOil - initialOil) < 2e-4);

  Board contact;
  contact.set(20, 12, contact.water, .4f, .2f);
  contact.set(21, 12, oil, .6f, -.2f);
  const double water = contact.totals()[0];
  contact.tick(1);
  assert(std::abs(contact.totals()[0] - water) < 1e-6);
  const LiquidMixture mixture(MaterialDB::getInstance());
  double oilAfter = 0, mixed = 0;
  for (const auto &particle : contact.grid) {
    oilAfter += mixture.componentVolume(particle, oil);
    if (mixture.mixed(particle))
      mixed += particle.volume;
  }
  assert(std::abs(oilAfter - .6) < 1e-6 && mixed > 0);
  assert(contact.grid[12 * contact.width + 20].matId == contact.water);
  assert(contact.grid[12 * contact.width + 21].matId == oil);
  std::cout << "Immiscible oil and solid walls retain separate volume\n";
}
}

int main() {
  std::cout << std::unitbuf;
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  traceCurtain();
  partialContact();
  compositionControlsMotion();
  advectedMomentum();
  immiscibleAndWall();
  std::cout << "Aqueous interfaces transport volume and solute without invisible barriers\n";
}
