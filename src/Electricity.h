#pragma once

#include "LiquidMixture.h"
#include <array>
#include <vector>

class Electricity {
public:
  struct DischargeEvent {
    float x = 0, y = 0, time = 0;
    double energy = 0;
  };
  void recordDischarge(float x, float y, double energy, float time) {
    if (energy <= 0)
      return;
    if (discharges.size() == 64)
      discharges.erase(discharges.begin());
    discharges.push_back({x, y, time, energy});
  }
  const std::vector<DischargeEvent> &dischargeEvents() const { return discharges; }
  struct Stats {
    double jouleHeatJ = 0, depositedHeatJ = 0, environmentEnergyJ = 0;
    double leakedChargeC = 0, chargeBeforeC = 0, chargeAfterC = 0;
    double energyBeforeJ = 0, energyAfterJ = 0, maxPotentialV = 0, stepMs = 0;
    int activeCells = 0;
  };
  static constexpr double MaxVoltage = 20000;
  explicit Electricity(const MaterialDB &db = MaterialDB::getInstance());
  void reloadMaterials();
  double capacitance(const Particle &p) const;
  double potential(const Particle &p) const;
  double conductivity(const Particle &p) const;
  double energy(const Particle &p) const;
  double setVoltage(Particle &p, double volts) const;
  double discharge(Particle &p) const;
  void step(int width, int height, std::vector<Particle> &cells, std::vector<float> &temperature,
            double dt);
  const Stats &stats() const { return last; }
  void refreshActive(const std::vector<Particle> &grid) {
    active.clear();
    for (std::size_t i = 0; i < grid.size(); ++i)
      if (grid[i].matId && grid[i].electricCharge != 0)
        active.push_back(static_cast<int>(i));
  }
  const std::vector<int> &activeCells() const { return active; }

private:
  struct Properties {
    double conductivity = 0, capacitance = 1e-4, leakage = .01, heatCapacity = 1;
  };
  const MaterialDB &db;
  LiquidMixture mixture;
  std::array<Properties, 256> properties{};
  struct Node {
    double inverseCapacitance = 0, conductivity = 0, decay = 1, charge = 0, heat = 0;
  };
  std::vector<Node> nodes;
  std::vector<int> active;
  std::vector<unsigned char> visited;
  Stats last;
  std::vector<DischargeEvent> discharges;
  Properties blended(const Particle &p) const;
  double thermalCapacity(const Particle &p) const;
};
