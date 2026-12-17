#include "Electricity.h"
#include "Units.h"
#include <chrono>
#include <cmath>

Electricity::Electricity(const MaterialDB &database) : db(database), mixture(database) {
  reloadMaterials();
}

void Electricity::reloadMaterials() {
  mixture.aqueous = AqueousMixture(db);
  for (int i = 0; i < 256; ++i) {
    const auto &m = db.getMaterial(i);
    properties[i] = {std::clamp(double(m.electricalConductivity), 0., 1e8),
                     std::clamp(double(m.electricalCapacitance), 1e-8, 1.),
                     std::clamp(double(m.electricalLeakage), 0., 100.),
                     std::max(.01, double(m.heatCapacity))};
  }
}

Electricity::Properties Electricity::blended(const Particle &p) const {
  if (!mixture.mixed(p) && !mixture.aqueous.contains(p.matId))
    return properties[std::clamp(p.matId, 0, 255)];
  const double salt = mixture.aqueousFraction(p);
  auto get = [&](int id) {
    auto a = properties[std::clamp(id, 0, 255)];
    if (mixture.aqueous.contains(id)) {
      const auto &w = properties[mixture.aqueous.water];
      const auto &b = properties[mixture.aqueous.brine];
      a = {w.conductivity + (b.conductivity - w.conductivity) * salt,
           w.capacitance + (b.capacitance - w.capacitance) * salt,
           w.leakage + (b.leakage - w.leakage) * salt,
           w.heatCapacity + (b.heatCapacity - w.heatCapacity) * salt};
    }
    return a;
  };
  const auto a = get(p.matId), b = get(p.secondaryMatId);
  const double f = mixture.secondary(p);
  return {a.conductivity * (1 - f) + b.conductivity * f,
          a.capacitance * (1 - f) + b.capacitance * f, a.leakage * (1 - f) + b.leakage * f,
          a.heatCapacity * (1 - f) + b.heatCapacity * f};
}

double Electricity::capacitance(const Particle &p) const {
  return p.matId > 0 && std::isfinite(p.volume) && p.volume > 0 ? blended(p).capacitance * p.volume
                                                                : 0;
}
double Electricity::potential(const Particle &p) const {
  const double c = capacitance(p);
  return c > 0 && std::isfinite(p.electricCharge) ? p.electricCharge / c : 0;
}
double Electricity::conductivity(const Particle &p) const {
  return p.matId > 0 ? blended(p).conductivity : 0;
}
double Electricity::energy(const Particle &p) const {
  return std::isfinite(p.electricCharge) ? .5 * double(p.electricCharge) * potential(p) : 0;
}
double Electricity::setVoltage(Particle &p, double volts) const {
  const double before = energy(p);
  p.electricCharge = static_cast<float>(
      capacitance(p) * (std::isfinite(volts) ? std::clamp(volts, -MaxVoltage, MaxVoltage) : 0));
  return energy(p) - before;
}
double Electricity::discharge(Particle &p) const {
  const double removed = energy(p);
  p.electricCharge = 0;
  return removed;
}
double Electricity::thermalCapacity(const Particle &p) const {

  double capacity = 0;
  for (const auto &component : mixture.components(p))
    if (component.material > 0 && component.volume > 0)
      capacity += mixture.materialDensity(component.material, mixture.aqueousFraction(p)) *
                  component.volume *
                  properties[std::clamp(component.material, 0, 255)].heatCapacity;
  return std::max(1e-20, capacity * Units::CellMeters * Units::CellMeters * 1000);
}

