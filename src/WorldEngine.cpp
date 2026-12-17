#include "CpuParallel.h"
#include "World.h"
#include "LiquidMixture.h"
#include "Units.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <utility>

namespace {
float clamp01(float value) { return std::clamp(value, 0.0f, 1.0f); }
std::uint32_t hash32(std::uint32_t value) {
  value ^= value >> 16;
  value *= 0x7feb352du;
  value ^= value >> 15;
  value *= 0x846ca68bu;
  return value ^ (value >> 16);
}

struct PhaseWrite {
  int index = 0;
  Particle particle;
  float temperature = 0, humidity = 0, nutrients = 0, soil = 0;
};
struct PhasePlan {
  std::array<PhaseWrite, 4> writes{};
  int count = 0;
};
bool planPhases(PhasePlan &plan, const std::vector<Particle> &grid, int width, int height,
                int index, const Particle &before, std::array<LiquidMixture::Component, 2> parts,
                std::array<float, 2> temperatures, float salinity, float humidity, float nutrients,
                float soil, int excludedA, int excludedB, const LiquidMixture &mixture) {
  if (parts[0].material == 0)
    parts[0].volume = 0;
  if (parts[1].material == 0)
    parts[1].volume = 0;
  if (parts[0].volume <= 0) {
    std::swap(parts[0], parts[1]);
    std::swap(temperatures[0], temperatures[1]);
  }
  const bool split = parts[0].volume > 0 && parts[1].volume > 0 &&
                     parts[0].material != parts[1].material &&
                     (mixture.db.getMaterial(parts[0].material).state != MatterState::Liquid ||
                      mixture.db.getMaterial(parts[1].material).state != MatterState::Liquid);
  auto append = [&](int destination, LiquidMixture::Component a, LiquidMixture::Component b,
                    float temperature) {
    if (plan.count >= static_cast<int>(plan.writes.size()))
      return false;
    auto &out = plan.writes[plan.count++];
    out.index = destination;
    out.particle = before;
    mixture.setComponents(out.particle, a.material, a.volume, b.material, b.volume, salinity);
    out.particle.electricCharge =
        out.particle.matId && before.volume > 0
            ? before.electricCharge * std::min(1.f, out.particle.volume / before.volume)
            : 0;
    out.particle.updated_this_frame = true;
    if (out.particle.matId != before.matId) {
      const auto &material = mixture.db.getMaterial(out.particle.matId);
      out.particle.lifetime_counter = material.lifetime > 0 ? material.lifetime : -1.f;
      out.particle.burnResidue = 0;
      out.particle.anchored = false;
      out.particle.damage = 0;
    }
    out.temperature = temperature;
    out.humidity = humidity;
    out.nutrients = nutrients;
    out.soil = soil;
    return true;
  };
  if (!split) {
    const float total = parts[0].volume + parts[1].volume;
    const float temperature =
        total > 0 ? (parts[0].volume * temperatures[0] + parts[1].volume * temperatures[1]) / total
                  : temperatures[0];
    return append(index, parts[0], parts[1], temperature);
  }
  const int x = index % width, y = index / width;
  for (const auto offset : {std::pair<int, int>{0, -1}, {-1, 0}, {1, 0}, {0, 1}}) {
    const int nx = x + offset.first, ny = y + offset.second;
    if (nx < 0 || ny < 0 || nx >= width || ny >= height)
      continue;
    const int destination = ny * width + nx;
    if (destination == excludedA || destination == excludedB || grid[destination].matId)
      continue;
    bool occupied = false;
    for (int i = 0; i < plan.count; ++i)
      occupied = occupied || plan.writes[i].index == destination;
    if (occupied)
      continue;
    return append(index, parts[0], {}, temperatures[0]) &&
           append(destination, parts[1], {}, temperatures[1]);
  }
  return false;
}

}

World::World(int w, int h) : width(0), height(0) { resize(w, h); }

RigidBodySystem::Grid World::rigidGrid() {
  return {width,
          height,
          grid,
          {&tempA, &tempB},
          {&humidA, &humidB},
          {&nutA, &nutB},
          {&soilWater, &soilWaterNext},
          &liquidSolver.pressures(),
          true,
          wind * 5.f,
          &windField};
}

void World::synchronizeRigidCache() const {

  auto state = const_cast<World *>(this)->rigidGrid();
  rigidBodies.synchronize(state);
}

float World::getClockHour() const {
  constexpr float radiansPerHour = 6.28318530718f / 24.0f;
  float hours = std::fmod(timeOfDay / radiansPerHour + 6.0f, 24.0f);
  return hours < 0.0f ? hours + 24.0f : hours;
}

void World::setClockHour(float hour) {
  const float safe = std::fmod(std::max(0.0f, hour), 24.0f);
  timeOfDay = (safe - 6.0f) * (6.28318530718f / 24.0f);
  daylight = clamp01(0.5f + 0.5f * std::sin(timeOfDay));
}

void World::resize(int w, int h) {
  ++visualRevision;
  surfaceDirty = true;
  rigidBodies.reset();
  liquidSolver.reset();
  windField.reset();
  projectileSystem.reset();
  anatomy.reset();
  pendingSimulationSeconds = 0.0;
  simulationSteps = 0;
  width = std::clamp(w, 64, 1024);
  height = std::clamp(h, 64, 1024);
  const int count = width * height;
  grid.assign(count, Particle{});
  pixelData.assign(count * 4, 255);
  tempA.assign(count, 0.0f);
  tempB.assign(count, 0.0f);
  humidA.assign(count, 0.0f);
  humidB.assign(count, 0.0f);
  nutA.assign(count, 0.0f);
  nutB.assign(count, 0.0f);
  soilWater.assign(count, 0.0f);
  soilWaterNext.assign(count, 0.0f);
  pressureField.assign(count, 0.0f);
  structuralSupport.assign(count, 0);
  atmosphericVapor.assign((width + 15) / 16, 0.0f);
  atmosphericCloud.assign((width + 15) / 16, 0.0f);
  sprite = sf::Sprite();
  texture.create(width, height);
  sprite.setTexture(texture);
  chunksX = (width + CHUNK_SIZE - 1) / CHUNK_SIZE;
  chunksY = (height + CHUNK_SIZE - 1) / CHUNK_SIZE;
  chunks.assign(chunksX * chunksY, Chunk{});
  groundLevel = height > 512 ? 365 : static_cast<int>(height * 0.72f);
  hydrologyTickCounter = pressureTickCounter = 0;
  graphicsFrameCounter = 0;
  structuralTickCounter = 0;
  structuralActivityTicks = 0;
  emitterTickCounter = 0;
  for (auto &chunk : chunks)
    chunk.setDirty(true);
}

int World::getIndex(int x, int y) const { return y * width + x; }
bool World::inBounds(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height; }
void World::setScale(float x, float y) { sprite.setScale(x, y); }
void World::setPosition(float x, float y) { sprite.setPosition(x, y); }
void World::setGraphicsQuality(int quality) { graphicsQuality = std::clamp(quality, 0, 2); }
void World::setRenderTuning(bool glow, float lighting) {
  heatGlowEnabled = glow;
  lightingStrength = std::clamp(lighting, 0.35f, 1.65f);
}
void World::setGravityScale(float scale) { gravityScale = std::clamp(scale, 0.10f, 2.0f); }
sf::Vector2f World::getSpriteScale() const { return sprite.getScale(); }
sf::Vector2f World::getSpritePosition() const { return sprite.getPosition(); }
Particle &World::getParticleRef(int x, int y) {
  ++visualRevision;
  surfaceDirty = true;
  return grid[getIndex(x, y)];
}
Particle World::getParticle(int x, int y) const {
  return inBounds(x, y) ? grid[getIndex(x, y)] : Particle{};
}

