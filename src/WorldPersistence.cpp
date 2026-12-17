#include "World.h"
#include "LiquidMixture.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <unordered_set>

namespace {
template <class T> void writeValue(std::ostream &file, const T &value) {
  file.write(reinterpret_cast<const char *>(&value), sizeof(value));
}
template <class T> void readValue(std::istream &file, T &value) {
  file.read(reinterpret_cast<char *>(&value), sizeof(value));
}
bool validClock(double pending, int fields, int hydro, int life, int weather, int emitter) {
  return std::isfinite(pending) && pending >= 0 && pending < 1.0 / 60.0 && fields >= 0 &&
         fields < 12 && hydro >= 0 && hydro < 18 && life >= 0 && life < 6 && weather >= 0 &&
         emitter >= 0;
}
bool validBrineFraction(float fraction) {
  return std::isfinite(fraction) && fraction >= -1.0f && fraction <= 1.0f;
}
bool validSecondary(const Particle &p) {
  if (!std::isfinite(p.secondaryFraction))
    return false;
  if (p.secondaryMatId == 0)
    return p.secondaryFraction == 0;
  const auto &db = MaterialDB::getInstance();
  return p.secondaryMatId > 0 && p.secondaryMatId < 256 && p.secondaryMatId != p.matId &&
         p.secondaryFraction > 0 && p.secondaryFraction <= .5f && p.volume > 0 && !p.anchored &&
         db.getMaterial(p.matId).state == MatterState::Liquid &&
         db.getMaterial(p.secondaryMatId).id == p.secondaryMatId &&
         db.getMaterial(p.secondaryMatId).state == MatterState::Liquid &&
         !AqueousMixture(db).compatible(p.matId, p.secondaryMatId);
}
template <class MaterialAt>
bool validBodyGeometry(const std::vector<RigidBodySystem::BodyState> &bodies, std::size_t gridSize,
                       int width, int height, MaterialAt materialAt) {
  if (bodies.size() > gridSize)
    return false;
  std::vector<unsigned char> occupied(gridSize, 0);
  std::unordered_set<std::uint64_t> ids;
  for (const auto &body : bodies) {
    if (!body.id || !ids.insert(body.id).second || body.cells.empty() ||
        body.cells.size() > gridSize || !std::isfinite(body.x) || !std::isfinite(body.y) ||
        !std::isfinite(body.angle) || !std::isfinite(body.vx) || !std::isfinite(body.vy) ||
        !std::isfinite(body.omega) || std::abs(body.x) > 4096 || std::abs(body.y) > 4096 ||
        std::abs(body.angle) > 100000 || std::abs(body.vx) > 1000000 ||
        std::abs(body.vy) > 1000000 || std::abs(body.omega) > 100000)
      return false;
    const float cosine = std::cos(body.angle), sine = std::sin(body.angle);
    for (const auto &cell : body.cells) {
      if (cell.gridIndex < 0 || cell.gridIndex >= static_cast<int>(gridSize) ||
          occupied[cell.gridIndex]++ || !std::isfinite(cell.localX) ||
          !std::isfinite(cell.localY) || std::abs(cell.localX) > 4096 ||
          std::abs(cell.localY) > 4096)
        return false;
      const int material = materialAt(cell.gridIndex);
      if (!RigidBodySystem::isCohesiveMaterial(material) || cell.particle.matId != material)
        return false;
      const float x = body.x + cell.localX * cosine - cell.localY * sine;
      const float y = body.y + cell.localX * sine + cell.localY * cosine;
      if (x < -4 || y < -4 || x > width + 3 || y > height + 3 ||
          std::abs(x - cell.gridIndex % width) > 4 || std::abs(y - cell.gridIndex / width) > 4)
        return false;
    }
  }
  return true;
}
std::vector<RigidBodySystem::BodyState>
synchronizedBodies(const RigidBodySystem &system, const std::vector<Particle> &grid, int width,
                   const std::array<const std::vector<float> *, 2> &temperature,
                   const std::array<const std::vector<float> *, 2> &humidity,
                   const std::array<const std::vector<float> *, 2> &nutrients,
                   const std::array<const std::vector<float> *, 2> &soilWater) {
  auto bodies = system.exportState();
  bodies.erase(std::remove_if(
                   bodies.begin(), bodies.end(),
                   [&](auto &body) {
                     double massTotal = 0, centerX = 0, centerY = 0, impulseX = 0, impulseY = 0;
                     for (const auto &cell : body.cells) {
                       if (cell.gridIndex < 0 || cell.gridIndex >= static_cast<int>(grid.size()))
                         return true;
                       const auto &p = grid[cell.gridIndex];
                       if (p.matId != cell.particle.matId || p.anchored != cell.particle.anchored ||
                           p.damage != cell.particle.damage)
                         return true;
                       const double mass =
                           std::max(0.1f, MaterialDB::getInstance().getMaterial(p.matId).density) *
                           std::max(0.001f, p.volume);
                       const float x = cell.gridIndex % width + p.subcellX;
                       const float y = cell.gridIndex / width + p.subcellY;
                       massTotal += mass;
                       centerX += mass * x;
                       centerY += mass * y;
                       impulseX += mass * (p.velocityX - cell.particle.velocityX) * 60.0;
                       impulseY += mass * (p.velocityY - cell.particle.velocityY) * 60.0;
                     }
                     if (massTotal <= 0)
                       return true;
                     centerX /= massTotal;
                     centerY /= massTotal;
                     double inertia = 0, angularImpulse = 0;
                     for (auto &cell : body.cells) {
                       const int index = cell.gridIndex;
                       const auto &p = grid[index];
                       const double mass =
                           std::max(0.1f, MaterialDB::getInstance().getMaterial(p.matId).density) *
                           std::max(0.001f, p.volume);
                       const double rx = index % width + p.subcellX - centerX;
                       const double ry = index / width + p.subcellY - centerY;
                       inertia += mass * (rx * rx + ry * ry + 1.0 / 6.0);
                       angularImpulse += mass *
                                         (rx * (p.velocityY - cell.particle.velocityY) -
                                          ry * (p.velocityX - cell.particle.velocityX)) *
                                         60.0;
                       cell.particle = p;
                       for (int buffer = 0; buffer < 2; ++buffer) {
                         cell.temperature[buffer] = (*temperature[buffer])[index];
                         cell.humidity[buffer] = (*humidity[buffer])[index];
                         cell.nutrients[buffer] = (*nutrients[buffer])[index];
                         cell.soilWater[buffer] = (*soilWater[buffer])[index];
                       }
                     }
                     if (!body.anchored) {
                       body.vx += static_cast<float>(impulseX / massTotal);
                       body.vy += static_cast<float>(impulseY / massTotal);
                       body.omega += static_cast<float>(angularImpulse / inertia);
                     }
                     return false;
                   }),
               bodies.end());
  return bodies;
}
}

