#include "World.h"
#include "AqueousMixture.h"
#include "LiquidMixture.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {
float clamp01(float value) { return std::clamp(value, 0.0f, 1.0f); }
}

float World::porosity(int materialId) const {
  return MaterialDB::getInstance().getMaterial(materialId).porosity;
}

float World::getSoilSaturation(int x, int y) const {
  if (!inBounds(x, y))
    return 0.0f;
  const int index = getIndex(x, y);
  const float capacity = porosity(grid[index].matId);
  return capacity > 0.001f ? clamp01(soilWater[index] / capacity) : 0.0f;
}

float World::getPressure(int x, int y) const {
  return inBounds(x, y) ? pressureField[getIndex(x, y)] : 0.0f;
}

void World::releaseVapor(int x, float amount) {
  if (x < 0 || x >= width || amount <= 0.0f || atmosphericVapor.empty())
    return;
  auto &vapor = atmosphericVapor[static_cast<std::size_t>(x / 16)];
  vapor = std::min(3.0f, vapor + amount);
}

void World::prepareAtmosphere() {
  std::fill(atmosphericVapor.begin(), atmosphericVapor.end(), 0.f);
  std::fill(atmosphericCloud.begin(), atmosphericCloud.end(), 0.f);
  rainIntensity = 0;
}

void World::updateHydrology() {
  const auto &db = MaterialDB::getInstance();
  const LiquidMixture mixture(db);
  auto waterVolume = [&](const Particle &p) {
    float amount = 0;
    for (const auto &component : mixture.components(p))
      if (mixture.aqueous.contains(component.material))
        amount += component.volume;
    return amount;
  };
  auto takeWater = [&](Particle &p, float amount) {
    if (!mixture.mixed(p)) {
      p.volume -= amount;
      return;
    }
    auto parts = mixture.components(p);
    const float salt = mixture.aqueousFraction(p);
    for (auto &component : parts)
      if (mixture.aqueous.contains(component.material))
        component.volume = std::max(0.f, component.volume - amount);
    mixture.setComponents(p, parts[0].material, parts[0].volume, parts[1].material, parts[1].volume,
                          salt);
  };
  const int waterId = db.getId("Water");
  const int saltwaterId = db.getId("Saltwater");
  const int mudId = db.getId("Mud");
  const int soilId = db.getId("Soil");
  const int siltId = db.getId("Silt");
  const int shaleId = db.getId("Shale");
  const int fracturedId = db.getId("FracturedRock");
  soilWaterNext = soilWater;

  for (int y = 1; y < height - 1; ++y) {
    for (int x = 0; x < width; ++x) {
      const int index = getIndex(x, y);
      Particle &particle = grid[index];
      const int materialId = particle.matId;
      const float capacity = porosity(materialId);

      if (waterVolume(particle) > 0) {
        const bool mixed = mixture.mixed(particle);
        for (int offset : {0, -1, 1}) {
          const int nx = x + offset;
          const int ny = y + (offset == 0 ? 1 : 0);
          if (!inBounds(nx, ny))
            continue;
          const int target = getIndex(nx, ny);
          const auto &def = db.getMaterial(grid[target].matId);
          if (def.porosity < 0.025f || def.permeability <= 0.0f)
            continue;
          const float availability = std::max(0.0f, def.porosity - soilWaterNext[target]);
          const float absorbed =
              std::min({waterVolume(particle), availability, 0.036f + def.permeability * 0.13f});
          if (absorbed <= 0.0001f)
            continue;
          soilWaterNext[target] += absorbed;
          takeWater(particle, absorbed);
          changeHumidity(nx, ny, absorbed * 0.26f);
          wakeAt(nx, ny);
          if (mixed && waterVolume(particle) < .03f) {
            const float remainder = waterVolume(particle);
            atmosphericVapor[static_cast<std::size_t>(x / 16)] += remainder;
            takeWater(particle, remainder);
            wakeAt(x, y);
            break;
          }
          if (!mixed && particle.volume < 0.03f) {
            atmosphericVapor[static_cast<std::size_t>(x / 16)] += particle.volume;
            setParticle(x, y, 0);
            break;
          }
        }
      } else if (capacity > 0.01f && soilWater[index] > 0.0005f) {
        const auto &def = db.getMaterial(materialId);
        if (y + 1 < height) {
          const int below = getIndex(x, y + 1);
          const auto &under = db.getMaterial(grid[below].matId);
          if (under.porosity > 0.025f) {
            const float room = std::max(0.0f, under.porosity - soilWaterNext[below]);
            const float flux = std::min({room, soilWaterNext[index],
                                         0.005f * std::min(def.permeability, under.permeability)});
            soilWaterNext[index] -= flux;
            soilWaterNext[below] += flux;
          }
        }
        if (x + 1 < width) {
          const int right = getIndex(x + 1, y);
          const auto &neighbor = db.getMaterial(grid[right].matId);
          if (neighbor.porosity > 0.02f) {
            const float leftSaturation = soilWater[index] / capacity;
            const float rightSaturation = soilWater[right] / neighbor.porosity;
            const float transfer = (leftSaturation - rightSaturation) *
                                   std::min(def.permeability, neighbor.permeability) * 0.006f;
            const float signedTransfer =
                transfer > 0
                    ? std::min({transfer, soilWaterNext[index],
                                neighbor.porosity - soilWaterNext[right]})
                    : -std::min({-transfer, soilWaterNext[right], capacity - soilWaterNext[index]});
            soilWaterNext[index] -= signedTransfer;
            soilWaterNext[right] += signedTransfer;
          }
        }
        if (y > 0 && grid[getIndex(x, y - 1)].matId == 0) {
          const float evaporated =
              std::min(soilWaterNext[index], (0.0004f + 0.001f * daylight) *
                                                 (0.2f + std::max(0.0f, getTemperature(x, y))));
          soilWaterNext[index] -= evaporated;
          atmosphericVapor[static_cast<std::size_t>(x / 16)] += evaporated;
        }
      }
    }
  }

  soilWater.swap(soilWaterNext);
  for (int y = 1; y < height - 1; ++y)
    for (int x = 1; x < width - 1; ++x) {
      const int index = getIndex(x, y);
      const int materialId = grid[index].matId;
      const float capacity = porosity(materialId);
      if (capacity < 0.08f || soilWater[index] < capacity * 0.92f)
        continue;
      const int above = getIndex(x, y - 1);
      const int side = (std::rand() & 1) ? 1 : -1;
      const bool exposed = grid[above].matId == waterId || grid[above].matId == saltwaterId ||
                           grid[getIndex(x + side, y)].matId == 0;
      if (!exposed)
        continue;
      if ((materialId == soilId || materialId == siltId) && std::rand() % 950 == 0) {
        const float amount = soilWater[index];
        soilWater[index] = 0;
        setParticle(x, y, mudId);
        grid[index].volume = std::max(0.35f, amount);
      } else if (materialId == shaleId &&
                 pressureField[index] > db.getMaterial(materialId).pressureResistance &&
                 std::rand() % 3000 == 0)
        setParticle(x, y, fracturedId);
    }

  for (int y = 0; y < height - 1; ++y)
    for (int x = 0; x < width; ++x) {
      const int index = getIndex(x, y);
      Particle &p = grid[index];
      if (waterVolume(p) <= 0 || y == 0 || grid[index - width].matId != 0)
        continue;
      const bool mixed = mixture.mixed(p);
      const float evaporation =
          std::min(waterVolume(p), (0.001f + 0.002f * daylight) *
                                       (0.2f + std::max(0.0f, getTemperature(x, y))) *
                                       (1.0f + std::abs(wind) * 0.1f));
      takeWater(p, evaporation);
      atmosphericVapor[static_cast<std::size_t>(x / 16)] += evaporation;
      if (mixed && waterVolume(p) < .025f) {
        const float remainder = waterVolume(p);
        atmosphericVapor[static_cast<std::size_t>(x / 16)] += remainder;
        takeWater(p, remainder);
        wakeAt(x, y);
      } else if (!mixed && p.volume < 0.025f) {
        atmosphericVapor[static_cast<std::size_t>(x / 16)] += p.volume;
        setParticle(x, y, 0);
      }
    }
  if (++pressureTickCounter >= 1) {
    pressureTickCounter = 0;
    updatePressure();
  }
}