void World::wakeAt(int x, int y) {
  if (!inBounds(x, y))
    return;
  ++visualRevision;
  const int minCX = std::max(0, x - 1) / CHUNK_SIZE;
  const int maxCX = std::min(width - 1, x + 1) / CHUNK_SIZE;
  const int minCY = std::max(0, y - 1) / CHUNK_SIZE;
  const int maxCY = std::min(height - 1, y + 1) / CHUNK_SIZE;
  for (int cy = minCY; cy <= maxCY; ++cy)
    for (int cx = minCX; cx <= maxCX; ++cx)
      chunks[cy * chunksX + cx].setDirty(true);
}

void World::setParticle(int x, int y, int materialId) {
  if (!inBounds(x, y))
    return;
  const auto &def = MaterialDB::getInstance().getMaterial(materialId);
  const int previousMaterial = grid[getIndex(x, y)].matId;
  if (previousMaterial == def.id && def.lifetime <= 0)
    return;
  surfaceDirty = true;
  rigidBodies.invalidate(getIndex(x, y));
  if (isStructural(previousMaterial) || isStructural(def.id))
    structuralActivityTicks = 240;
  Particle particle;
  particle.matId = def.id;
  particle.color = def.baseColor;
  if (def.colorVariance > 0) {
    const int variance = def.colorVariance;
    const std::uint32_t variation = hash32(seed ^ (static_cast<std::uint32_t>(x) * 73856093u) ^
                                           (static_cast<std::uint32_t>(y) * 19349663u) ^
                                           (static_cast<std::uint32_t>(def.id) * 83492791u));
    auto vary = [&](sf::Uint8 value, int shift) {
      return static_cast<sf::Uint8>(
          std::clamp(static_cast<int>(value) +
                         static_cast<int>((variation >> shift) % (2 * variance + 1)) - variance,
                     0, 255));
    };
    particle.color.r = vary(particle.color.r, 0);
    particle.color.g = vary(particle.color.g, 10);
    particle.color.b = vary(particle.color.b, 20);
  }
  particle.lifetime_counter =
      def.lifetime > 0 ? def.lifetime + std::rand() % std::max(1, def.lifetime / 2) : -1.0f;
  if (def.name == "Fire") {
    const int previous = grid[getIndex(x, y)].matId;
    const auto &burning = MaterialDB::getInstance().getMaterial(previous);
    if (burning.flammability) {
      particle.burnResidue = previous == MaterialDB::getInstance().getId("Wood")
                                 ? MaterialDB::getInstance().getId("Charcoal")
                             : (previous == MaterialDB::getInstance().getId("Oil") ||
                                previous == MaterialDB::getInstance().getId("Fuel") ||
                                previous == MaterialDB::getInstance().getId("Hydrogen"))
                                 ? 0
                                 : MaterialDB::getInstance().getId("Ash");
    }
  }
  grid[getIndex(x, y)] = particle;
  soilWater[getIndex(x, y)] = std::min(soilWater[getIndex(x, y)], def.porosity);
  if (def.initialTemperature <= 1.0f) {
    const int index = getIndex(x, y);
    tempA[index] = tempB[index] = def.initialTemperature;
  }
  wakeAt(x, y);
}

void World::swapParticles(int x1, int y1, int x2, int y2) {
  const int first = getIndex(x1, y1), second = getIndex(x2, y2);
  std::swap(grid[first], grid[second]);
  std::swap(soilWater[first], soilWater[second]);
  auto &temperature = usingBufferA ? tempA : tempB;
  std::swap(temperature[first], temperature[second]);
  grid[getIndex(x2, y2)].updated_this_frame = true;
  wakeAt(x1, y1);
  wakeAt(x2, y2);
}

bool World::tryMove(int x, int y, int nx, int ny, const MaterialDef &def) {
  if (!inBounds(nx, ny))
    return false;
  if (std::abs(nx - x) == 1 && std::abs(ny - y) == 1) {
    auto passable = [&](int px, int py) {
      const int id = grid[getIndex(px, py)].matId;
      if (!id)
        return true;
      const auto &other = MaterialDB::getInstance().getMaterial(id);
      if (other.state != MatterState::Liquid && other.state != MatterState::Gas &&
          other.state != MatterState::Plasma)
        return false;
      return def.state == MatterState::Gas || def.state == MatterState::Plasma
                 ? def.density < other.density
                 : def.density > other.density;
    };
    if (!passable(nx, y) && !passable(x, ny))
      return false;
  }
  const int targetId = grid[getIndex(nx, ny)].matId;
  const auto &target = MaterialDB::getInstance().getMaterial(targetId);
  if (targetId != 0) {
    if (target.state != MatterState::Liquid && target.state != MatterState::Gas &&
        target.state != MatterState::Plasma)
      return false;
    if (def.state == MatterState::Gas || def.state == MatterState::Plasma) {
      if (def.density >= target.density)
        return false;
    } else if (def.density <= target.density) {
      return false;
    }
  }
  swapParticles(x, y, nx, ny);
  return true;
}

