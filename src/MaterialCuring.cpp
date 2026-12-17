#include "MaterialCuring.h"
#include "LiquidMixture.h"
#include "Units.h"
#include "World.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr double CellVolume = double(Units::CellMeters) * Units::CellMeters;
double density(const MaterialDB &db, int id) {
  return std::max(.05f, db.getMaterial(id).density) * 1000.;
}
double capacity(const MaterialDB &db, int id) {
  return std::max(.05f, db.getMaterial(id).heatCapacity);
}
bool validConcrete(const MaterialDB &db, int fresh, int green, int cured) {
  return fresh && green && cured && std::abs(density(db, fresh) - density(db, cured)) < .001 &&
         std::abs(density(db, green) - density(db, cured)) < .001;
}
}

MaterialCuring::MixResult MaterialCuring::mix(World &world, int x, int y, int radius,
                                              float batchKg) const {
  MixResult result;
  if (!world.inBounds(x, y) || radius < 1 || radius > 128 || !std::isfinite(batchKg) ||
      batchKg <= 0)
    return result;
  const auto &db = MaterialDB::getInstance();
  const std::array<int, 4> ids{
      {db.getId("Cement"), db.getId("Sand"), db.getId("Gravel"), db.getId("Water")}};
  const std::array<double, 4> ratios{{1, 2, 3, .5}};
  const int fresh = db.getId("FreshConcrete");
  if (!validConcrete(db, fresh, db.getId("GreenConcrete"), db.getId("Concrete")) ||
      std::any_of(ids.begin(), ids.end(), [](int id) { return !id; }))
    return result;
  auto state = world.captureSnapshot();
  const LiquidMixture mixture(db);
  const int width = state.width, height = state.height;
  auto allowed = [&](int index) {
    const auto &p = state.grid[index];
    if (p.anchored)
      return false;
    if (!p.matId)
      return true;
    for (const auto &component : mixture.components(p))
      if (component.volume > 0 &&
          std::find(ids.begin(), ids.end(), component.material) == ids.end())
        return false;
    return true;
  };
  const int start = x + y * width;
  if (!allowed(start))
    return result;
  std::vector<int> region{start};
  std::vector<unsigned char> seen(state.grid.size(), 0);
  seen[start] = 1;
  for (std::size_t cursor = 0; cursor < region.size(); ++cursor) {
    const int index = region[cursor], cx = index % width, cy = index / width;
    for (const auto &offset :
         std::array<std::array<int, 2>, 4>{{{{-1, 0}}, {{1, 0}}, {{0, -1}}, {{0, 1}}}}) {
      const int nx = cx + offset[0], ny = cy + offset[1];
      if (nx < 0 || ny < 0 || nx >= width || ny >= height ||
          (nx - x) * (nx - x) + (ny - y) * (ny - y) > radius * radius)
        continue;
      const int next = nx + ny * width;
      if (!seen[next] && allowed(next)) {
        seen[next] = 1;
        region.push_back(next);
      }
    }
  }
  std::array<double, 4> available{};
  for (int index : region)
    for (const auto &c : mixture.components(state.grid[index]))
      for (std::size_t n = 0; n < ids.size(); ++n)
        if (c.material == ids[n])
          available[n] += c.volume * density(db, c.material) * CellVolume;
  double scale = batchKg / 6.5;
  for (std::size_t n = 0; n < ids.size(); ++n)
    scale = std::min(scale, available[n] / ratios[n]);
  if (scale < 1e-6)
    return result;
  std::array<double, 4> remaining{};
  for (std::size_t n = 0; n < ids.size(); ++n)
    remaining[n] = scale * ratios[n];
  double mass = 0, charge = 0, px = 0, py = 0, thermal = 0, humidityMass = 0;
  for (int index : region) {
    auto &p = state.grid[index];
    if (!p.matId)
      continue;
    const auto components = mixture.components(p);
    const double originalMass = mixture.density(p) * p.volume * CellVolume;
    std::array<float, 2> volumes{{components[0].volume, components[1].volume}};
    double consumed = 0;
    for (std::size_t c = 0; c < components.size(); ++c)
      for (std::size_t n = 0; n < ids.size(); ++n) {
        if (components[c].material != ids[n] || remaining[n] <= 0)
          continue;
        const double unitMass = density(db, ids[n]) * CellVolume;
        const double take = std::min(remaining[n], double(volumes[c]) * unitMass);
        volumes[c] = static_cast<float>(std::max(0., double(volumes[c]) - take / unitMass));
        remaining[n] -= take;
        consumed += take;
        thermal += take * capacity(db, ids[n]) * Units::celsius(state.temperature[index]);
      }
    if (consumed <= 0)
      continue;
    const double fraction = std::min(1., consumed / originalMass);
    mass += consumed;
    charge += p.electricCharge * fraction;
    px += consumed * p.velocityX;
    py += consumed * p.velocityY;
    humidityMass += consumed * state.humidity[index];
    const float retainedCharge = static_cast<float>(p.electricCharge * (1 - fraction));
    mixture.setComponents(p, components[0].material, volumes[0], components[1].material,
                          volumes[1]);
    p.electricCharge = retainedCharge;
    p.updated_this_frame = true;
  }
  for (double outstanding : remaining)
    if (outstanding > 1e-5)
      return result;
  const double outputVolume = mass / (density(db, fresh) * CellVolume);
  int emptyCount = 0;
  for (int index : region)
    if (!state.grid[index].matId)
      ++emptyCount;
  const double outputCelsius = thermal / (mass * capacity(db, fresh));
  const double outputTemperature = Units::normalizedTemperature(outputCelsius);
  if (outputVolume > emptyCount + 1e-6 || !std::isfinite(outputTemperature) ||
      outputCelsius < -54 || outputCelsius > 1200)
    return result;
  double unplaced = outputVolume;
  for (int index : region) {
    auto &p = state.grid[index];
    if (p.matId || unplaced <= 1e-7)
      continue;
    const float volume = static_cast<float>(std::min(1., unplaced));
    p = Particle{};
    p.matId = fresh;
    p.volume = volume;
    p.color = db.getMaterial(fresh).baseColor;
    p.velocityX = static_cast<float>(px / mass);
    p.velocityY = static_cast<float>(py / mass);
    p.electricCharge = static_cast<float>(charge * volume / outputVolume);
    p.updated_this_frame = true;
    state.temperature[index] = static_cast<float>(outputTemperature);
    state.humidity[index] = static_cast<float>(humidityMass / mass);
    state.soilWater[index] = .5f / 6.5f;
    state.nutrients[index] = 0;
    unplaced -= volume;
    ++result.outputCells;
  }
  if (unplaced > 1e-6)
    return MixResult{};
  world.restoreSnapshot(state);
  result.changed = true;
  result.inputMassKg = mass;
  result.outputMassKg = outputVolume * density(db, fresh) * CellVolume;
  return result;
}