bool World::save(const std::filesystem::path &path) const {
  synchronizeRigidCache();
  std::ofstream file(path, std::ios::binary);
  if (!file)
    return false;
  const char magic[8] = {'M', 'B', 'W', 'R', 'L', 'D', '1', '5'};
  const std::uint32_t w = static_cast<std::uint32_t>(width);
  const std::uint32_t h = static_cast<std::uint32_t>(height);
  const std::uint32_t biomeValue = static_cast<std::uint32_t>(biome);
  const std::uint8_t rainValue = rainEnabled ? 1 : 0;
  const std::uint8_t dayNightValue = dayNightEnabled ? 1 : 0;
  const std::uint8_t weatherValue = automaticWeather ? 1 : 0;
  file.write(magic, sizeof(magic));
  file.write(reinterpret_cast<const char *>(&w), sizeof(w));
  file.write(reinterpret_cast<const char *>(&h), sizeof(h));
  file.write(reinterpret_cast<const char *>(&elapsedTime), sizeof(elapsedTime));
  file.write(reinterpret_cast<const char *>(&biomeValue), sizeof(biomeValue));
  file.write(reinterpret_cast<const char *>(&seed), sizeof(seed));
  file.write(reinterpret_cast<const char *>(&rainValue), sizeof(rainValue));
  file.write(reinterpret_cast<const char *>(&dayNightValue), sizeof(dayNightValue));
  file.write(reinterpret_cast<const char *>(&reactionEvents), sizeof(reactionEvents));
  file.write(reinterpret_cast<const char *>(&cloudiness), sizeof(cloudiness));
  file.write(reinterpret_cast<const char *>(&wind), sizeof(wind));
  file.write(reinterpret_cast<const char *>(&daylight), sizeof(daylight));
  file.write(reinterpret_cast<const char *>(&timeOfDay), sizeof(timeOfDay));
  file.write(reinterpret_cast<const char *>(&weatherValue), sizeof(weatherValue));
  file.write(reinterpret_cast<const char *>(&groundLevel), sizeof(groundLevel));
  file.write(reinterpret_cast<const char *>(&stormIntensity), sizeof(stormIntensity));
  file.write(reinterpret_cast<const char *>(&stormTicks), sizeof(stormTicks));
  file.write(reinterpret_cast<const char *>(&tornadoX), sizeof(tornadoX));
  file.write(reinterpret_cast<const char *>(&tornadoTicks), sizeof(tornadoTicks));
  file.write(reinterpret_cast<const char *>(&climateOffset), sizeof(climateOffset));
  file.write(reinterpret_cast<const char *>(&dayLengthSeconds), sizeof(dayLengthSeconds));
  const std::uint8_t environmentValue = environment == Environment::Laboratory ? 1 : 0;
  file.write(reinterpret_cast<const char *>(&environmentValue), sizeof(environmentValue));
  for (const auto &p : grid) {
    file.write(reinterpret_cast<const char *>(&p.matId), sizeof(p.matId));
    file.write(reinterpret_cast<const char *>(&p.age), sizeof(p.age));
    file.write(reinterpret_cast<const char *>(&p.lifetime_counter), sizeof(p.lifetime_counter));
    file.write(reinterpret_cast<const char *>(&p.burnResidue), sizeof(p.burnResidue));
    file.write(reinterpret_cast<const char *>(&p.volume), sizeof(p.volume));
    file.write(reinterpret_cast<const char *>(&p.species), sizeof(p.species));
    file.write(reinterpret_cast<const char *>(&p.velocityX), sizeof(p.velocityX));
    file.write(reinterpret_cast<const char *>(&p.velocityY), sizeof(p.velocityY));
    file.write(reinterpret_cast<const char *>(&p.subcellX), sizeof(p.subcellX));
    file.write(reinterpret_cast<const char *>(&p.subcellY), sizeof(p.subcellY));
    file.write(reinterpret_cast<const char *>(&p.damage), sizeof(p.damage));
    const std::uint8_t anchor = p.anchored ? 1 : 0;
    file.write(reinterpret_cast<const char *>(&anchor), sizeof(anchor));
  }
  for (const auto *buffer : {&(usingBufferA ? tempA : tempB), &(usingBufferA ? humidA : humidB),
                             &(usingBufferA ? nutA : nutB)})
    file.write(reinterpret_cast<const char *>(buffer->data()),
               static_cast<std::streamsize>(buffer->size() * sizeof(float)));
  for (const auto *buffer : {&soilWater, &atmosphericVapor, &atmosphericCloud})
    file.write(reinterpret_cast<const char *>(buffer->data()),
               static_cast<std::streamsize>(buffer->size() * sizeof(float)));
  const std::uint32_t count = 0;
  file.write(reinterpret_cast<const char *>(&count), sizeof(count));
  const std::uint32_t emitterCount = static_cast<std::uint32_t>(emitters.size());
  file.write(reinterpret_cast<const char *>(&emitterCount), sizeof(emitterCount));
  for (const auto &device : emitters) {
    const std::uint8_t mode = static_cast<std::uint8_t>(device.mode);
    file.write(reinterpret_cast<const char *>(&device.x), sizeof(device.x));
    file.write(reinterpret_cast<const char *>(&device.y), sizeof(device.y));
    file.write(reinterpret_cast<const char *>(&device.materialId), sizeof(device.materialId));
    file.write(reinterpret_cast<const char *>(&mode), sizeof(mode));
    file.write(reinterpret_cast<const char *>(&device.intensity), sizeof(device.intensity));
    file.write(reinterpret_cast<const char *>(&device.radius), sizeof(device.radius));
    file.write(reinterpret_cast<const char *>(&device.directionX), sizeof(device.directionX));
    file.write(reinterpret_cast<const char *>(&device.directionY), sizeof(device.directionY));
  }
  writeValue(file, pendingSimulationSeconds);
  writeValue(file, simulationSteps);
  for (int counter : {fieldTickCounter, hydrologyTickCounter, lifeTickCounter, weatherTickCounter,
                      emitterTickCounter})
    writeValue(file, counter);
  const auto bodies =
      synchronizedBodies(rigidBodies, grid, width, {&tempA, &tempB}, {&humidA, &humidB},
                         {&nutA, &nutB}, {&soilWater, &soilWaterNext});
  const std::uint32_t bodyCount = static_cast<std::uint32_t>(bodies.size());
  writeValue(file, bodyCount);
  for (const auto &body : bodies) {
    writeValue(file, body.id);
    for (float value : {body.x, body.y, body.angle, body.vx, body.vy, body.omega})
      writeValue(file, value);
    writeValue(file, static_cast<std::uint8_t>(body.anchored));
    writeValue(file, static_cast<std::uint32_t>(body.cells.size()));
    for (const auto &cell : body.cells) {
      writeValue(file, cell.localX);
      writeValue(file, cell.localY);
      writeValue(file, cell.gridIndex);
      for (auto channel : {cell.particle.color.r, cell.particle.color.g, cell.particle.color.b,
                           cell.particle.color.a})
        writeValue(file, channel);
    }
  }
  for (const auto &particle : grid)
    writeValue(file, particle.brineFraction);
  for (const auto &particle : grid) {
    writeValue(file, particle.secondaryMatId);
    writeValue(file, particle.secondaryFraction);
  }
  for (const auto &particle : grid)
    writeValue(file, particle.electricCharge);
  const auto &connections = rigidBodies.connections();
  writeValue(file, static_cast<std::uint32_t>(connections.size()));
  for (const auto &c : connections) {
    writeValue(file, c.id);
    writeValue(file, c.bodyA);
    writeValue(file, c.bodyB);
    writeValue(file, static_cast<std::uint8_t>(c.type));
    for (float v : {c.localAx, c.localAy, c.localBx, c.localBy, c.length, c.referenceAngle,
                    c.stiffness, c.damping, c.maxForce, c.maxTorque})
      writeValue(file, v);
  }
  writeValue(file, static_cast<std::uint32_t>(windField.velocities().size()));
  for (const auto &velocity : windField.velocities()) {
    writeValue(file, velocity.x);
    writeValue(file, velocity.y);
  }
  for (const auto &p : grid) {
    writeValue(file, p.assemblyId);
    writeValue(file, p.partId);
    writeValue(file, p.tissue);
  }
  for (const auto &c : connections) {
    writeValue(file, static_cast<std::uint8_t>(c.limitEnabled));
    writeValue(file, c.lowerAngle);
    writeValue(file, c.upperAngle);
  }
  const auto &projectiles = projectileSystem.state();
  writeValue(file, projectiles.serial);
  for (int ammo : projectiles.ammunition)
    writeValue(file, ammo);
  for (float cooldown : projectiles.cooldown)
    writeValue(file, cooldown);
  writeValue(file, static_cast<std::uint32_t>(projectiles.projectiles.size()));
  for (const auto &p : projectiles.projectiles)
    for (float v : {p.x, p.y, p.previousX, p.previousY, p.vx, p.vy, p.mass, p.energy, p.lifetime})
      writeValue(file, v);
  const auto &humans = anatomy.states();
  writeValue(file, static_cast<std::uint32_t>(humans.size()));
  for (const auto &human : humans) {
    writeValue(file, human.assemblyId);
    for (float v : {human.blood, human.pain, human.oxygen, human.shock, human.cold})
      writeValue(file, v);
    writeValue(file, human.chemicalEnergyJ);
    writeValue(file, human.excitationEnergyJ);
    for (float v : {human.initialFleshVolume, human.remainingFleshVolume, human.elapsedSeconds})
      writeValue(file, v);
    for (float v : human.initialPartVolume)
      writeValue(file, v);
  }
  return static_cast<bool>(file);
}