bool World::reactAt(int x, int y, int materialId, const LiquidMixture &mixture) {
  static constexpr int dx[] = {-1, 1, 0, 0};
  static constexpr int dy[] = {0, 0, -1, 1};
  auto &db = MaterialDB::getInstance();
  const int origin = getIndex(x, y);
  auto mixedReaction = [&](int neighbor) -> bool {
    const auto beforeA = grid[origin], beforeB = grid[neighbor];
    if (!mixture.mixed(beforeA) && !mixture.mixed(beforeB))
      return false;
    const auto partsA = mixture.components(beforeA), partsB = mixture.components(beforeB);
    for (int a = 0; a < 2; ++a)
      for (int b = 0; b < 2; ++b) {
        if (neighbor == origin && b <= a)
          continue;
        if (partsA[a].volume <= 0 || partsB[b].volume <= 0)
          continue;
        const auto *reaction = db.getReaction(partsA[a].material, partsB[b].material);
        if (!reaction || reaction->probability <= 0)
          continue;
        const float temperatureA = getTemperature(x, y),
                    temperatureB = getTemperature(neighbor % width, neighbor / width);
        const float contactTemperature = (temperatureA + temperatureB) * .5f;
        const float humidity =
            (getHumidity(x, y) + getHumidity(neighbor % width, neighbor / width)) * .5f;
        if (contactTemperature < reaction->minTemperature ||
            contactTemperature > reaction->maxTemperature || humidity < reaction->minHumidity ||
            humidity > reaction->maxHumidity)
          continue;
        auto resultA = partsA, resultB = partsB;
        resultA[a].material = reaction->product1;
        if (neighbor == origin)
          resultA[b].material = reaction->product2;
        else
          resultB[b].material = reaction->product2;
        auto salinity = [&](const Particle &p, int product, int previous) {
          return mixture.aqueous.contains(product) && product != previous
                     ? float(product == mixture.aqueous.brine)
                     : mixture.aqueousFraction(p);
        };
        PhasePlan plan;
        auto planCell = [&](int index, const Particle &before,
                            std::array<LiquidMixture::Component, 2> result, int phase,
                            float temperature, float salt) {
          std::array<float, 2> temperatures = {temperature, temperature};
          temperatures[phase] += reaction->heatDelta;
          if (origin == neighbor)
            temperatures[1 - phase] += reaction->heatDelta;
          return planPhases(plan, grid, width, height, index, before, result, temperatures, salt,
                            getHumidity(index % width, index / width),
                            getNutrients(index % width, index / width), soilWater[index], origin,
                            neighbor, mixture);
        };
        float saltA = salinity(beforeA, reaction->product1, partsA[a].material);
        if (neighbor == origin && mixture.aqueous.contains(reaction->product2))
          saltA = salinity(beforeA, reaction->product2, partsA[b].material);
        if (!planCell(origin, beforeA, resultA, a, temperatureA, saltA))
          continue;
        if (neighbor != origin &&
            !planCell(neighbor, beforeB, resultB, b, temperatureB,
                      salinity(beforeB, reaction->product2, partsB[b].material)))
          continue;
        if (static_cast<float>(std::rand()) / RAND_MAX >= reaction->probability)
          continue;
        for (int n = 0; n < plan.count; ++n) {
          const auto &write = plan.writes[n];
          const int px = write.index % width, py = write.index / width;
          setParticle(px, py, write.particle.matId);
          grid[write.index] = write.particle;
          tempA[write.index] = tempB[write.index] = std::clamp(write.temperature, -1.f, 1.f);
          humidA[write.index] = humidB[write.index] = write.humidity;
          nutA[write.index] = nutB[write.index] = write.nutrients;
          soilWater[write.index] = soilWaterNext[write.index] = write.soil;
          wakeAt(px, py);
        }
        ++reactionEvents;
        return true;
      }
    return false;
  };
  if (mixture.mixed(grid[origin]) && mixedReaction(origin))
    return true;
  for (int i = 0; i < 4; ++i) {
    const int nx = x + dx[i], ny = y + dy[i];
    if (!inBounds(nx, ny))
      continue;
    if (mixture.mixed(grid[origin]) || mixture.mixed(grid[getIndex(nx, ny)])) {
      if (mixedReaction(getIndex(nx, ny)))
        return true;
      continue;
    }
    const auto *reaction = db.getReaction(materialId, grid[getIndex(nx, ny)].matId);
    if (!reaction || reaction->probability <= 0.0f)
      continue;
    const float contactTemperature = (getTemperature(x, y) + getTemperature(nx, ny)) * 0.5f;
    if (contactTemperature < reaction->minTemperature ||
        contactTemperature > reaction->maxTemperature)
      continue;
    if (reaction->minHumidity > 0.0f || reaction->maxHumidity < 1.0f) {
      const float contactHumidity = (getHumidity(x, y) + getHumidity(nx, ny)) * 0.5f;
      if (contactHumidity < reaction->minHumidity || contactHumidity > reaction->maxHumidity)
        continue;
    }
    wakeAt(x, y);
    if (static_cast<float>(std::rand()) / RAND_MAX < reaction->probability) {
      const int resultA = reaction->product1, resultB = reaction->product2;
      const Particle beforeA = grid[getIndex(x, y)], beforeB = grid[getIndex(nx, ny)];
      const float temperatureA = getTemperature(x, y), temperatureB = getTemperature(nx, ny);
      setParticle(x, y, resultA);
      setParticle(nx, ny, resultB);
      auto restorePayload = [&](int px, int py, const Particle &before, float temperature) {
        auto &after = grid[getIndex(px, py)];
        after.volume = before.volume;
        after.velocityX = before.velocityX;
        after.velocityY = before.velocityY;
        after.electricCharge = before.electricCharge;
        if (after.matId == before.matId)
          after.brineFraction = before.brineFraction;
        after.subcellX = before.subcellX;
        after.subcellY = before.subcellY;
        if (db.getMaterial(before.matId).state == MatterState::Solid &&
            db.getMaterial(after.matId).state == MatterState::Solid)
          after.anchored = before.anchored;
        changeTemperature(px, py, temperature + reaction->heatDelta - getTemperature(px, py));
      };
      if (resultA)
        restorePayload(x, y, beforeA, temperatureA);
      else if (reaction->heatDelta != 0)
        changeTemperature(x, y, reaction->heatDelta);
      if (resultB)
        restorePayload(nx, ny, beforeB, temperatureB);
      else if (reaction->heatDelta != 0)
        changeTemperature(nx, ny, reaction->heatDelta);
      grid[getIndex(x, y)].updated_this_frame = true;
      grid[getIndex(nx, ny)].updated_this_frame = true;
      ++reactionEvents;
      return true;
    }
  }
  return false;
}

bool World::transformAt(int x, int y, int materialId, const LiquidMixture &mixture) {
  const auto &db = MaterialDB::getInstance();
  const auto &def = db.getMaterial(materialId);
  const float temperature = getTemperature(x, y);
  const int index = getIndex(x, y);
  if (mixture.mixed(grid[index])) {
    const auto before = grid[index];
    const auto parts = mixture.components(before);
    auto transform = [&](int phase, int product, float heat, float probability) {
      auto result = parts;
      result[phase].material = product;
      std::array<float, 2> temperatures = {temperature, temperature};
      temperatures[phase] += heat;
      const float salinity = mixture.aqueous.contains(product) && product != parts[phase].material
                                 ? float(product == mixture.aqueous.brine)
                                 : mixture.aqueousFraction(before);
      PhasePlan plan;
      if (!planPhases(plan, grid, width, height, index, before, result, temperatures, salinity,
                      getHumidity(x, y), getNutrients(x, y), soilWater[index], index, index,
                      mixture))
        return false;
      if (static_cast<float>(std::rand()) / RAND_MAX >= probability)
        return false;
      for (int n = 0; n < plan.count; ++n) {
        const auto &write = plan.writes[n];
        const int px = write.index % width, py = write.index / width;
        setParticle(px, py, write.particle.matId);
        grid[write.index] = write.particle;
        tempA[write.index] = tempB[write.index] = std::clamp(write.temperature, -1.f, 1.f);
        humidA[write.index] = humidB[write.index] = write.humidity;
        nutA[write.index] = nutB[write.index] = write.nutrients;
        soilWater[write.index] = soilWaterNext[write.index] = write.soil;
        wakeAt(px, py);
      }
      ++reactionEvents;
      return true;
    };
    for (int phase = 0; phase < 2; ++phase) {
      const auto &material = db.getMaterial(parts[phase].material);
      if (temperature >= material.ignitionTemperature &&
          transform(phase, db.getId("Fire"), 0, material.ignitionProbability))
        return true;
      for (const auto &transition : db.getTransitions(parts[phase].material))
        if (temperature >= transition.minTemperature && temperature <= transition.maxTemperature &&
            transform(phase, transition.product, transition.heatDelta, transition.probability))
          return true;
    }
    return false;
  }
  if (def.ignitionTemperature <= 1.0f && temperature >= def.ignitionTemperature) {
    wakeAt(x, y);
    if (static_cast<float>(std::rand()) / RAND_MAX < def.ignitionProbability) {
      const auto before = grid[getIndex(x, y)];
      setParticle(x, y, db.getId("Fire"));
      auto &after = grid[getIndex(x, y)];
      after.volume = before.volume;
      after.velocityX = before.velocityX;
      after.velocityY = before.velocityY;
      after.electricCharge = after.matId ? before.electricCharge : 0;
      after.subcellX = before.subcellX;
      after.subcellY = before.subcellY;
      changeTemperature(x, y, temperature - getTemperature(x, y));
      after.updated_this_frame = true;
      ++reactionEvents;
      return true;
    }
  }
  for (const auto &transition : db.getTransitions(materialId)) {
    if (temperature < transition.minTemperature || temperature > transition.maxTemperature)
      continue;
    wakeAt(x, y);
    if (static_cast<float>(std::rand()) / RAND_MAX >= transition.probability)
      continue;
    const Particle before = grid[getIndex(x, y)];
    setParticle(x, y, transition.product);
    auto &after = grid[getIndex(x, y)];
    after.volume = before.volume;
    after.velocityX = before.velocityX;
    after.velocityY = before.velocityY;
    after.subcellX = before.subcellX;
    after.subcellY = before.subcellY;
    after.age = before.age;
    after.species = before.species;
    after.electricCharge = after.matId ? before.electricCharge : 0;
    if (def.state == MatterState::Solid &&
        db.getMaterial(transition.product).state == MatterState::Solid) {
      after.anchored = before.anchored;
      after.damage = before.damage;
    }

    changeTemperature(x, y, temperature + transition.heatDelta - getTemperature(x, y));
    after.updated_this_frame = true;
    ++reactionEvents;
    return true;
  }
  return false;
}