void Electricity::step(int width, int height, std::vector<Particle> &cells,
                       std::vector<float> &temperature, double dt) {
  const auto start = std::chrono::steady_clock::now();
  last = {};
  active.clear();
  if (width <= 0 || height <= 0 || size_t(width) * size_t(height) != cells.size() ||
      temperature.size() != cells.size() || !std::isfinite(dt) || dt <= 0)
    return;
  bool initialized = false;
  std::array<double, 256> decay{};
  auto add = [&](int i) {
    if (!visited[i]) {
      visited[i] = 1;
      active.push_back(i);
      const auto props = blended(cells[i]);
      const bool pure = !mixture.mixed(cells[i]) && !mixture.aqueous.contains(cells[i].matId);
      nodes[i] = {1 / (props.capacitance * cells[i].volume), props.conductivity,
                  pure ? decay[std::clamp(cells[i].matId, 0, 255)] : std::exp(-props.leakage * dt),
                  cells[i].electricCharge, 0};
    }
  };
  for (size_t i = 0; i < cells.size(); ++i) {
    auto &p = cells[i];
    if (p.matId <= 0 || !std::isfinite(p.electricCharge) ||
        (p.electricCharge != 0 && capacitance(p) <= 0))
      p.electricCharge = 0;
    if (p.electricCharge != 0) {
      if (!initialized) {
        visited.assign(cells.size(), 0);
        nodes.resize(cells.size());
        for (int id = 0; id < 256; ++id)
          decay[id] = std::exp(-properties[id].leakage * dt);
        initialized = true;
      }
      add(static_cast<int>(i));
    }
  }
  if (!initialized) {
    last.stepMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return;
  }
  for (size_t cursor = 0; cursor < active.size(); ++cursor) {
    const int i = active[cursor];
    if (nodes[i].conductivity <= 0)
      continue;
    const int x = i % width, y = i / width;
    const int neighbors[] = {x > 0 ? i - 1 : -1, x + 1 < width ? i + 1 : -1, y > 0 ? i - width : -1,
                             y + 1 < height ? i + width : -1};
    for (int j : neighbors)
      if (j >= 0 && !visited[j] && capacitance(cells[j]) > 0 && conductivity(cells[j]) > 0)
        add(j);
  }
  for (int i : active) {
    const auto &n = nodes[i];
    last.chargeBeforeC += n.charge;
    last.energyBeforeJ += .5 * n.charge * n.charge * n.inverseCapacitance;
  }
  auto deposit = [&](int i, double heat) {
    if (heat <= 0)
      return;
    const double c = thermalCapacity(cells[i]);
    const double before = Units::celsius(temperature[i]);
    const double accepted = std::min(heat, std::max(0., 1200. - before) * c);
    const double after = before + accepted / c;
    temperature[i] = Units::normalizedTemperature(after);
    last.depositedHeatJ += accepted;
    last.environmentEnergyJ += heat - accepted;
  };
  auto contact = [&](int i, int j) {
    if (!visited[j])
      return;
    auto &a = nodes[i];
    auto &b = nodes[j];
    const double sa = a.conductivity, sb = b.conductivity;
    if (sa <= 0 || sb <= 0)
      return;
    const double ca = a.inverseCapacitance, cb = b.inverseCapacitance;
    if (ca <= 0 || cb <= 0)
      return;
    const double voltage = a.charge * ca - b.charge * cb;
    if (voltage == 0)
      return;
    const double fill = std::min({1., double(cells[i].volume), double(cells[j].volume)});
    const double g = 2 * sa * sb / (sa + sb) * (fill == 1 ? 1 : std::sqrt(fill));
    const double inv = ca + cb;
    const double exponent = g * inv * dt * .5;
    const double fraction = exponent > 40 ? 1 : -std::expm1(-exponent);
    const double dq = voltage / inv * fraction;
    const double heat = std::max(0., voltage * dq - .5 * inv * dq * dq);
    a.charge -= dq;
    b.charge += dq;
    last.jouleHeatJ += heat;
    a.heat += heat * sb / (sa + sb);
    b.heat += heat * sa / (sa + sb);
  };
  for (int i : active) {
    if (i % width + 1 < width)
      contact(i, i + 1);
    if (i / width + 1 < height)
      contact(i, i + width);
  }
  for (auto it = active.rbegin(); it != active.rend(); ++it) {
    const int i = *it;
    if (i / width + 1 < height)
      contact(i, i + width);
    if (i % width + 1 < width)
      contact(i, i + 1);
  }
  for (int i : active) {
    auto &p = cells[i];
    const auto &node = nodes[i];
    const double q = node.charge, before = .5 * q * q * node.inverseCapacitance;
    p.electricCharge = static_cast<float>(q * node.decay);
    deposit(i, node.heat);
    last.leakedChargeC += q - p.electricCharge;
    const double potentialAfter = p.electricCharge * node.inverseCapacitance;
    const double energyAfter = .5 * double(p.electricCharge) * potentialAfter;
    last.environmentEnergyJ += std::max(0., before - energyAfter);
    last.chargeAfterC += p.electricCharge;
    last.energyAfterJ += energyAfter;
    last.maxPotentialV = std::max(last.maxPotentialV, std::abs(potentialAfter));
    if (p.electricCharge != 0)
      ++last.activeCells;
  }
  last.stepMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