bool World::load(const std::filesystem::path &path) {
  std::ifstream file(path, std::ios::binary);
  if (!file)
    return false;
  char magic[8];
  std::uint32_t w = 0, h = 0;
  float savedTime = 0.0f;
  file.read(magic, sizeof(magic));
  file.read(reinterpret_cast<char *>(&w), sizeof(w));
  file.read(reinterpret_cast<char *>(&h), sizeof(h));
  file.read(reinterpret_cast<char *>(&savedTime), sizeof(savedTime));
  const char previous[8] = {'A', 'G', 'W', 'O', 'R', 'L', 'D', '2'};
  const char previous3[8] = {'A', 'G', 'W', 'O', 'R', 'L', 'D', '3'};
  const char previous4[8] = {'A', 'G', 'W', 'O', 'R', 'L', 'D', '4'};
  const char current[8] = {'A', 'G', 'W', 'O', 'R', 'L', 'D', '5'};
  const char current6[8] = {'M', 'B', 'W', 'O', 'R', 'L', 'D', '6'};
  const char current7[8] = {'M', 'B', 'W', 'O', 'R', 'L', 'D', '7'};
  const char current8[8] = {'M', 'B', 'W', 'O', 'R', 'L', 'D', '8'};
  const char current9[8] = {'M', 'B', 'W', 'O', 'R', 'L', 'D', '9'};
  const char current10[8] = {'M', 'B', 'W', 'R', 'L', 'D', '1', '0'};
  const char current11[8] = {'M', 'B', 'W', 'R', 'L', 'D', '1', '1'};
  const char current12[8] = {'M', 'B', 'W', 'R', 'L', 'D', '1', '2'};
  const bool legacy = std::equal(std::begin(magic), std::end(magic), previous);
  const bool version3 = std::equal(std::begin(magic), std::end(magic), previous3);
  const bool version4 = std::equal(std::begin(magic), std::end(magic), previous4);
  const bool version5 = std::equal(std::begin(magic), std::end(magic), current);
  const bool version6 = std::equal(std::begin(magic), std::end(magic), current6);
  const bool version7 = std::equal(std::begin(magic), std::end(magic), current7);
  const bool version8 = std::equal(std::begin(magic), std::end(magic), current8);
  const char current13[8] = {'M', 'B', 'W', 'R', 'L', 'D', '1', '3'};
  const char current14[8] = {'M', 'B', 'W', 'R', 'L', 'D', '1', '4'};
  const char current15[8] = {'M', 'B', 'W', 'R', 'L', 'D', '1', '5'};
  const bool version15 = std::equal(std::begin(magic), std::end(magic), current15);
  const bool version14 = version15 || std::equal(std::begin(magic), std::end(magic), current14);
  const bool version13 = version14 || std::equal(std::begin(magic), std::end(magic), current13);
  const bool version12 = version13 || std::equal(std::begin(magic), std::end(magic), current12);
  const bool version11 = version12 || std::equal(std::begin(magic), std::end(magic), current11);
  const bool version10 = version11 || std::equal(std::begin(magic), std::end(magic), current10);
  const bool version9 = version10 || std::equal(std::begin(magic), std::end(magic), current9);
  if (!file ||
      (!legacy && !version3 && !version4 && !version5 && !version6 && !version7 && !version8 &&
       !version9) ||
      w < 64 || h < 64 || w > 1024 || h > 1024 || !std::isfinite(savedTime))
    return false;
  std::uint32_t savedBiome = 0, savedSeed = 1;
  std::uint8_t savedRain = 0, savedDayNight = 1;
  std::uint64_t savedReactions = 0;
  float savedCloudiness = 0.32f, savedWind = 0.15f, savedDaylight = 0.8f;
  float savedTimeOfDay = savedTime * 0.05236f;
  std::uint8_t savedAutomaticWeather = 1;
  int savedGroundLevel = std::min<int>(365, static_cast<int>(h * 0.72f));
  float savedStorm = 0.0f;
  int savedStormTicks = 0;
  float savedTornadoX = 0.0f;
  int savedTornadoTicks = 0;
  float savedClimateOffset = 0.0f;
  float savedDayLength = 120.0f;
  std::uint8_t savedEnvironment = 0;
  if (!legacy) {
    file.read(reinterpret_cast<char *>(&savedBiome), sizeof(savedBiome));
    file.read(reinterpret_cast<char *>(&savedSeed), sizeof(savedSeed));
    file.read(reinterpret_cast<char *>(&savedRain), sizeof(savedRain));
    file.read(reinterpret_cast<char *>(&savedDayNight), sizeof(savedDayNight));
    if (!file || savedBiome > 2 || savedRain > 1 || savedDayNight > 1)
      return false;
  }
  if (version4 || version5 || version6 || version7 || version8 || version9) {
    file.read(reinterpret_cast<char *>(&savedReactions), sizeof(savedReactions));
    if (!file)
      return false;
  }
  if (version5 || version6 || version7 || version8 || version9) {
    file.read(reinterpret_cast<char *>(&savedCloudiness), sizeof(savedCloudiness));
    file.read(reinterpret_cast<char *>(&savedWind), sizeof(savedWind));
    file.read(reinterpret_cast<char *>(&savedDaylight), sizeof(savedDaylight));
    if (!file || !std::isfinite(savedCloudiness) || !std::isfinite(savedWind) ||
        !std::isfinite(savedDaylight) || savedCloudiness < 0 || savedCloudiness > 1 ||
        savedWind < -40 || savedWind > 40 || savedDaylight < 0 || savedDaylight > 1)
      return false;
  }
  if (version6 || version7 || version8 || version9) {
    file.read(reinterpret_cast<char *>(&savedTimeOfDay), sizeof(savedTimeOfDay));
    file.read(reinterpret_cast<char *>(&savedAutomaticWeather), sizeof(savedAutomaticWeather));
    file.read(reinterpret_cast<char *>(&savedGroundLevel), sizeof(savedGroundLevel));
    if (!file || !std::isfinite(savedTimeOfDay) || savedAutomaticWeather > 1 ||
        savedGroundLevel < 0 || savedGroundLevel >= static_cast<int>(h))
      return false;
  }
  if (version7 || version8 || version9) {
    file.read(reinterpret_cast<char *>(&savedStorm), sizeof(savedStorm));
    file.read(reinterpret_cast<char *>(&savedStormTicks), sizeof(savedStormTicks));
    file.read(reinterpret_cast<char *>(&savedTornadoX), sizeof(savedTornadoX));
    file.read(reinterpret_cast<char *>(&savedTornadoTicks), sizeof(savedTornadoTicks));
    file.read(reinterpret_cast<char *>(&savedClimateOffset), sizeof(savedClimateOffset));
    if (version8 || version9)
      file.read(reinterpret_cast<char *>(&savedDayLength), sizeof(savedDayLength));
    if (version9)
      file.read(reinterpret_cast<char *>(&savedEnvironment), sizeof(savedEnvironment));
    if (!file || !std::isfinite(savedStorm) || savedStorm < 0.0f || savedStorm > 1.0f ||
        savedStormTicks < 0 || savedStormTicks > 100000 || !std::isfinite(savedTornadoX) ||
        savedTornadoX < 0.0f || savedTornadoX > static_cast<float>(w) || savedTornadoTicks < 0 ||
        savedTornadoTicks > 100000 || !std::isfinite(savedClimateOffset) ||
        savedClimateOffset < -0.61f || savedClimateOffset > 0.61f ||
        !std::isfinite(savedDayLength) || savedDayLength < 30.0f || savedDayLength > 3600.0f ||
        savedEnvironment > 1)
      return false;
  }

  struct Cell {
    int material;
    int age;
    float lifetime;
    int burnResidue = 0;
    float volume = 1.0f;
    std::uint32_t assemblyId = 0;
    std::uint16_t partId = 0;
    std::uint8_t tissue = 0;
    float electricCharge = 0;
    float brineFraction = -1.0f;
    int secondaryMatId = 0;
    float secondaryFraction = 0;
    std::uint8_t species = 0;
    float velocityX = 0.0f, velocityY = 0.0f, damage = 0.0f;
    float subcellX = 0.0f, subcellY = 0.0f;
    std::uint8_t anchored = 0;
  };
  const std::size_t cellCount = static_cast<std::size_t>(w) * h;
  std::vector<Cell> cells(cellCount);
  for (auto &cell : cells) {
    file.read(reinterpret_cast<char *>(&cell.material), sizeof(cell.material));
    file.read(reinterpret_cast<char *>(&cell.age), sizeof(cell.age));
    file.read(reinterpret_cast<char *>(&cell.lifetime), sizeof(cell.lifetime));
    if (version4 || version5 || version6 || version7 || version8 || version9)
      file.read(reinterpret_cast<char *>(&cell.burnResidue), sizeof(cell.burnResidue));
    if (version6 || version7 || version8 || version9) {
      file.read(reinterpret_cast<char *>(&cell.volume), sizeof(cell.volume));
      file.read(reinterpret_cast<char *>(&cell.species), sizeof(cell.species));
    }
    if (version7 || version8 || version9) {
      file.read(reinterpret_cast<char *>(&cell.velocityX), sizeof(cell.velocityX));
      file.read(reinterpret_cast<char *>(&cell.velocityY), sizeof(cell.velocityY));
      if (version8 || version9) {
        file.read(reinterpret_cast<char *>(&cell.subcellX), sizeof(cell.subcellX));
        file.read(reinterpret_cast<char *>(&cell.subcellY), sizeof(cell.subcellY));
      }
      file.read(reinterpret_cast<char *>(&cell.damage), sizeof(cell.damage));
      file.read(reinterpret_cast<char *>(&cell.anchored), sizeof(cell.anchored));
    }
    if (!file || cell.material < 0 || cell.material >= 256 || cell.age < 0 || cell.age > 100000 ||
        !std::isfinite(cell.lifetime) || cell.burnResidue < 0 || cell.burnResidue >= 256 ||
        !std::isfinite(cell.volume) || cell.volume < 0 || cell.volume > 1.01f || cell.species > 7 ||
        !std::isfinite(cell.velocityX) ||
        std::abs(cell.velocityX) > (version10 ? 10000.0f : 12.1f) ||
        !std::isfinite(cell.velocityY) ||
        std::abs(cell.velocityY) > (version10 ? 10000.0f : 12.1f) ||
        !std::isfinite(cell.subcellX) || std::abs(cell.subcellX) > 6.1f ||
        !std::isfinite(cell.subcellY) || std::abs(cell.subcellY) > 6.1f ||
        !std::isfinite(cell.damage) || cell.damage < 0.0f || cell.damage > 8.1f ||
        cell.anchored > 1)
      return false;
  }
  std::vector<float> temp(cellCount), humid(cellCount), nutrient(cellCount);
  for (auto *buffer : {&temp, &humid, &nutrient}) {
    file.read(reinterpret_cast<char *>(buffer->data()),
              static_cast<std::streamsize>(buffer->size() * sizeof(float)));
    if (!file ||
        std::any_of(buffer->begin(), buffer->end(), [](float v) { return !std::isfinite(v); }))
      return false;
  }
  std::vector<float> savedSoilWater(cellCount, 0.0f);
  std::vector<float> savedVapor((w + 15) / 16, 0.0f);
  std::vector<float> savedCloud((w + 15) / 16, 0.0f);
  if (version6 || version7 || version8 || version9) {
    for (auto *buffer : {&savedSoilWater, &savedVapor, &savedCloud}) {
      file.read(reinterpret_cast<char *>(buffer->data()),
                static_cast<std::streamsize>(buffer->size() * sizeof(float)));
      if (!file || std::any_of(buffer->begin(), buffer->end(),
                               [](float v) { return !std::isfinite(v) || v < 0 || v > 3.0f; }))
        return false;
    }
  }
  std::uint32_t count = 0;
  file.read(reinterpret_cast<char *>(&count), sizeof(count));
  if (!file || count > 80)
    return false;
  for (std::uint32_t i = 0; i < count; ++i) {
    char legacyCreature[7 * sizeof(float) + 2 * sizeof(int)];
    file.read(legacyCreature, sizeof(legacyCreature));
    if (!file)
      return false;
  }
  std::vector<Emitter> savedEmitters;
  if (version9) {
    std::uint32_t emitterCount = 0;
    file.read(reinterpret_cast<char *>(&emitterCount), sizeof(emitterCount));
    if (!file || emitterCount > 64)
      return false;
    savedEmitters.reserve(emitterCount);
    for (std::uint32_t i = 0; i < emitterCount; ++i) {
      Emitter device;
      std::uint8_t mode = 0;
      file.read(reinterpret_cast<char *>(&device.x), sizeof(device.x));
      file.read(reinterpret_cast<char *>(&device.y), sizeof(device.y));
      file.read(reinterpret_cast<char *>(&device.materialId), sizeof(device.materialId));
      file.read(reinterpret_cast<char *>(&mode), sizeof(mode));
      file.read(reinterpret_cast<char *>(&device.intensity), sizeof(device.intensity));
      file.read(reinterpret_cast<char *>(&device.radius), sizeof(device.radius));
      file.read(reinterpret_cast<char *>(&device.directionX), sizeof(device.directionX));
      file.read(reinterpret_cast<char *>(&device.directionY), sizeof(device.directionY));
      if (!file || device.x < 0 || device.y < 0 || device.x >= static_cast<int>(w) ||
          device.y >= static_cast<int>(h) || device.materialId < 0 || device.materialId >= 256 ||
          mode > static_cast<std::uint8_t>(ForceMode::Explosion) ||
          !std::isfinite(device.intensity) || device.intensity < 0.1f ||
          device.intensity > 100.0f || !std::isfinite(device.radius) || device.radius < 1.0f ||
          device.radius > 40.0f || !std::isfinite(device.directionX) ||
          !std::isfinite(device.directionY) ||
          std::hypot(device.directionX, device.directionY) < 0.9f ||
          std::hypot(device.directionX, device.directionY) > 1.1f)
        return false;
      device.mode = static_cast<ForceMode>(mode);
      savedEmitters.push_back(device);
    }
  }

  double savedPending = 0;
  std::uint64_t savedSteps = 0;
  int savedFields = 0, savedHydro = 0, savedLife = 0, savedWeather = 0, savedEmitterTick = 0;
  std::vector<RigidBodySystem::BodyState> savedBodies;
  if (version10) {
    readValue(file, savedPending);
    readValue(file, savedSteps);
    for (int *counter : {&savedFields, &savedHydro, &savedLife, &savedWeather, &savedEmitterTick})
      readValue(file, *counter);
    if (!file || !validClock(savedPending, savedFields, savedHydro, savedLife, savedWeather,
                             savedEmitterTick))
      return false;
    std::uint32_t bodyCount = 0;
    readValue(file, bodyCount);
    if (!file || bodyCount > cellCount)
      return false;
    savedBodies.reserve(bodyCount);
    std::size_t totalCells = 0;
    for (std::uint32_t i = 0; i < bodyCount; ++i) {
      RigidBodySystem::BodyState body;
      std::uint8_t anchored = 0;
      std::uint32_t bodyCells = 0;
      readValue(file, body.id);
      for (float *value : {&body.x, &body.y, &body.angle, &body.vx, &body.vy, &body.omega})
        readValue(file, *value);
      readValue(file, anchored);
      readValue(file, bodyCells);
      if (!file || anchored > 1 || bodyCells == 0 || bodyCells > cellCount - totalCells)
        return false;
      body.anchored = anchored != 0;
      totalCells += bodyCells;
      body.cells.resize(bodyCells);
      for (auto &cell : body.cells) {
        readValue(file, cell.localX);
        readValue(file, cell.localY);
        readValue(file, cell.gridIndex);
        readValue(file, cell.particle.color.r);
        readValue(file, cell.particle.color.g);
        readValue(file, cell.particle.color.b);
        readValue(file, cell.particle.color.a);
        if (!file || cell.gridIndex < 0 || cell.gridIndex >= static_cast<int>(cellCount))
          return false;
        cell.particle.matId = cells[cell.gridIndex].material;
      }
      savedBodies.push_back(std::move(body));
    }
    if (!validBodyGeometry(savedBodies, cellCount, static_cast<int>(w), static_cast<int>(h),
                           [&](int index) { return cells[index].material; }))
      return false;
  }

  if (version11) {
    for (auto &cell : cells) {
      readValue(file, cell.brineFraction);
      if (!file || !validBrineFraction(cell.brineFraction))
        return false;
    }
  }
  if (version12) {
    for (auto &cell : cells) {
      readValue(file, cell.secondaryMatId);
      readValue(file, cell.secondaryFraction);
      Particle p;
      p.matId = cell.material;
      p.volume = cell.volume;
      p.anchored = cell.anchored != 0;
      p.secondaryMatId = cell.secondaryMatId;
      p.secondaryFraction = cell.secondaryFraction;
      if (!file || !validSecondary(p))
        return false;
    }
  }
  std::vector<RigidBodySystem::ConnectionState> savedConnections;
  WindField savedWindField;
  if (version13) {
    for (auto &cell : cells) {
      readValue(file, cell.electricCharge);
      if (!file || !std::isfinite(cell.electricCharge) ||
          (!cell.material && cell.electricCharge != 0))
        return false;
    }
    std::uint32_t count = 0;
    readValue(file, count);
    if (!file || count > cellCount)
      return false;
    savedConnections.resize(count);
    std::unordered_set<std::uint64_t> ids;
    for (auto &c : savedConnections) {
      std::uint8_t type = 0;
      readValue(file, c.id);
      readValue(file, c.bodyA);
      readValue(file, c.bodyB);
      readValue(file, type);
      for (float *v : {&c.localAx, &c.localAy, &c.localBx, &c.localBy, &c.length, &c.referenceAngle,
                       &c.stiffness, &c.damping, &c.maxForce, &c.maxTorque}) {
        readValue(file, *v);
        if (!file || !std::isfinite(*v))
          return false;
      }
      const auto validBody = [&](std::uint64_t id) {
        return id == 0 || std::any_of(savedBodies.begin(), savedBodies.end(),
                                      [&](const auto &b) { return b.id == id; });
      };
      if (type > 3 || !c.id || !ids.insert(c.id).second || c.bodyA == c.bodyB ||
          !validBody(c.bodyA) || !validBody(c.bodyB) || c.length < 0 || c.stiffness < 0 ||
          c.damping < 0 || c.maxForce <= 0 || c.maxTorque <= 0)
        return false;
      c.type = static_cast<RigidBodySystem::ConnectionType>(type);
    }
    readValue(file, count);
    const auto expected = static_cast<std::uint32_t>(((w + 7) / 8) * ((h + 7) / 8));
    if (!file || (count != 0 && count != expected))
      return false;
    std::vector<WindField::Velocity> velocities(count);
    for (auto &v : velocities) {
      readValue(file, v.x);
      readValue(file, v.y);
      if (!file)
        return false;
    }
    if (count && !savedWindField.restore(w, h, velocities))
      return false;
  }
  ProjectileSystem::State savedProjectiles;
  if (version14) {
    for (auto &cell : cells) {
      readValue(file, cell.assemblyId);
      readValue(file, cell.partId);
      readValue(file, cell.tissue);
      if (!file || cell.tissue > 3 || ((cell.assemblyId == 0) != (cell.partId == 0)) ||
          (!cell.material && (cell.assemblyId || cell.tissue)) || (!cell.assemblyId && cell.tissue))
        return false;
    }
    for (auto &c : savedConnections) {
      std::uint8_t limited = 0;
      readValue(file, limited);
      readValue(file, c.lowerAngle);
      readValue(file, c.upperAngle);
      if (!file || limited > 1 || !std::isfinite(c.lowerAngle) || !std::isfinite(c.upperAngle) ||
          c.lowerAngle > c.upperAngle)
        return false;
      c.limitEnabled = limited != 0;
    }
    readValue(file, savedProjectiles.serial);
    for (int &ammo : savedProjectiles.ammunition)
      readValue(file, ammo);
    for (float &cooldown : savedProjectiles.cooldown)
      readValue(file, cooldown);
    std::uint32_t count = 0;
    readValue(file, count);
    if (!file || count > ProjectileSystem::maximumProjectiles)
      return false;
    savedProjectiles.projectiles.resize(count);
    for (auto &p : savedProjectiles.projectiles)
      for (float *v :
           {&p.x, &p.y, &p.previousX, &p.previousY, &p.vx, &p.vy, &p.mass, &p.energy, &p.lifetime})
        readValue(file, *v);
    ProjectileSystem validated;
    if (!file || !validated.restore(savedProjectiles))
      return false;
  }
  std::vector<HumanState> savedHumans;
  if (version15) {
    std::uint32_t count = 0;
    readValue(file, count);
    if (!file || count > 4096 || count > cellCount)
      return false;
    savedHumans.resize(count);
    for (auto &human : savedHumans) {
      readValue(file, human.assemblyId);
      for (float *v : {&human.blood, &human.pain, &human.oxygen, &human.shock, &human.cold})
        readValue(file, *v);
      readValue(file, human.chemicalEnergyJ);
      readValue(file, human.excitationEnergyJ);
      for (float *v :
           {&human.initialFleshVolume, &human.remainingFleshVolume, &human.elapsedSeconds})
        readValue(file, *v);
      for (float &v : human.initialPartVolume)
        readValue(file, v);
    }
    Anatomy validated;
    if (!file || !validated.restore(savedHumans))
      return false;
  }
  if (width != static_cast<int>(w) || height != static_cast<int>(h))
    resize(static_cast<int>(w), static_cast<int>(h));
  clear();
  environment = Environment::Laboratory;
  emitters = std::move(savedEmitters);
  biome = Biome::Temperate;
  seed = savedSeed;
  ambientTemperature = 0.06f;
  ambientHumidity = 0.06f;
  cloudiness = 0;
  wind = savedWind;
  daylight = (version5 || version6 || version7 || version8 || version9)
                 ? savedDaylight
                 : 0.5f + 0.5f * std::sin(savedTimeOfDay);
  timeOfDay = savedTimeOfDay;
  automaticWeather = false;
  groundLevel = savedGroundLevel;
  stormIntensity = 0;
  stormTicks = 0;
  tornadoX = savedTornadoX;
  tornadoTicks = 0;
  climateOffset = savedClimateOffset;
  dayLengthSeconds = savedDayLength;
  rainEnabled = false;
  dayNightEnabled = false;
  reactionEvents = savedReactions;
  const auto &db = MaterialDB::getInstance();
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const auto &cell = cells[getIndex(x, y)];
      if (!cell.material)
        continue;
      const auto &def = db.getMaterial(cell.material);
      if (def.id == 0)
        continue;
      setParticle(x, y, cell.material);
      auto &p = grid[getIndex(x, y)];
      p.age = cell.age;
      p.lifetime_counter = cell.lifetime;
      p.burnResidue = cell.burnResidue;
      p.volume = cell.volume;
      p.assemblyId = cell.assemblyId;
      p.partId = cell.partId;
      p.tissue = cell.tissue;
      p.electricCharge = cell.electricCharge;
      p.brineFraction = cell.brineFraction;
      p.secondaryMatId = cell.secondaryMatId;
      p.secondaryFraction = cell.secondaryFraction;
      if (p.secondaryMatId)
        p.color = LiquidMixture(db).color(p);
      p.species = cell.species;
      p.velocityX = cell.velocityX;
      p.velocityY = cell.velocityY;
      if (!version10 && isStructural(cell.material)) {
        p.velocityX *= 0.5f;
        p.velocityY *= 0.5f;
      }
      p.subcellX = cell.subcellX;
      p.subcellY = cell.subcellY;
      p.damage = cell.damage;
      p.anchored = cell.anchored != 0;
    }
  tempA = tempB = std::move(temp);
  humidA = humidB = std::move(humid);
  nutA = nutB = std::move(nutrient);
  if (version6 || version7 || version8 || version9) {
    soilWater = soilWaterNext = std::move(savedSoilWater);
    atmosphericVapor = std::move(savedVapor);
    atmosphericCloud = std::move(savedCloud);
  } else {
    prepareAtmosphere();
  }
  updatePressure();
  structuralActivityTicks = 240;
  elapsedTime = savedTime;
  pendingSimulationSeconds = savedPending;
  simulationSteps = savedSteps;
  fieldTickCounter = savedFields;
  hydrologyTickCounter = savedHydro;
  lifeTickCounter = savedLife;
  weatherTickCounter = savedWeather;
  emitterTickCounter = savedEmitterTick;
  if (version10) {
    for (auto &body : savedBodies)
      for (auto &cell : body.cells) {
        const int index = cell.gridIndex;
        const auto color = cell.particle.color;
        cell.particle = grid[index];
        cell.particle.color = color;
        grid[index].color = color;
        cell.temperature = {tempA[index], tempB[index]};
        cell.humidity = {humidA[index], humidB[index]};
        cell.nutrients = {nutA[index], nutB[index]};
        cell.soilWater = {soilWater[index], soilWaterNext[index]};
      }
    auto state = rigidGrid();
    rigidBodies.restoreState(savedBodies, state);
  }
  rigidBodies.restoreConnections(savedConnections);
  windField = std::move(savedWindField);
  projectileSystem.restore(savedProjectiles);
  anatomy.restore(savedHumans);
  anatomy.refresh(*this);
  electricity.refreshActive(grid);
  liquidSolver.reset();
  surfaceDirty = true;
  for (auto &chunk : chunks)
    chunk.setDirty(true);
  logEvent("Mundo carregado: " + path.filename().string());
  return true;
}