void World::updatePressure() {
  const auto &db = MaterialDB::getInstance();
  const AqueousMixture aqueous(db);
  const LiquidMixture mixture(db);
  for (int x = 0; x < width; ++x) {
    float fluidHead = 0.0f;
    float overburden = 0.0f;
    for (int y = 0; y < height; ++y) {
      const int index = getIndex(x, y);
      const auto &particle = grid[index];
      const auto &def = db.getMaterial(particle.matId);
      const bool liquid = def.state == MatterState::Liquid;
      const bool gas = def.state == MatterState::Gas || def.state == MatterState::Plasma;
      const float density = mixture.mixed(particle)            ? mixture.density(particle) / 1000.f
                            : aqueous.contains(particle.matId) ? aqueous.density(particle) / 1000.f
                                                               : def.density;
      if (liquid) {
        const auto &solvedPressure = liquidSolver.pressures();
        fluidHead =
            solvedPressure.size() == grid.size()
                ? std::max(0.0f, solvedPressure[index]) / 200000.0f
                : std::min(1.0f, fluidHead + 0.0041f * gravityScale * std::max(0.25f, density) *
                                                 particle.volume);
        overburden *= 0.85f;
      } else if (gas) {
        fluidHead = std::max(0.0f, fluidHead - 0.025f);
        overburden *= 0.94f;
      } else if (particle.matId) {
        fluidHead *= 0.14f;
        overburden = std::min(0.94f, overburden + std::max(0.0f, def.density) * 0.00042f *
                                                      def.pressureResponse);
      } else {
        fluidHead = 0.0f;
        overburden *= 0.84f;
      }
      const float saturation = getSoilSaturation(x, y);
      const float motion =
          (particle.velocityX * particle.velocityX + particle.velocityY * particle.velocityY) *
          std::min(4.0f, std::abs(density)) * 0.004f;
      const float atmosphere = gas ? 0.025f + (0.065f + def.compressibility * 0.050f) *
                                                  std::max(0.0f, getTemperature(x, y))
                                   : 0.0f;
      pressureField[index] =
          clamp01(fluidHead + overburden + saturation * 0.27f + atmosphere + motion);
      if (liquid && fluidHead > 0.45f && y > 1 && y < height - 1 && std::rand() % 600 == 0) {
        for (int side : {-1, 1}) {
          if (!inBounds(x + side, y))
            continue;
          const int target = grid[getIndex(x + side, y)].matId;
          if (target == db.getId("Brick") || target == db.getId("Concrete") ||
              target == db.getId("Wall") || target == db.getId("Glass"))
            damageStructure(x + side, y, fluidHead * def.pressureResponse * 0.10f);
        }
      }
    }
  }
}
