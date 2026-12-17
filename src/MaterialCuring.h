#pragma once
#include "Particle.h"
#include <vector>

class World;
class MaterialDB;

class MaterialCuring {
public:
  struct MixResult {
    bool changed = false;
    double inputMassKg = 0;
    double outputMassKg = 0;
    int outputCells = 0;
  };
  struct Stats {
    int activeCells = 0;
    int convertedCells = 0;
    double hydrationHeatJ = 0;
  };
  static constexpr float HydrationHeatJPerKg = 1000.f;

  MixResult mix(World &world, int x, int y, int radius, float batchKg = 50.f) const;
  void step(int width, int height, std::vector<Particle> &grid, std::vector<float> &temperature,
            const std::vector<float> &humidity, std::vector<float> &soilWater, float dt);
  const std::vector<int> &changedCells() const { return changed_; }
  const Stats &stats() const { return stats_; }
  static float strengthMultiplier(const Particle &particle, const MaterialDB &db);

private:
  std::vector<int> changed_;
  Stats stats_;
};