World::Snapshot World::captureSnapshot() const {
  synchronizeRigidCache();
  Snapshot snapshot;
  snapshot.rigidBodies =
      synchronizedBodies(rigidBodies, grid, width, {&tempA, &tempB}, {&humidA, &humidB},
                         {&nutA, &nutB}, {&soilWater, &soilWaterNext});
  snapshot.connections = rigidBodies.connections();
  snapshot.windField = windField;
  snapshot.projectiles = projectileSystem.state();
  snapshot.humans = anatomy.states();
  snapshot.grid = grid;
  snapshot.temperature = usingBufferA ? tempA : tempB;
  snapshot.humidity = usingBufferA ? humidA : humidB;
  snapshot.nutrients = usingBufferA ? nutA : nutB;
  snapshot.soilWater = soilWater;
  snapshot.atmosphericVapor = atmosphericVapor;
  snapshot.atmosphericCloud = atmosphericCloud;
  snapshot.width = width;
  snapshot.height = height;
  snapshot.groundLevel = groundLevel;
  snapshot.elapsedTime = elapsedTime;
  snapshot.pendingSimulationSeconds = pendingSimulationSeconds;
  snapshot.simulationSteps = simulationSteps;
  snapshot.fieldTickCounter = fieldTickCounter;
  snapshot.hydrologyTickCounter = hydrologyTickCounter;
  snapshot.lifeTickCounter = lifeTickCounter;
  snapshot.weatherTickCounter = weatherTickCounter;
  snapshot.emitterTickCounter = emitterTickCounter;
  snapshot.timeOfDay = timeOfDay;
  snapshot.daylight = daylight;
  snapshot.rainEnabled = rainEnabled;
  snapshot.dayNightEnabled = dayNightEnabled;
  snapshot.biome = biome;
  snapshot.environment = environment;
  snapshot.emitters = emitters;
  snapshot.seed = seed;
  snapshot.reactions = reactionEvents;
  snapshot.cloudiness = cloudiness;
  snapshot.wind = wind;
  snapshot.automaticWeather = automaticWeather;
  snapshot.stormIntensity = stormIntensity;
  snapshot.stormTicks = stormTicks;
  snapshot.tornadoX = tornadoX;
  snapshot.tornadoTicks = tornadoTicks;
  snapshot.climateOffset = climateOffset;
  snapshot.dayLengthSeconds = dayLengthSeconds;
  return snapshot;
}

