#include "MaterialCuring.h"
#include "LiquidMixture.h"
#include "Units.h"
#include "World.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {
const MaterialDB &db() { return MaterialDB::getInstance(); }
double mass(const World::Snapshot &state) {
  double sum = 0;
  const LiquidMixture mixture(db());
  for (const auto &p : state.grid)
    if (p.matId)
      sum += mixture.density(p) * p.volume * Units::CellMeters * Units::CellMeters;
  return sum;
}
double charge(const World::Snapshot &state) {
  double sum = 0;
  for (const auto &p : state.grid)
    sum += p.electricCharge;
  return sum;
}
double heat(const World::Snapshot &state) {
  double sum = 0;
  const LiquidMixture mixture(db());
  for (std::size_t i = 0; i < state.grid.size(); ++i)
    for (const auto &c : mixture.components(state.grid[i]))
      if (c.material)
        sum += c.volume * db().getMaterial(c.material).density * 1000. * Units::CellMeters *
               Units::CellMeters * db().getMaterial(c.material).heatCapacity *
               Units::celsius(state.temperature[i]);
  return sum;
}
World::Snapshot ingredients(World &world, bool water = true) {
  auto state = world.captureSnapshot();
  const char *names[] = {"Cement", "Sand", "Gravel", "Water"};
  for (int n = 0; n < (water ? 4 : 3); ++n)
    for (int cell = 0; cell < 4; ++cell) {
      const int index = world.getIndex(25 + n, 25 + cell);
      auto &p = state.grid[index];
      p = Particle{};
      p.matId = db().getId(names[n]);
      p.color = db().getMaterial(p.matId).baseColor;
      p.electricCharge = .001f * (n + 1);
      p.velocityX = .1f * n;
      p.velocityY = -.2f;
      state.temperature[index] = .05f * (n + 1);
    }
  return state;
}
void mixing() {
  World world(64, 64);
  world.createLaboratory();
  world.restoreSnapshot(ingredients(world));
  MaterialCuring curing;
  const auto before = world.captureSnapshot();
  const auto result = curing.mix(world, 27, 27, 9, 50);
  assert(result.changed && result.outputCells > 0);
  assert(std::abs(result.inputMassKg - 50) < 1e-4);
  assert(std::abs(result.outputMassKg - result.inputMassKg) < 1e-5);
  const auto after = world.captureSnapshot();
  assert(std::abs(mass(before) - mass(after)) < 1e-3);
  assert(std::abs(charge(before) - charge(after)) < 1e-7);
  assert(std::abs(heat(before) - heat(after)) < 1e-3);
  double waterRemaining = 0;
  for (const auto &p : after.grid)
    if (p.matId == db().getId("Water"))
      waterRemaining += p.volume * db().getMaterial(p.matId).density * 1000. * Units::CellMeters *
                        Units::CellMeters;
  const double originalWater =
      4 * db().getMaterial("Water").density * 1000. * Units::CellMeters * Units::CellMeters;
  assert(std::abs(originalWater - waterRemaining - 50 * .5 / 6.5) < 1e-4);
  for (const auto &p : after.grid)
    if (p.matId == db().getId("FreshConcrete")) {
      assert(p.volume > 0 && p.volume <= 1 && p.lifetime_counter == 0 && !p.anchored);
      assert(std::abs(p.velocityY + .2f) < 1e-6);
    }
  world.createLaboratory();
  world.restoreSnapshot(ingredients(world, false));
  const auto insufficient = world.captureSnapshot();
  assert(!curing.mix(world, 27, 27, 9, 50).changed);
  assert(world.captureSnapshot().grid[world.getIndex(25, 25)].volume ==
         insufficient.grid[world.getIndex(25, 25)].volume);
  assert(mass(world.captureSnapshot()) == mass(insufficient));
  assert(!curing.mix(world, 27, 27, 9, std::numeric_limits<float>::quiet_NaN()).changed);
}
void barriers() {
  World world(64, 64);
  world.createLaboratory();
  auto state = ingredients(world);
  for (int y = 0; y < 64; ++y) {
    auto &p = state.grid[world.getIndex(28, y)];
    p = Particle{};
    p.matId = db().getId("Wall");
    p.anchored = true;
  }
  world.restoreSnapshot(state);
  assert(!MaterialCuring{}.mix(world, 26, 27, 12, 50).changed);
}
struct Sample {
  std::vector<Particle> particles{1};
  std::vector<float> temperature{0}, humidity{1}, moisture{.5f / 6.5f};
  MaterialCuring curing;
  Sample() {
    particles[0].matId = db().getId("FreshConcrete");
    particles[0].electricCharge = .03f;
  }
  void step(float dt) { curing.step(1, 1, particles, temperature, humidity, moisture, dt); }
};
void curing() {
  Sample normal, small, dry, cold, hot, arid;
  dry.moisture[0] = 0;
  cold.temperature[0] = -.6f;
  hot.temperature[0] = .7f;
  arid.humidity[0] = 0;
  double heatJ = 0;
  for (int n = 0; n < 3600; ++n) {
    normal.step(1.f / 60);
    heatJ += normal.curing.stats().hydrationHeatJ;
    small.step(1.f / 120);
    small.step(1.f / 120);
    dry.step(1.f / 60);
    cold.step(1.f / 60);
    hot.step(1.f / 60);
    arid.step(1.f / 60);
  }
  assert(normal.particles[0].matId == db().getId("GreenConcrete"));
  assert(normal.particles[0].lifetime_counter > .7f);
  assert(std::abs(normal.particles[0].lifetime_counter - small.particles[0].lifetime_counter) <
         .001f);
  assert(dry.particles[0].lifetime_counter == 0 && cold.particles[0].lifetime_counter == 0);
  assert(hot.particles[0].lifetime_counter == 0);
  assert(arid.particles[0].lifetime_counter < normal.particles[0].lifetime_counter);
  assert(normal.particles[0].volume == 1 && normal.particles[0].electricCharge == .03f);
  const float strength = MaterialCuring::strengthMultiplier(normal.particles[0], db());
  assert(strength > .12f && strength < 1);
  for (int n = 0; n < 15000; ++n) {
    normal.step(1.f / 60);
    heatJ += normal.curing.stats().hydrationHeatJ;
  }
  assert(normal.particles[0].matId == db().getId("Concrete"));
  assert(MaterialCuring::strengthMultiplier(normal.particles[0], db()) == 1);
  const double maximum = db().getMaterial("Concrete").density * 1000. * Units::CellMeters *
                         Units::CellMeters * MaterialCuring::HydrationHeatJPerKg;
  assert(heatJ > 0 && heatJ <= maximum * 1.001);
  assert(normal.moisture[0] >= 0 && std::isfinite(normal.temperature[0]));
  const auto finished = normal.temperature[0];
  normal.step(10000);
  assert(normal.temperature[0] == finished && normal.curing.stats().hydrationHeatJ == 0);
  Sample mixture;
  mixture.particles[0].secondaryMatId = db().getId("Oil");
  mixture.particles[0].secondaryFraction = .2f;
  mixture.step(10000);
  assert(mixture.particles[0].lifetime_counter == 0 &&
         mixture.particles[0].secondaryFraction == .2f);
}
}
int main() {
  auto &database = MaterialDB::getInstance();
  database.loadMaterials("materials.json");
  assert(database.getId("Cement") && database.getId("FreshConcrete") &&
         database.getId("GreenConcrete"));
  mixing();
  barriers();
  curing();
  std::cout << "MaterialCuringTest passed\n";
}