float MaterialCuring::strengthMultiplier(const Particle &p, const MaterialDB &db) {
  if (p.matId > 0 && p.matId == db.getId("FreshConcrete"))
    return 0;
  if (p.matId <= 0 || p.matId != db.getId("GreenConcrete"))
    return 1;
  return .12f + .88f * std::clamp((p.lifetime_counter - .25f) / .75f, 0.f, 1.f);
}

void MaterialCuring::step(int width, int height, std::vector<Particle> &grid,
                          std::vector<float> &temperature, const std::vector<float> &humidity,
                          std::vector<float> &soilWater, float dt) {
  changed_.clear();
  stats_ = {};
  if (width <= 0 || height <= 0 || !std::isfinite(dt) || dt <= 0)
    return;
  const std::size_t count = static_cast<std::size_t>(width) * height;
  if (grid.size() != count || temperature.size() != count || humidity.size() != count ||
      soilWater.size() != count)
    return;
  const auto &db = MaterialDB::getInstance();
  const int fresh = db.getId("FreshConcrete"), green = db.getId("GreenConcrete"),
            cured = db.getId("Concrete");
  if (!validConcrete(db, fresh, green, cured))
    return;
  for (std::size_t i = 0; i < count; ++i) {
    auto &p = grid[i];
    if ((p.matId != fresh && p.matId != green) || p.secondaryMatId || p.volume <= 0)
      continue;
    ++stats_.activeCells;
    if (!std::isfinite(temperature[i]) || !std::isfinite(humidity[i]) ||
        !std::isfinite(soilWater[i]) || !std::isfinite(p.lifetime_counter))
      continue;
    const float h = std::clamp(p.lifetime_counter, 0.f, 1.f);
    const float celsius = Units::celsius(temperature[i]);
    if (celsius <= 0 || celsius >= 80 || soilWater[i] <= 0)
      continue;
    const float thermalRate = std::min(3.f, std::exp2((celsius - 20.f) / 20.f)) *
                              std::clamp((80.f - celsius) / 20.f, 0.f, 1.f);
    const float humidityRate = .2f + .8f * std::clamp(humidity[i], 0.f, 1.f);
    const float increment = static_cast<float>(
        std::min(double(soilWater[i] / .06f),
                 (1 - h) * (-std::expm1(-double(dt) * .03 * thermalRate * humidityRate))));
    if (increment <= 0)
      continue;
    const float next = std::min(1.f, h + increment);
    p.lifetime_counter = next;

    soilWater[i] = std::max(0.f, soilWater[i] - .06f * (next - h));
    const double mass = p.volume * density(db, p.matId) * CellVolume;
    const double heat = mass * HydrationHeatJPerKg * (next - h);
    const double thermalCapacity = mass * capacity(db, p.matId) * 1000.;
    const double accepted = std::min(heat, std::max(0., 1200. - celsius) * thermalCapacity);
    temperature[i] = Units::normalizedTemperature(celsius + accepted / thermalCapacity);
    stats_.hydrationHeatJ += accepted;
    const int target = next >= .995f ? cured : (next >= .25f ? green : fresh);
    const double convertedCelsius =
        Units::celsius(temperature[i]) * capacity(db, p.matId) / capacity(db, target);
    const float convertedTemperature = Units::normalizedTemperature(convertedCelsius);
    if (target != p.matId && convertedCelsius >= -54 && convertedCelsius <= 1200) {
      temperature[i] = convertedTemperature;
      p.matId = target;
      p.color = db.getMaterial(target).baseColor;
      ++stats_.convertedCells;
      changed_.push_back(static_cast<int>(i));
    }
  }
}