void World::clear() {
  ++visualRevision;
  surfaceDirty = true;
  rigidBodies.reset();
  liquidSolver.reset();
  windField.reset();
  projectileSystem.reset();
  anatomy.reset();
  pendingSimulationSeconds = 0.0;
  simulationSteps = 0;
  graphicsFrameCounter = 0;
  std::fill(grid.begin(), grid.end(), Particle{});
  for (auto *field : {&tempA, &tempB, &humidA, &humidB, &nutA, &nutB})
    std::fill(field->begin(), field->end(), 0.0f);
  for (auto *field : {&soilWater, &soilWaterNext, &pressureField})
    std::fill(field->begin(), field->end(), 0.0f);
  std::fill(atmosphericVapor.begin(), atmosphericVapor.end(), 0.0f);
  std::fill(atmosphericCloud.begin(), atmosphericCloud.end(), 0.0f);
  hydrologyTickCounter = pressureTickCounter = 0;
  structuralTickCounter = 0;
  structuralActivityTicks = 0;
  stormIntensity = 0.0f;
  stormTicks = 0;
  tornadoTicks = 0;
  tornadoX = 0.0f;
  recentEvents.clear();
  emitters.clear();
  emitterTickCounter = 0;
  rainIntensity = 0.0f;
  reactionEvents = 0;
  usingBufferA = true;
  fieldTickCounter = lifeTickCounter = weatherTickCounter = 0;
  for (auto &chunk : chunks)
    chunk.setDirty(true);
}

void World::createLaboratory(std::uint32_t worldSeed) {
  clear();
  environment = Environment::Laboratory;
  biome = Biome::Temperate;
  seed = worldSeed;
  elapsedTime = 0.0f;
  setClockHour(12.0f);
  daylight = 0.86f;
  dayNightEnabled = false;
  automaticWeather = false;
  rainEnabled = false;
  cloudiness = 0.0f;
  wind = 0.0f;
  climateOffset = 0.0f;
  ambientTemperature = 0.06f;
  ambientHumidity = 0.06f;
  groundLevel = height - 20;
  const int wallId = MaterialDB::getInstance().getId("Wall");
  for (int x = 0; x < width; ++x)
    for (int y = height - 8; y < height; ++y) {
      setParticle(x, y, wallId);
      grid[getIndex(x, y)].anchored = true;
    }
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < 5; ++x) {
      setParticle(x, y, wallId);
      setParticle(width - 1 - x, y, wallId);
      grid[getIndex(x, y)].anchored = true;
      grid[getIndex(width - 1 - x, y)].anchored = true;
    }
  structuralActivityTicks = 0;
  prepareAtmosphere();
  updatePressure();
  logEvent("Laboratorio iniciado");
}

void World::update(float dt) {
  if (!std::isfinite(dt) || dt <= 0.0f)
    return;

  pendingSimulationSeconds += static_cast<double>(dt);
  constexpr double step = 1.0 / 60.0;
  while (pendingSimulationSeconds + 1e-9 >= step) {
    pendingSimulationSeconds = std::max(0.0, pendingSimulationSeconds - step);
    stepSimulation();
    ++simulationSteps;
  }
}

void World::advanceFixedStep() {
  stepSimulation();
  ++simulationSteps;
}

