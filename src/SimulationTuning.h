#pragma once

#include <algorithm>
#include <cmath>

struct SimulationTuning {
  float speed = 1.0f;
  float gravity = 0.70f;
  int physicsHz = 60;
  int maxUpdatesPerFrame = 3;
  float frameBudgetMs = 10.0f;
  int fpsLimit = 60;
  bool verticalSync = false;
  bool heatGlow = true;
  float lightStrength = 1.0f;

  void sanitize() {
    if (!std::isfinite(speed))
      speed = 1.0f;
    if (!std::isfinite(gravity))
      gravity = 0.70f;
    if (!std::isfinite(frameBudgetMs))
      frameBudgetMs = 10.0f;
    if (!std::isfinite(lightStrength))
      lightStrength = 1.0f;
    speed = std::clamp(speed, 0.10f, 3.0f);
    gravity = std::clamp(gravity, 0.10f, 2.0f);
    physicsHz = std::clamp(physicsHz, 20, 120);
    maxUpdatesPerFrame = std::clamp(maxUpdatesPerFrame, 1, 8);
    frameBudgetMs = std::clamp(frameBudgetMs, 2.0f, 25.0f);
    fpsLimit = std::clamp(fpsLimit, 30, 144);
    lightStrength = std::clamp(lightStrength, 0.35f, 1.65f);
  }
  double timeStep() const { return 1.0 / static_cast<double>(physicsHz); }
};

struct SimulationPacer {
  double debt = 0.0;
  double admitted = 0.0;
  static constexpr double canonicalStep = 1.0 / 60.0;

  void push(float frameSeconds, const SimulationTuning &settings) {
    if (!std::isfinite(frameSeconds) || frameSeconds <= 0.0f)
      return;
    if (!std::isfinite(settings.speed) || settings.speed <= 0.0f)
      return;

    debt += static_cast<double>(frameSeconds) * settings.speed;
  }
  bool ready(const SimulationTuning &settings) const {
    return debt + 1e-8 >= static_cast<double>(settings.timeStep());
  }
  void consume(const SimulationTuning &settings) {
    const double previous = debt;
    debt = std::max(0.0, debt - settings.timeStep());
    admitted = std::min(debt, std::max(0.0, admitted - (previous - debt)));
  }
  bool readyCanonical(const SimulationTuning &settings) {
    const double period = settings.timeStep();
    if (!std::isfinite(period) || period <= 0.0 || !std::isfinite(debt) || debt < 0.0 ||
        !std::isfinite(admitted) || admitted < 0.0)
      return false;
    admitted = std::min(admitted, debt);
    if (admitted + 1e-8 < canonicalStep) {
      const double available = std::floor((debt - admitted + 1e-8) / period);
      const double needed = std::max(1.0, std::ceil((canonicalStep - admitted - 1e-8) / period));
      if (available > 0.0)
        admitted = std::min(debt, admitted + std::min(available, needed) * period);
    }
    return admitted + 1e-8 >= canonicalStep && debt >= canonicalStep;
  }
  void consumeCanonical() {
    if (admitted + 1e-8 < canonicalStep || debt < canonicalStep)
      return;
    debt = std::max(0.0, debt - canonicalStep);
    admitted = std::min(debt, std::max(0.0, admitted - canonicalStep));
  }
  void reset() { debt = admitted = 0.0; }
};
