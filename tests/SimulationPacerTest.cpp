#include "SimulationTuning.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {
int runFrame(SimulationPacer &pacer, const SimulationTuning &tuning) {
  int steps = 0;
  while (pacer.ready(tuning) && steps < tuning.maxUpdatesPerFrame) {
    pacer.consume(tuning);
    ++steps;
  }
  return steps;
}

void steadyFrames(int fps, int hz, float speed) {
  SimulationTuning tuning;
  tuning.physicsHz = hz;
  tuning.speed = speed;
  SimulationPacer pacer;
  double simulated = 0.0;
  for (int frame = 0; frame < fps * 10; ++frame) {
    pacer.push(1.0f / fps, tuning);
    simulated += runFrame(pacer, tuning) * static_cast<double>(tuning.timeStep());
  }
  const double target = 10.0 * speed;
  assert(std::abs(simulated + pacer.debt - target) < 0.00001);
  if (fps * tuning.maxUpdatesPerFrame >= hz * speed)
    assert(std::abs(simulated - target) < 0.00001);
  int framesToDrain = 0;
  while (pacer.ready(tuning)) {
    simulated += runFrame(pacer, tuning) * static_cast<double>(tuning.timeStep());
    assert(++framesToDrain < 10000);
  }
  assert(std::abs(simulated - target) < 0.00001);
}
}

int main() {
  for (int fps : {30, 60, 120})
    for (int hz : {30, 60, 120})
      for (float speed : {0.5f, 1.0f, 2.0f})
        steadyFrames(fps, hz, speed);

  SimulationTuning tuning;
  SimulationPacer pacer;
  pacer.push(0.5f, tuning);
  assert(std::abs(pacer.debt - 0.5) < 0.000001);
  assert(runFrame(pacer, tuning) == tuning.maxUpdatesPerFrame);
  assert(pacer.debt > 0.44);
  double completed = tuning.maxUpdatesPerFrame * static_cast<double>(tuning.timeStep());
  for (int frame = 0; frame < 30; ++frame) {
    pacer.push(1.0f / 60.0f, tuning);
    completed += runFrame(pacer, tuning) * static_cast<double>(tuning.timeStep());
  }
  assert(std::abs(completed - 1.0) < 0.000001);
  assert(pacer.debt < 0.000001);

  for (float invalid : {0.0f, -1.0f, std::numeric_limits<float>::infinity(),
                        std::numeric_limits<float>::quiet_NaN()}) {
    const double previous = pacer.debt;
    pacer.push(invalid, tuning);
    assert(pacer.debt == previous);
  }
  pacer.push(0.25f, tuning);
  tuning.physicsHz = 120;
  completed = 0.0;
  while (pacer.ready(tuning)) {
    completed += tuning.timeStep();
    pacer.consume(tuning);
  }
  assert(std::abs(completed - 0.25) < 0.000001);
  pacer.reset();
  assert(pacer.debt == 0.0);
  assert(SimulationTuning{}.speed == 1.0f);
  tuning.speed = std::numeric_limits<float>::quiet_NaN();
  tuning.sanitize();
  assert(tuning.speed == 1.0f);
  std::cout << "Simulation pacing preserves elapsed time, backlog and 1x speed\n";
}