void World::stepSimulation() {
  using Clock = std::chrono::steady_clock;
  const auto start = Clock::now();
  auto milliseconds = [](auto from, auto to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
  };
  constexpr float dt = fixedTimeStep();
  elapsedTime += dt;
  updateEmitters();
  environment = Environment::Laboratory;
  dayNightEnabled = automaticWeather = rainEnabled = false;
  cloudiness = 0;
  stormIntensity = rainIntensity = 0;
  stormTicks = tornadoTicks = 0;
  daylight = clamp01(daylight);
  if (++hydrologyTickCounter >= 18) {
    hydrologyTickCounter = 0;
    updateHydrology();
  }
  const auto environmentEnd = Clock::now();
  windField.step(width, height, grid, usingBufferA ? tempA : tempB, wind * 5.f, dt, elapsedTime);
  const auto windEnd = Clock::now();
  projectileSystem.step(*this, dt);
  const auto projectileEnd = Clock::now();
  anatomy.beforePhysics(*this, dt);
  const auto anatomyPrepared = Clock::now();
  updateStructures();
  if (structuralActivityTicks > 0)
    --structuralActivityTicks;
  const auto structuresEnd = Clock::now();
  double gasMs = 0;

  std::vector<unsigned char> active(chunks.size(), 0);
  for (std::size_t i = 0; i < chunks.size(); ++i) {
    const int cx = static_cast<int>(i) % chunksX;
    const int cy = static_cast<int>(i) / chunksX;
    bool windActive = false;
    for (int ty = cy * CHUNK_SIZE / WindField::tileSize;
         ty < std::min(windField.tileHeight(), (cy + 1) * CHUNK_SIZE / WindField::tileSize) &&
         !windActive;
         ++ty)
      for (int tx = cx * CHUNK_SIZE / WindField::tileSize;
           tx < std::min(windField.tileWidth(), (cx + 1) * CHUNK_SIZE / WindField::tileSize);
           ++tx) {
        const auto air = windField.velocities()[ty * windField.tileWidth() + tx];
        if (std::abs(air.x) + std::abs(air.y) > .05f) {
          windActive = true;
          break;
        }
      }
    if (!chunks[i].isDirty() && !windActive)
      continue;
    active[i] = 1;
    chunks[i].setDirty(false);
    for (int y = cy * CHUNK_SIZE; y < std::min((cy + 1) * CHUNK_SIZE, height); ++y)
      for (int x = cx * CHUNK_SIZE; x < std::min((cx + 1) * CHUNK_SIZE, width); ++x)
        grid[getIndex(x, y)].updated_this_frame = false;
  }

  auto &db = MaterialDB::getInstance();
  const int fireId = db.getId("Fire");
  const LiquidMixture stepMixture(db);
  for (int cy = chunksY - 1; cy >= 0; --cy) {
    for (int cx = 0; cx < chunksX; ++cx) {
      if (!active[cy * chunksX + cx])
        continue;
      const int xMin = cx * CHUNK_SIZE;
      const int xMax = std::min(xMin + CHUNK_SIZE, width);
      const int yMin = cy * CHUNK_SIZE;
      const int yMax = std::min(yMin + CHUNK_SIZE, height);
      for (int y = yMax - 1; y >= yMin; --y) {
        const int direction = std::rand() % 2 == 0 ? 1 : -1;
        for (int xi = 0; xi < xMax - xMin; ++xi) {
          const int x = direction > 0 ? xMin + xi : xMax - 1 - xi;
          Particle &p = grid[getIndex(x, y)];
          if (p.matId == 0 || p.updated_this_frame)
            continue;
          const int materialId = p.matId;
          const auto &def = db.getMaterial(materialId);
          if (def.lifetime > 0) {
            wakeAt(x, y);
            if (--p.lifetime_counter <= 0) {
              const int residue = p.burnResidue;
              setParticle(x, y,
                          residue > 0 ? residue
                                      : (def.state == MatterState::Plasma && std::rand() % 100 < 35
                                             ? db.getId("Smoke")
                                             : 0));
              continue;
            }
          }
          if (reactAt(x, y, materialId, stepMixture))
            continue;
          if ((def.hasTransitions || def.ignitionProbability > 0.0f || p.secondaryMatId > 0) &&
              transformAt(x, y, materialId, stepMixture))
            continue;
          if (materialId == fireId && p.burnResidue != 0) {
            wakeAt(x, y);
            continue;
          }
          if (p.anchored)
            continue;
          if (def.state == MatterState::Gas || def.state == MatterState::Plasma) {
            if (detailedTimings) {
              const auto gasStart = Clock::now();
              updateGasMotion(x, y, def);
              gasMs += milliseconds(gasStart, Clock::now());
            } else
              updateGasMotion(x, y, def);
            continue;
          }
          if (def.state == MatterState::Liquid)
            continue;
          if (def.state == MatterState::Granular && !p.anchored) {
            const int below = y + 1 < height ? grid[getIndex(x, y + 1)].matId : -1;
            const auto &belowDef = db.getMaterial(below);
            const bool falling =
                below == 0 ||
                (below > 0 &&
                 (belowDef.state == MatterState::Liquid || belowDef.state == MatterState::Gas) &&
                 def.density > belowDef.density);
            if (falling) {
              p.velocityY = std::min(6.0f, p.velocityY + 0.52f * gravityScale);
              p.velocityX *= 0.97f;
            } else {
              p.velocityY = std::min(p.velocityY, 0.0f);
              p.velocityX *= std::clamp(1.0f - def.friction * 0.09f, 0.84f, 0.98f);
            }
            auto air = windField.sample(x, y - 1);
            if (air.x == 0 && air.y == 0) {
              const auto a = windField.sample(x - 1, y), b = windField.sample(x + 1, y);
              air = std::hypot(a.x, a.y) > std::hypot(b.x, b.y) ? a : b;
            }
            constexpr float velocityUnit = Units::CellMeters * Units::SimulationHz;
            const float relativeX = air.x - p.velocityX * velocityUnit;
            const float relativeY = air.y - p.velocityY * velocityUnit;
            const float dragScale =
                .5f * 1.2f / (1000.f * std::max(.05f, def.density) * Units::CellMeters);
            const float speed = std::hypot(relativeX, relativeY);
            float ax = dragScale * relativeX * speed, ay = dragScale * relativeY * speed;
            if (!falling)
              ax = std::copysign(std::max(0.f, std::abs(ax) - std::max(0.f, def.friction) *
                                                                  (9.81f * gravityScale + ay)),
                                 ax);
            const float conversion = dt / velocityUnit;
            p.velocityX = std::clamp(p.velocityX + ax * conversion, -12.f, 12.f);
            p.velocityY = std::clamp(p.velocityY + ay * conversion, -12.f, 12.f);
          }
          if (!isStructural(materialId) &&
              (std::abs(p.velocityX) >= 0.08f || std::abs(p.velocityY) >= 0.08f) &&
              integrateMotion(x, y, def))
            continue;
          if (def.state == MatterState::Granular) {
            const int side = std::abs(p.velocityX) > .08f ? (p.velocityX > 0 ? 1 : -1)
                                                          : (std::rand() % 2 == 0 ? 1 : -1);
            if (tryMove(x, y, x, y + 1, def) || tryMove(x, y, x + side, y + 1, def) ||
                tryMove(x, y, x - side, y + 1, def))
              continue;
          }
        }
      }
    }
  }

  const auto cellsEnd = Clock::now();
  liquidSolver.step(width, height, grid, usingBufferA ? tempA : tempB,
                    usingBufferA ? humidA : humidB, usingBufferA ? nutA : nutB, soilWater,
                    gravityScale, dt, &windField);
  for (int index : liquidSolver.changedCells())
    wakeAt(index % width, index / width);
  const auto transportEnd = Clock::now();
  if (++fieldTickCounter >= 12) {
    fieldTickCounter = 0;
    updateFields();
  }
  const auto fieldsEnd = Clock::now();
  electricity.step(width, height, grid, usingBufferA ? tempA : tempB, dt);
  const auto electricEnd = Clock::now();
  materialCuring.step(width, height, grid, usingBufferA ? tempA : tempB,
                      usingBufferA ? humidA : humidB, soilWater, dt);
  for (int index : materialCuring.changedCells())
    wakeAt(index % width, index / width);
  const auto curingEnd = Clock::now();
  anatomy.step(*this, dt);
  const auto end = Clock::now();
  stepTimings = {milliseconds(start, environmentEnd),
                 milliseconds(anatomyPrepared, structuresEnd),
                 milliseconds(structuresEnd, transportEnd),
                 milliseconds(transportEnd, fieldsEnd),
                 gasMs,
                 milliseconds(cellsEnd, transportEnd),
                 milliseconds(structuresEnd, cellsEnd),
                 milliseconds(environmentEnd, windEnd),
                 milliseconds(fieldsEnd, electricEnd),
                 milliseconds(electricEnd, curingEnd),
                 milliseconds(projectileEnd, anatomyPrepared) + milliseconds(curingEnd, end),
                 milliseconds(windEnd, projectileEnd)};
}

float World::neighborAverage(const std::vector<float> &values, int x, int y) const {
  float sum = 0.0f;
  int n = 0;
  for (int d = 0; d < 4; ++d) {
    const int nx = x + (d == 0) - (d == 1);
    const int ny = y + (d == 2) - (d == 3);
    if (inBounds(nx, ny)) {
      sum += values[getIndex(nx, ny)];
      ++n;
    }
  }
  return n ? sum / n : 0.0f;
}

float World::getTemperature(int x, int y) const {
  return inBounds(x, y) ? (usingBufferA ? tempA : tempB)[getIndex(x, y)] : 0;
}
float World::getHumidity(int x, int y) const {
  return inBounds(x, y) ? (usingBufferA ? humidA : humidB)[getIndex(x, y)] : 0;
}
float World::getNutrients(int x, int y) const {
  return inBounds(x, y) ? (usingBufferA ? nutA : nutB)[getIndex(x, y)] : 0;
}
void World::changeNutrients(int x, int y, float amount) {
  ++visualRevision;
  if (inBounds(x, y))
    (usingBufferA ? nutA : nutB)[getIndex(x, y)] = clamp01(getNutrients(x, y) + amount);
}
void World::changeHumidity(int x, int y, float amount) {
  ++visualRevision;
  if (inBounds(x, y))
    (usingBufferA ? humidA : humidB)[getIndex(x, y)] = clamp01(getHumidity(x, y) + amount);
}

