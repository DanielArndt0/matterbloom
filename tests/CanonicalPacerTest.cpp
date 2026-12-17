#include "SimulationTuning.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {
constexpr double tick = 1.0 / 60.0;
void invariant(const SimulationPacer &p) {
  assert(std::isfinite(p.debt) && std::isfinite(p.admitted));
  assert(p.debt >= 0 && p.admitted >= 0 && p.admitted <= p.debt);
}
int runFrame(SimulationPacer &p, const SimulationTuning &settings, int budget) {
  int steps = 0;
  while (steps < budget && p.readyCanonical(settings)) {
    const double before = p.debt;
    p.consumeCanonical();
    assert(std::abs(before - p.debt - tick) < 1e-8);
    invariant(p);
    ++steps;
  }
  return steps;
}
void steady(int fps, int hz, float speed, int budget) {
  SimulationTuning settings;
  settings.physicsHz = hz;
  settings.speed = speed;
  SimulationPacer p;
  double completed = 0, total = 0;
  for (int frame = 0; frame < fps * 10; ++frame) {
    const float dt = 1.f / fps;
    p.push(dt, settings);
    total += double(dt) * speed;
    const int count = runFrame(p, settings, budget);
    assert(count <= budget);
    completed += count * tick;
    invariant(p);
    assert(std::abs(completed + p.debt - total) < 1e-6);
  }
  int frames = 0;
  while (p.readyCanonical(settings)) {
    completed += runFrame(p, settings, budget) * tick;
    assert(++frames < 10000);
  }
  invariant(p);
  assert(std::abs(completed + p.debt - total) < 1e-6);
  assert(p.debt < settings.timeStep() + tick + 1e-8);
  assert(std::abs(completed - 10 * speed) < 1e-5);
}
void separableBatches() {
  SimulationTuning settings;
  settings.physicsHz = 20;
  SimulationPacer p;
  p.push(.05f, settings);
  for (int i = 0; i < 3; ++i) {
    const bool ready = p.readyCanonical(settings);
    assert(ready);
    const double before = p.debt;
    const int count = runFrame(p, settings, 1);
    assert(count == 1);
    assert(std::abs(before - p.debt - tick) < 1e-8);
  }
  assert(!p.readyCanonical(settings));
  p.reset();
  settings.physicsHz = 120;
  p.push(1.f / 120, settings);
  assert(!p.readyCanonical(settings));
  assert(p.admitted > 0 && p.admitted < tick);
  const double fraction = p.admitted;
  settings.physicsHz = 20;
  assert(!p.readyCanonical(settings));
  assert(p.admitted == fraction);
  settings.physicsHz = 120;
  p.push(1.f / 120, settings);
  assert(runFrame(p, settings, 1) == 1);
  assert(p.debt < 1e-7);
}
void changesAndBacklog() {
  SimulationPacer p;
  SimulationTuning settings;
  double total = 0, completed = 0;
  for (int frame = 0; frame < 240; ++frame) {
    settings.physicsHz = frame < 31 ? 120 : frame < 80 ? 20 : frame < 150 ? 30 : 60;
    settings.speed = frame < 37 ? 2.f : frame < 99 ? .5f : 1.f;
    const float dt = frame == 40 ? .4f : 1.f / 60;
    p.push(dt, settings);
    total += double(dt) * settings.speed;
    completed += runFrame(p, settings, 1) * tick;
    invariant(p);
    assert(std::abs(completed + p.debt - total) < 1e-6);
  }
  const double pausedDebt = p.debt, pausedAdmitted = p.admitted;
  for (int i = 0; i < 100; ++i)
    invariant(p);
  assert(p.debt == pausedDebt && p.admitted == pausedAdmitted);
  settings.physicsHz = 120;
  while (p.readyCanonical(settings))
    completed += runFrame(p, settings, 3) * tick;
  assert(p.debt < tick && std::abs(completed + p.debt - total) < 1e-6);
  p.reset();
  assert(p.debt == 0 && p.admitted == 0);
}
void invalidAndLegacy() {
  SimulationPacer p;
  SimulationTuning settings;
  settings.physicsHz = 120;
  p.push(1.f / 120, settings);
  assert(!p.readyCanonical(settings));
  for (float dt : {0.f, -1.f, std::numeric_limits<float>::infinity(),
                   std::numeric_limits<float>::quiet_NaN()}) {
    const double debt = p.debt, admitted = p.admitted;
    p.push(dt, settings);
    assert(p.debt == debt && p.admitted == admitted);
  }
  for (float speed : {0.f, -1.f, std::numeric_limits<float>::infinity(),
                      std::numeric_limits<float>::quiet_NaN()}) {
    settings.speed = speed;
    const double debt = p.debt, admitted = p.admitted;
    p.push(.1f, settings);
    assert(p.debt == debt && p.admitted == admitted);
  }
  settings.speed = 1;
  settings.physicsHz = 20;
  p.push(.1f, settings);
  assert(p.ready(settings));
  p.consume(settings);
  invariant(p);
  settings.physicsHz = 120;
  double before = p.debt, completed = 0;
  while (p.readyCanonical(settings)) {
    p.consumeCanonical();
    completed += tick;
  }
  assert(std::abs(completed + p.debt - before) < 1e-6);
  p.reset();
  p.consumeCanonical();
  assert(p.debt == 0 && p.admitted == 0);
}
}
int main() {
  for (int fps : {30, 60, 120})
    for (int hz : {20, 30, 60, 120})
      for (float speed : {.5f, 1.f, 2.f})
        for (int budget : {1, 3, 8})
          steady(fps, hz, speed, budget);
  separableBatches();
  changesAndBacklog();
  invalidAndLegacy();
  std::cout << "Canonical pacing preserves batches, fractions, backlog and per-frame tick limits\n";
}