void World::restoreSnapshot(const Snapshot &snapshot) {
  if (snapshot.width < 64 || snapshot.height < 64 || snapshot.width > 1024 ||
      snapshot.height > 1024 ||
      snapshot.grid.size() != static_cast<std::size_t>(snapshot.width) * snapshot.height ||
      snapshot.temperature.size() != snapshot.grid.size() ||
      snapshot.humidity.size() != snapshot.grid.size() ||
      snapshot.nutrients.size() != snapshot.grid.size() ||
      snapshot.soilWater.size() != snapshot.grid.size() ||
      snapshot.atmosphericVapor.size() != static_cast<std::size_t>((snapshot.width + 15) / 16) ||
      snapshot.atmosphericCloud.size() != snapshot.atmosphericVapor.size() ||
      std::any_of(snapshot.grid.begin(), snapshot.grid.end(), [](const auto &particle) {
        return particle.tissue > 3 || ((particle.assemblyId == 0) != (particle.partId == 0)) ||
               (!particle.matId && (particle.assemblyId || particle.tissue)) ||
               (!particle.assemblyId && particle.tissue) ||
               !std::isfinite(particle.electricCharge) ||
               (!particle.matId && particle.electricCharge != 0) ||
               !validBrineFraction(particle.brineFraction) || !validSecondary(particle);
      }))
    return;
  if (!validClock(snapshot.pendingSimulationSeconds, snapshot.fieldTickCounter,
                  snapshot.hydrologyTickCounter, snapshot.lifeTickCounter,
                  snapshot.weatherTickCounter, snapshot.emitterTickCounter) ||
      !validBodyGeometry(snapshot.rigidBodies, snapshot.grid.size(), snapshot.width,
                         snapshot.height, [&](int index) { return snapshot.grid[index].matId; }))
    return;
  std::unordered_set<std::uint64_t> connectionIds;
  const auto exists = [&](std::uint64_t id) {
    return id == 0 || std::any_of(snapshot.rigidBodies.begin(), snapshot.rigidBodies.end(),
                                  [&](const auto &b) { return b.id == id; });
  };
  for (const auto &c : snapshot.connections) {
    if (!c.id || !connectionIds.insert(c.id).second || c.bodyA == c.bodyB || !exists(c.bodyA) ||
        !exists(c.bodyB) || static_cast<int>(c.type) < 0 || static_cast<int>(c.type) > 3 ||
        c.length < 0 || c.stiffness < 0 || c.damping < 0 || c.maxForce <= 0 || c.maxTorque <= 0)
      return;
    for (float v : {c.localAx, c.localAy, c.localBx, c.localBy, c.length, c.referenceAngle,
                    c.stiffness, c.damping, c.maxForce, c.maxTorque, c.lowerAngle, c.upperAngle})
      if (!std::isfinite(v))
        return;
    if (c.lowerAngle > c.upperAngle)
      return;
  }
  Anatomy validatedHumans;
  if (!validatedHumans.restore(snapshot.humans))
    return;
  ProjectileSystem validatedProjectiles;
  if (!validatedProjectiles.restore(snapshot.projectiles))
    return;
  if (width != snapshot.width || height != snapshot.height)
    resize(snapshot.width, snapshot.height);
  ++visualRevision;
  grid = snapshot.grid;
  tempA = tempB = snapshot.temperature;
  humidA = humidB = snapshot.humidity;
  nutA = nutB = snapshot.nutrients;
  soilWater = soilWaterNext = snapshot.soilWater;
  atmosphericVapor = snapshot.atmosphericVapor;
  atmosphericCloud = snapshot.atmosphericCloud;
  elapsedTime = snapshot.elapsedTime;
  pendingSimulationSeconds = snapshot.pendingSimulationSeconds;
  simulationSteps = snapshot.simulationSteps;
  timeOfDay = snapshot.timeOfDay;
  daylight = snapshot.daylight;
  rainEnabled = false;
  dayNightEnabled = false;
  biome = Biome::Temperate;
  environment = Environment::Laboratory;
  emitters = snapshot.emitters;
  seed = snapshot.seed;
  reactionEvents = snapshot.reactions;
  cloudiness = 0;
  wind = snapshot.wind;
  automaticWeather = false;
  stormIntensity = 0;
  stormTicks = 0;
  tornadoX = snapshot.tornadoX;
  tornadoTicks = 0;
  climateOffset = snapshot.climateOffset;
  dayLengthSeconds = snapshot.dayLengthSeconds;
  groundLevel = std::clamp(snapshot.groundLevel, 0, height - 1);
  liquidSolver.reset();
  updatePressure();
  ambientTemperature = 0.06f;
  ambientHumidity = 0.06f;
  usingBufferA = true;
  fieldTickCounter = snapshot.fieldTickCounter;
  hydrologyTickCounter = snapshot.hydrologyTickCounter;
  lifeTickCounter = snapshot.lifeTickCounter;
  weatherTickCounter = snapshot.weatherTickCounter;
  emitterTickCounter = snapshot.emitterTickCounter;
  auto state = rigidGrid();
  rigidBodies.restoreState(snapshot.rigidBodies, state);
  rigidBodies.restoreConnections(snapshot.connections);
  windField = snapshot.windField;
  projectileSystem.restore(snapshot.projectiles);
  anatomy.restore(snapshot.humans);
  anatomy.refresh(*this);
  electricity.refreshActive(grid);
  surfaceDirty = true;
  for (auto &chunk : chunks)
    chunk.setDirty(true);
  structuralActivityTicks = 240;
  logEvent("Estado anterior restaurado");
}