void World::consumeSoilWater(int x, int y, float amount) {
  if (!inBounds(x, y) || amount <= 0.0f)
    return;
  const int index = getIndex(x, y);
  soilWater[index] = std::max(0.0f, soilWater[index] - amount);
  wakeAt(x, y);
}

void World::changeTemperature(int x, int y, float amount) {
  if (!inBounds(x, y) || amount == 0.0f)
    return;
  const int index = getIndex(x, y);
  const float result = std::clamp(getTemperature(x, y) + amount, -1.0f, 1.0f);
  tempA[index] = tempB[index] = result;
  wakeAt(x, y);
}

void World::updateFields() {
  const auto &tSrc = usingBufferA ? tempA : tempB;
  auto &tDst = usingBufferA ? tempB : tempA;
  const auto &hSrc = usingBufferA ? humidA : humidB;
  auto &hDst = usingBufferA ? humidB : humidA;
  const auto &nSrc = usingBufferA ? nutA : nutB;
  auto &nDst = usingBufferA ? nutB : nutA;
  const auto &db = MaterialDB::getInstance();
  struct FieldMaterial {
    float heatCapacity, thermalConductivity, porosity;
    bool fire, wet, soil, peat, compost;
    float ignitionTemperature;
    const std::vector<TransitionDef> *transitions;
  };
  std::array<FieldMaterial, 257> materials;
  for (int id = 0; id < static_cast<int>(materials.size()); ++id) {
    const auto &def = db.getMaterial(id);
    materials[id] = {def.heatCapacity,
                     def.thermalConductivity,
                     def.porosity,
                     def.name == "Fire",
                     def.name == "Water" || def.name == "Saltwater" || def.name == "Steam",
                     def.name == "Soil" || def.name == "Mud",
                     def.name == "Peat",
                     def.name == "Compost",
                     def.ignitionProbability > 0 ? def.ignitionTemperature : 2.0f,
                     &db.getTransitions(id)};
  }
  const float effectiveAmbient = std::clamp(ambientTemperature + climateOffset, -1.0f, 1.0f);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const int i = getIndex(x, y);
      auto material = materials[static_cast<unsigned>(grid[i].matId) < 256u ? grid[i].matId : 256];
      const float fraction = grid[i].secondaryMatId > 0 ? grid[i].secondaryFraction : 0;
      if (fraction > 0) {
        const auto &secondary = materials[grid[i].secondaryMatId];
        material.heatCapacity += (secondary.heatCapacity - material.heatCapacity) * fraction;
        material.thermalConductivity +=
            (secondary.thermalConductivity - material.thermalConductivity) * fraction;
        material.porosity += (secondary.porosity - material.porosity) * fraction;
        material.wet = material.wet || secondary.wet;
      }
      const float capacity = material.heatCapacity;
      float heatExchange = 0.0f;
      float humiditySum = 0.0f, nutrientSum = 0.0f;
      int neighborCount = 0;
      for (int d = 0; d < 4; ++d) {
        const int nx = x + (d == 0) - (d == 1);
        const int ny = y + (d == 2) - (d == 3);
        if (!inBounds(nx, ny))
          continue;
        const int ni = getIndex(nx, ny);
        const auto &neighbor =
            materials[static_cast<unsigned>(grid[ni].matId) < 256u ? grid[ni].matId : 256];
        float conductivity = neighbor.thermalConductivity;
        if (grid[ni].secondaryMatId > 0)
          conductivity += (materials[grid[ni].secondaryMatId].thermalConductivity - conductivity) *
                          grid[ni].secondaryFraction;
        heatExchange += (tSrc[ni] - tSrc[i]) * std::min(material.thermalConductivity, conductivity);
        humiditySum += hSrc[ni];
        nutrientSum += nSrc[ni];
        ++neighborCount;
      }
      float temp = tSrc[i] + 0.21f * heatExchange / capacity;
      const float cooling = grid[i].matId == 0 ? 0.025f : 0.003f;
      temp += (effectiveAmbient - temp) * cooling + daylight * 0.0003f;
      float humidity = hSrc[i] * 0.90f +
                       (neighborCount ? humiditySum / neighborCount : 0.0f) * 0.09f +
                       ambientHumidity * 0.01f;
      float nutrients =
          nSrc[i] * 0.93f + (neighborCount ? nutrientSum / neighborCount : 0.0f) * 0.065f;
      if (material.fire)
        temp = std::max(temp, 0.97f);
      if (material.wet)
        humidity = 1.0f;
      if (material.soil) {
        nutrients = std::max(nutrients, 0.60f);
        humidity = std::max(humidity, ambientHumidity * 0.38f);
      }
      if (material.porosity > 0.01f)
        humidity = std::max(humidity, clamp01(soilWater[i] / material.porosity) * 0.88f);
      if (material.peat)
        nutrients = std::max(nutrients, 0.79f);
      if (material.compost)
        nutrients = 1.0f;
      tDst[i] = std::clamp(temp, -1.0f, 1.0f);
      hDst[i] = clamp01(humidity);
      nDst[i] = clamp01(nutrients);
      if (grid[i].matId != 0) {
        bool thermalReaction = tDst[i] >= material.ignitionTemperature;
        for (const auto &transition : *material.transitions)
          if (transition.probability > 0 && tDst[i] >= transition.minTemperature &&
              tDst[i] <= transition.maxTemperature) {
            thermalReaction = true;
            break;
          }
        if (grid[i].secondaryMatId > 0) {
          const auto &secondary = materials[grid[i].secondaryMatId];
          thermalReaction = thermalReaction || tDst[i] >= secondary.ignitionTemperature;
          for (const auto &transition : *secondary.transitions)
            thermalReaction = thermalReaction ||
                              (transition.probability > 0 && tDst[i] >= transition.minTemperature &&
                               tDst[i] <= transition.maxTemperature);
        }
        if (thermalReaction || std::abs(tDst[i] - tSrc[i]) > 0.015f)
          wakeAt(x, y);
      }
    }
  }
  usingBufferA = !usingBufferA;
}

WorldStats World::getStats() const {
  WorldStats stats;
  stats.daylight = daylight;
  stats.rainIntensity = rainIntensity;
  stats.stormIntensity = stormIntensity;
  stats.tornadoActive = tornadoTicks > 0;
  stats.reactions = reactionEvents;
  for (float cloud : atmosphericCloud)
    stats.cloudCover += cloud;
  stats.cloudCover /= std::max<std::size_t>(1, atmosphericCloud.size());
  const auto &db = MaterialDB::getInstance();
  for (const auto &particle : grid) {
    if (!particle.matId)
      continue;
    ++stats.particles;
    if (db.getMaterial(particle.matId).state == MatterState::Liquid)
      stats.liquidVolumeCells += particle.volume;
    if (std::abs(particle.velocityX) + std::abs(particle.velocityY) > 0.3f)
      ++stats.movingParticles;
  }
  float stored = 0, capacity = 0;
  for (std::size_t i = 0; i < grid.size(); ++i) {
    const float pore = porosity(grid[i].matId);
    if (pore > 0.0f) {
      capacity += pore;
      stored += soilWater[i];
    }
  }
  stats.soilMoisture = capacity > 0 ? clamp01(stored / capacity) : 0.0f;
  return stats;
}

void World::render(sf::RenderWindow &window) {
  using RenderClock = std::chrono::steady_clock;
  const auto renderStart = RenderClock::now();
  auto renderMs = [](auto a, auto b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
  };
  const std::array<float, 7> stamp = {elapsedTime, timeOfDay,        daylight, cloudiness,
                                      wind,        lightingStrength, 0.f};
  if (textureRevision == visualRevision && textureStep == simulationSteps &&
      textureStamp == stamp && textureMode == renderMode && textureQuality == graphicsQuality &&
      textureGlow == heatGlowEnabled) {
    if (renderMode == RenderMode::Normal)
      surfaceRenderer.drawWorld(window, sprite);
    else
      window.draw(sprite);
    const double elapsed = renderMs(renderStart, RenderClock::now());
    renderTimings = {0, 0, 0, 0, elapsed, elapsed, true};
    return;
  }
  const auto &t = usingBufferA ? tempA : tempB;
  const auto &h = usingBufferA ? humidA : humidB;
  const auto &n = usingBufferA ? nutA : nutB;
  const float light = 0.46f + daylight * 0.54f;
  const float dayWeight = clamp01(daylight);
  const float nightWeight = 1 - dayWeight;
  const auto &db = MaterialDB::getInstance();
  const int waterId = db.getId("Water"), saltwaterId = db.getId("Saltwater");
  const int fireId = db.getId("Fire"), lavaId = db.getId("Lava");
  const int moltenMetalId = db.getId("MoltenMetal");
  const int moltenGlassId = db.getId("MoltenGlass");
  const int glassId = db.getId("Glass");
  std::array<bool, 256> displayLiquid{}, displayCohesive{};
  for (int id = 1; id < 256; ++id) {
    displayLiquid[id] = db.getMaterial(id).state == MatterState::Liquid;
    displayCohesive[id] = isStructural(id);
  }
  const auto surfacesStart = RenderClock::now();
  if (renderMode == RenderMode::Normal &&
      (surfaceDirty || surfaceStep != simulationSteps || surfaceQuality != graphicsQuality ||
       surfaceLight != light * lightingStrength)) {
    surfaceStaticMask.resize(grid.size());
    for (std::size_t i = 0; i < grid.size(); ++i)
      surfaceStaticMask[i] = displayCohesive[grid[i].matId] ? 1 : 0;
    surfaceBodyCells.clear();
    for (std::size_t b = 0; b < rigidBodies.bodyCount(); ++b) {
      const auto &body = rigidBodies.body(b);
      if (body.anchored)
        continue;
      const float cosine = std::cos(body.angle), sine = std::sin(body.angle);
      for (const auto &cell : body.cells) {
        if (cell.gridIndex < 0 || cell.gridIndex >= width * height ||
            grid[cell.gridIndex].matId != cell.particle.matId)
          continue;
        surfaceStaticMask[cell.gridIndex] = 0;
        const auto &particle = grid[cell.gridIndex];
        surfaceBodyCells.push_back({body.x + cell.localX * cosine - cell.localY * sine + 0.5f,
                                    body.y + cell.localX * sine + cell.localY * cosine + 0.5f,
                                    body.angle, particle.color, particle.matId, particle.damage,
                                    cell.exposedEdges, particle.volume});
      }
    }
    surfaceRenderer.buildLiquids(grid, width, height, graphicsQuality, light * lightingStrength);
    surfaceRenderer.buildStaticSolids(grid, width, height, surfaceStaticMask, graphicsQuality,
                                      light * lightingStrength);
    surfaceRenderer.buildBodies(surfaceBodyCells, graphicsQuality, light * lightingStrength);
    surfaceStep = simulationSteps;
    surfaceQuality = graphicsQuality;
    surfaceLight = light * lightingStrength;
    surfaceDirty = false;
  }

  if (renderMode == RenderMode::Normal)
    surfaceRenderer.prepareEffects(grid, t, width, height, elapsedTime, graphicsQuality, daylight,
                                   heatGlowEnabled);
  const auto pixelsStart = RenderClock::now();
  const int tilesX = (width + 7) / 8;
  const int tilesY = (height + 7) / 8;
  if (heatGlowEnabled && graphicsQuality > 0 && renderMode == RenderMode::Normal &&
      !surfaceRenderer.effectsStats().active) {
    glowTiles.assign(tilesX * tilesY, 0);
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        const int material = grid[getIndex(x, y)].matId;
        if (material != fireId && material != lavaId && material != moltenMetalId &&
            material != moltenGlassId)
          continue;
        const float heatStrength = std::clamp((t[getIndex(x, y)] - 0.30f) / 0.70f, 0.0f, 1.0f);
        auto &tile = glowTiles[(y / 8) * tilesX + x / 8];
        tile = std::max(tile, static_cast<unsigned char>((material == fireId   ? 215
                                                          : material == lavaId ? 170
                                                                               : 130) *
                                                         heatStrength));
      }
    const std::vector<unsigned char> emitters = glowTiles;
    for (int pass = 0; pass < graphicsQuality + 1; ++pass) {
      glowBuffer = glowTiles;
      for (int ty = 0; ty < tilesY; ++ty)
        for (int tx = 0; tx < tilesX; ++tx) {
          int sum = glowTiles[ty * tilesX + tx] * 4;
          int weight = 4;
          for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
              if ((dx || dy) && tx + dx >= 0 && tx + dx < tilesX && ty + dy >= 0 &&
                  ty + dy < tilesY) {
                sum += glowTiles[(ty + dy) * tilesX + tx + dx];
                ++weight;
              }
          glowBuffer[ty * tilesX + tx] = static_cast<unsigned char>(
              std::max(static_cast<int>(emitters[ty * tilesX + tx]), sum / weight));
        }
      glowTiles.swap(glowBuffer);
    }
  }

  cpuParallelFor(grid.size(), [&](std::size_t first, std::size_t last) {
    const int firstRow = static_cast<int>(first / width);
    const int lastRow = static_cast<int>((last + width - 1) / width);
    for (int y = firstRow; y < lastRow; ++y)
      for (int x = y == firstRow ? static_cast<int>(first % width) : 0;
           x < std::min(width, static_cast<int>(last) - y * width); ++x) {
        const int i = getIndex(x, y);
        const int actualMaterial = grid[i].matId;
        const bool staticEdge =
            renderMode == RenderMode::Normal && surfaceStaticMask[i] &&
            (grid[i].volume < 1 || x == 0 || x + 1 == width || y == 0 || y + 1 == height ||
             !surfaceStaticMask[i - 1] || !surfaceStaticMask[i + 1] ||
             !surfaceStaticMask[i - width] || !surfaceStaticMask[i + width]);
        const bool overlay = renderMode == RenderMode::Normal &&
                             (displayLiquid[actualMaterial] || staticEdge ||
                              (displayCohesive[actualMaterial] && !surfaceStaticMask[i]));
        const int material = overlay ? 0 : actualMaterial;
        const auto &c = grid[i].color;
        float r = c.r, g = c.g, b = c.b;
        if (renderMode == RenderMode::Temperature) {
          r = std::max(0.0f, t[i]) * 255;
          g = 0;
          b = std::max(0.0f, -t[i]) * 255;
        } else if (renderMode == RenderMode::Humidity) {
          r = 0;
          g = h[i] * 170;
          b = h[i] * 255;
        } else if (renderMode == RenderMode::Nutrients) {
          r = n[i] * 70;
          g = n[i] * 225;
          b = n[i] * 65;
        } else if (renderMode == RenderMode::Saturation) {
          const float saturated = getSoilSaturation(x, y);
          r = 34.0f + saturated * 32.0f;
          g = 38.0f + saturated * 151.0f;
          b = 47.0f + saturated * 198.0f;
        } else if (renderMode == RenderMode::Pressure) {
          const float pressure = pressureField[i];
          r = pressure * 238.0f;
          g = pressure * 99.0f;
          b = 45.0f + pressure * 104.0f;
        } else if (renderMode == RenderMode::Stress) {
          const float damage = clamp01(grid[i].damage);
          r = material ? 28.0f + damage * 222.0f : 11.0f;
          g = material ? 115.0f - damage * 77.0f : 18.0f;
          b = grid[i].anchored ? 231.0f : material ? 75.0f - damage * 54.0f : 25.0f;
        } else if (renderMode == RenderMode::Velocity) {
          const float speed = clamp01(std::sqrt(grid[i].velocityX * grid[i].velocityX +
                                                grid[i].velocityY * grid[i].velocityY) /
                                      6.0f);
          r = material ? 32.0f + speed * 232.0f : 10.0f;
          g = material ? 75.0f + speed * 111.0f : 19.0f;
          b = material ? 91.0f + speed * 60.0f : 30.0f;
        } else if (!material) {
          const bool major = x % 64 == 0 || y % 64 == 0;
          const bool minor = x % 16 == 0 || y % 16 == 0;
          const float shade = major ? 28.f : minor ? 24.f : 22.f;
          r = shade;
          g = shade + 7.f;
          b = shade + 12.f;
        } else {
          float surfaceLight = material == fireId || material == lavaId ||
                                       material == moltenMetalId || material == moltenGlassId
                                   ? 1.0f
                                   : light;
          surfaceLight = std::clamp(surfaceLight * lightingStrength, 0.08f, 1.65f);
          if (graphicsQuality > 0 && y > 0 && material && grid[i - width].matId == 0 &&
              material != fireId) {
            surfaceLight = std::min(1.12f, surfaceLight * 1.10f);
          } else if (graphicsQuality >= 2 && x > 0 && y > 0 && material && grid[i - 1].matId != 0 &&
                     grid[i - width].matId != 0) {
            surfaceLight *= 0.94f;
          }
          const float moistureShade = getSoilSaturation(x, y);
          const float wetDarkening = 1.0f - moistureShade * 0.35f;
          r *= surfaceLight * wetDarkening;
          g *= surfaceLight * wetDarkening;
          b *= surfaceLight * wetDarkening;
          if (material == waterId || material == saltwaterId) {
            const float depthOpacity =
                0.56f + 0.44f * std::sqrt(std::clamp(grid[i].volume, 0.0f, 1.0f));
            r *= depthOpacity;
            g *= depthOpacity;
            b *= depthOpacity;
          }
          if (material == lavaId || material == moltenMetalId || material == moltenGlassId) {
            const float hot = clamp01((t[i] - 0.32f) / 0.68f);
            r *= 0.42f + 0.58f * hot;
            g *= 0.25f + 0.75f * hot;
            b *= 0.32f + 0.68f * hot;
          }
          if (grid[i].damage > 0.09f) {
            const float damage = std::clamp(grid[i].damage, 0.0f, 1.8f);
            const unsigned crack = hash32(static_cast<std::uint32_t>(x * 73856093u) ^
                                          static_cast<std::uint32_t>(y * 19349663u) ^ seed);
            const float fracture = crack % 100u < static_cast<unsigned>(damage * 36.0f)
                                       ? 0.34f
                                       : (1.0f - damage * 0.13f);
            r *= fracture;
            g *= fracture;
            b *= fracture;
          }
          if ((material == waterId || material == saltwaterId) && y > 0 &&
              grid[i - width].matId == 0) {
            const float shimmer = 0.5f + 0.5f * std::sin(x * 0.31f + elapsedTime * 2.4f);
            const float highlight = (12.0f + 27.0f * shimmer) * dayWeight;
            r += highlight * 0.60f;
            g += highlight;
            b += highlight;
          } else if (material == glassId) {
            b += 12.0f * dayWeight;
          }
        }
        if (heatGlowEnabled && graphicsQuality > 0 && renderMode == RenderMode::Normal &&
            !surfaceRenderer.effectsStats().active) {
          const int tx = x / 8;
          const int ty = y / 8;
          const int ntx = std::min(tx + 1, tilesX - 1);
          const int nty = std::min(ty + 1, tilesY - 1);
          const int fx = x % 8, fy = y % 8;
          const int topGlow =
              glowTiles[ty * tilesX + tx] * (8 - fx) + glowTiles[ty * tilesX + ntx] * fx;
          const int bottomGlow =
              glowTiles[nty * tilesX + tx] * (8 - fx) + glowTiles[nty * tilesX + ntx] * fx;
          const int glow = (topGlow * (8 - fy) + bottomGlow * fy) / 64;
          const float glowWeight = (0.20f + nightWeight * 0.42f) * glow;
          r += glowWeight * 0.45f;
          g += glowWeight * 0.21f;
          b += glowWeight * 0.09f;
        }
        pixelData[i * 4] = static_cast<sf::Uint8>(std::clamp(r, 0.0f, 255.0f));
        pixelData[i * 4 + 1] = static_cast<sf::Uint8>(std::clamp(g, 0.0f, 255.0f));
        pixelData[i * 4 + 2] = static_cast<sf::Uint8>(std::clamp(b, 0.0f, 255.0f));
        pixelData[i * 4 + 3] = 255;
      }
  });
  if (renderMode == RenderMode::Normal)
    for (const auto &emitter : emitters) {
      for (int dy = -3; dy <= 3; ++dy)
        for (int dx = -3; dx <= 3; ++dx) {
          const int px = emitter.x + dx, py = emitter.y + dy;
          if (!inBounds(px, py))
            continue;
          const bool rim = std::abs(dx) == 3 || std::abs(dy) == 3;
          const bool core = std::abs(dx) <= 1 && std::abs(dy) <= 1;
          if (!rim && !core)
            continue;
          const int at = getIndex(px, py) * 4;
          pixelData[at] = rim ? 57 : 129;
          pixelData[at + 1] = rim ? 237 : 246;
          pixelData[at + 2] = rim ? 171 : 221;
        }
      const int nx = emitter.x + static_cast<int>(std::round(emitter.directionX * 5.0f));
      const int ny = emitter.y + static_cast<int>(std::round(emitter.directionY * 5.0f));
      if (inBounds(nx, ny)) {
        const int at = getIndex(nx, ny) * 4;
        pixelData[at] = 255;
        pixelData[at + 1] = 181;
        pixelData[at + 2] = 68;
      }
    }
  const auto uploadStart = RenderClock::now();
  texture.update(pixelData.data());
  const auto drawStart = RenderClock::now();
  if (renderMode == RenderMode::Normal)
    surfaceRenderer.drawWorld(window, sprite);
  else
    window.draw(sprite);
  const auto renderEnd = RenderClock::now();
  renderTimings = {renderMs(renderStart, surfacesStart), renderMs(surfacesStart, pixelsStart),
                   renderMs(pixelsStart, uploadStart),   renderMs(uploadStart, drawStart),
                   renderMs(drawStart, renderEnd),       renderMs(renderStart, renderEnd)};
  textureRevision = visualRevision;
  textureStep = simulationSteps;
  textureStamp = stamp;
  textureMode = renderMode;
  textureQuality = graphicsQuality;
  textureGlow = heatGlowEnabled;
}
