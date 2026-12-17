#include "World.h"
#include "AqueousMixture.h"
#include "Units.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <string>
#include <stdexcept>

#include <vector>

namespace {
bool structural(int id) {
  static const std::array<bool, 256> entries = [] {
    std::array<bool, 256> result{};
    const auto &db = MaterialDB::getInstance();
    for (int id = 1; id < 256; ++id) {
      const auto &material = db.getMaterial(id);
      if (material.id != id || material.state != MatterState::Solid)
        continue;
      bool organic = false;
      for (const char *name : {"Plant", "Moss", "Algae", "Grass", "Flower", "PineNeedles",
                               "Mushroom", "Mycelium", "Shrub", "Roots"})
        if (material.name == name)
          organic = true;
      result[static_cast<std::size_t>(id)] = !organic;
    }
    return result;
  }();
  return id > 0 && id < 256 && entries[static_cast<std::size_t>(id)];
}

float strengthFor(const MaterialDef &def) {
  return std::max(0.24f, 0.32f + def.pressureResistance * 0.72f + def.cohesion * 0.58f);
}

float distanceFalloff(float distance, float radius) {
  const float value = std::max(0.0f, 1.0f - distance / std::max(1.0f, radius));
  return value * value * (3.0f - 2.0f * value);
}

}

bool World::isStructural(int materialId) const { return structural(materialId); }

void World::logEvent(const std::string &message) {
  recentEvents.push_front(message);
  while (recentEvents.size() > 14)
    recentEvents.pop_back();
}

void World::damageStructure(int x, int y, float amount) {
  if (!inBounds(x, y) || amount <= 0.0f)
    return;
  surfaceDirty = true;
  const int index = getIndex(x, y);
  Particle &particle = grid[index];
  if (!particle.matId)
    return;
  const auto &db = MaterialDB::getInstance();
  const auto &material = db.getMaterial(particle.matId);
  if (material.state != MatterState::Solid)
    return;
  structuralActivityTicks = 240;
  particle.damage = std::min(8.0f, particle.damage + amount / (particle.anchored ? 1.9f : 1.0f));
  const float threshold = strengthFor(material) * MaterialCuring::strengthMultiplier(particle, db);
  if (particle.damage >= threshold * 0.42f && amount >= 0.12f) {
    const float transfer = std::min(threshold * 0.42f, amount * 0.35f);
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx) {
        if ((!dx && !dy) || !inBounds(x + dx, y + dy))
          continue;
        auto &neighbor = grid[getIndex(x + dx, y + dy)];
        if (neighbor.matId != particle.matId)
          continue;
        const float orientation = (dx && dy) ? 0.35f : 0.70f;
        neighbor.damage =
            std::min(threshold * 1.60f,
                     neighbor.damage + transfer * orientation / (neighbor.anchored ? 1.9f : 1.0f));
        wakeAt(x + dx, y + dy);
      }
  }
  if (particle.damage < threshold * 1.65f) {
    wakeAt(x, y);
    return;
  }

  const float electricCharge = particle.electricCharge;
  const float oldX = particle.velocityX;
  const float oldY = particle.velocityY;
  const float volume = particle.volume, subcellX = particle.subcellX, subcellY = particle.subcellY;
  const float temperatureA = tempA[index], temperatureB = tempB[index], water = soilWater[index];
  const bool organic = material.name == "Wood" || material.name == "Roots";
  int debris = 0;
  if (organic)
    debris = db.getId("Wood");
  else if (material.name == "Glass" || material.name == "Brick" || material.name == "Wall" ||
           material.name == "Concrete")
    debris = db.getId("Gravel");
  else if (material.name == "Metal" || material.name == "ReinforcedConcrete")
    debris = db.getId("Metal");
  else
    debris = db.getId("FracturedRock");
  setParticle(x, y, debris);
  auto &fragment = grid[index];
  fragment.electricCharge = electricCharge;
  fragment.volume = volume;
  fragment.subcellX = subcellX;
  fragment.subcellY = subcellY;
  tempA[index] = temperatureA;
  tempB[index] = temperatureB;
  soilWater[index] = water;
  fragment.velocityX = std::clamp(oldX * 0.7f + (std::rand() % 101 - 50) * 0.012f, -5.0f, 5.0f);
  fragment.velocityY = std::clamp(oldY * 0.7f - 0.7f, -5.0f, 5.0f);
  fragment.damage = 0.0f;
  fragment.anchored = false;
  ++reactionEvents;
}

int World::applyForce(int x, int y, float radius, float intensity, ForceMode mode, float directionX,
                      float directionY, int selectedMaterial, bool directed) {
  if (!inBounds(x, y) || !std::isfinite(radius) || !std::isfinite(intensity) ||
      !std::isfinite(directionX) || !std::isfinite(directionY))
    return 0;
  surfaceDirty = true;
  radius = std::clamp(radius, 1.0f, 96.0f);
  intensity = std::clamp(intensity, 0.05f, 100.0f);
  const float length = std::sqrt(directionX * directionX + directionY * directionY);
  directionX = length > 0.0001f ? directionX / length : 1.0f;
  directionY = length > 0.0001f ? directionY / length : 0.0f;
  const int r = static_cast<int>(std::ceil(radius));
  const auto &db = MaterialDB::getInstance();
  const AqueousMixture aqueous(db);
  const int left = std::max(0, x - r), right = std::min(width - 1, x + r);
  const int top = std::max(0, y - r), bottom = std::min(height - 1, y + r);
  int touched = 0;

  if (mode == ForceMode::Fan) {
    if (windField.velocities().empty())
      windField.step(width, height, grid, usingBufferA ? tempA : tempB, wind * 5.f, 0, elapsedTime);
    windField.addImpulse(static_cast<float>(x), static_cast<float>(y), radius, directionX,
                         directionY, std::min(200.f, intensity * 2.f));
    for (int yy = top; yy <= bottom; ++yy)
      for (int xx = left; xx <= right; ++xx)
        if (std::hypot(float(xx - x), float(yy - y)) <= radius) {
          wakeAt(xx, yy);
          ++touched;
        }
    structuralActivityTicks = 240;
    structuralTickCounter = 3;
    return touched;
  }

  for (int yy = top; yy <= bottom; ++yy) {
    for (int xx = left; xx <= right; ++xx) {
      const float dx = static_cast<float>(xx - x), dy = static_cast<float>(yy - y);
      const float distance = std::sqrt(dx * dx + dy * dy);
      if (distance > radius)
        continue;
      const int index = getIndex(xx, yy);
      Particle &particle = grid[index];
      if (!particle.matId)
        continue;
      if (mode == ForceMode::Anchor || mode == ForceMode::Release) {
        if (!structural(particle.matId))
          continue;
        particle.anchored = mode == ForceMode::Anchor;
        structuralActivityTicks = 240;
        if (particle.anchored)
          particle.velocityX = particle.velocityY = 0.0f;
        else {
          particle.damage = std::max(particle.damage, 0.04f);
        }
        ++touched;
        wakeAt(xx, yy);
        continue;
      }

      const auto &def = db.getMaterial(particle.matId);
      const float falloff = distanceFalloff(distance, radius);
      const float density = aqueous.contains(particle.matId)
                                ? aqueous.density(particle)
                                : std::max(0.05f, std::abs(def.density)) * 1000.f;
      float fx = directionX, fy = directionY;
      if ((mode == ForceMode::Impulse && !directed) || mode == ForceMode::Explosion ||
          mode == ForceMode::Attraction) {
        const float divisor = std::max(1.0f, distance);
        fx = dx / divisor;
        fy = dy / divisor;
        if (mode == ForceMode::Attraction) {
          fx = -fx;
          fy = -fy;
        }
      }
      if (mode == ForceMode::Fan && def.state == MatterState::Solid && !structural(particle.matId))
        continue;
      const float forceDensity = intensity * falloff *
                                 (mode == ForceMode::Fan   ? 72000.f
                                  : mode == ForceMode::Jet ? 180000.f
                                                           : 360000.f);
      const float impulse =
          forceDensity * fixedTimeStep() / (density * Units::CellMeters * Units::SimulationHz);
      particle.velocityX += fx * impulse;
      particle.velocityY += fy * impulse;
      const float maxVelocity = (def.state == MatterState::Solid ? 80.f : 24.f) /
                                (Units::CellMeters * Units::SimulationHz);
      const float speed = std::hypot(particle.velocityX, particle.velocityY);
      if (speed > maxVelocity) {
        particle.velocityX *= maxVelocity / speed;
        particle.velocityY *= maxVelocity / speed;
      }
      if (def.state == MatterState::Solid) {
        if (particle.anchored)
          particle.velocityX = particle.velocityY = 0.0f;
        if (mode == ForceMode::Explosion || mode == ForceMode::Impulse)
          damageStructure(xx, yy, impulse * .55f + intensity * falloff * .18f);
      }
      if (mode == ForceMode::Explosion) {
        changeTemperature(xx, yy, 0.28f * falloff * intensity);
        pressureField[index] =
            std::max(pressureField[index], std::min(1.0f, falloff * intensity * 0.28f));
        if (def.flammability && falloff * intensity > 2.2f && std::rand() % 6 == 0)
          setParticle(xx, yy, db.getId("Fire"));
      }
      wakeAt(xx, yy);
      ++touched;
    }
  }

  if (mode == ForceMode::Jet) {
    const auto &selected = db.getMaterial(selectedMaterial);
    const int liquidId =
        selected.state == MatterState::Liquid ? selectedMaterial : db.getId("Water");
    const int droplets = std::clamp(static_cast<int>(intensity * 3.0f), 1, 18);
    for (int i = 0; i < droplets; ++i) {
      const int px =
          x + static_cast<int>(std::round(directionX * (1 + i % 6))) + (std::rand() % 3 - 1);
      const int py =
          y + static_cast<int>(std::round(directionY * (1 + i % 6))) + (std::rand() % 3 - 1);
      if (!inBounds(px, py) || getParticle(px, py).matId)
        continue;
      setParticle(px, py, liquidId);
      auto &droplet = getParticleRef(px, py);
      const float speed =
          std::min(24.f, 2.f + intensity * .65f) / (Units::CellMeters * Units::SimulationHz);
      droplet.velocityX = directionX * speed;
      droplet.velocityY = directionY * speed;
      ++touched;
    }
  }

  if (mode == ForceMode::Explosion) {
    for (int dy = -2; dy <= 2; ++dy)
      for (int dx = -2; dx <= 2; ++dx)
        if (inBounds(x + dx, y + dy) && grid[getIndex(x + dx, y + dy)].matId == 0 &&
            std::rand() % 4 == 0)
          setParticle(x + dx, y + dy, db.getId(std::rand() % 3 ? "Smoke" : "Fire"));
    logEvent("Explosao em " + std::to_string(x) + ", " + std::to_string(y));
  }
  if (touched > 0 && mode != ForceMode::Anchor && mode != ForceMode::Release &&
      structuralActivityTicks > 0)
    structuralTickCounter = 3;
  return touched;
}

int World::emitMaterial(int x, int y, int materialId, int amount, float intensity, float directionX,
                        float directionY) {
  if (!inBounds(x, y) || materialId <= 0 || amount <= 0 || !std::isfinite(intensity) ||
      !std::isfinite(directionX) || !std::isfinite(directionY))
    return 0;
  const auto &db = MaterialDB::getInstance();
  if (db.getMaterial(materialId).id != materialId)
    return 0;
  const float length =
      std::max(0.0001f, std::sqrt(directionX * directionX + directionY * directionY));
  directionX /= length;
  directionY /= length;
  intensity = std::clamp(intensity, .05f, 100.f);
  int spawned = 0;
  const int capped = std::min(amount, 36);
  for (int offset = 0; offset < 90 && spawned < capped; ++offset) {
    const int layer = static_cast<int>(std::sqrt(static_cast<float>(offset)));
    const int px = x + (offset % 2 ? -layer : layer);
    const int py = y + (offset % 3 == 0 ? -layer : offset % 3 == 1 ? layer : 0);
    if (!inBounds(px, py) || grid[getIndex(px, py)].matId)
      continue;
    setParticle(px, py, materialId);
    auto &p = grid[getIndex(px, py)];
    const float spread = static_cast<float>((offset * 37) % 13 - 6) * 0.075f;
    const float speed =
        std::min(24.f, 2.f + intensity * .65f) / (Units::CellMeters * Units::SimulationHz);
    p.velocityX = directionX * speed - directionY * spread;
    p.velocityY = directionY * speed + directionX * spread;
    ++spawned;
  }
  return spawned;
}

int World::launchObject(float x, float y, int materialId, int radius, float directionX,
                        float directionY, float strength) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(directionX) ||
      !std::isfinite(directionY) || !std::isfinite(strength) || x < 0 || y < 0 || x >= width ||
      y >= height || materialId <= 0 || materialId >= 256)
    return 0;
  const auto &material = MaterialDB::getInstance().getMaterial(materialId);
  if (material.id != materialId)
    return 0;
  const float directionLength = std::hypot(directionX, directionY);
  if (directionLength < 1e-5f)
    return 0;
  radius = std::clamp(radius, 1, 24);
  const int centerX = static_cast<int>(std::round(x)), centerY = static_cast<int>(std::round(y));
  std::vector<int> slots;
  slots.reserve(static_cast<std::size_t>((radius * 2 + 1) * (radius * 2 + 1)));
  for (int dy = -radius; dy <= radius; ++dy)
    for (int dx = -radius; dx <= radius; ++dx) {
      if (dx * dx + dy * dy > radius * radius)
        continue;
      const int px = centerX + dx, py = centerY + dy;
      if (!inBounds(px, py) || grid[getIndex(px, py)].matId)
        return 0;
      slots.push_back(getIndex(px, py));
    }
  const float speed = std::min(65.f, std::clamp(strength, 1.f, 100.f) * .75f) /
                      (Units::CellMeters * Units::SimulationHz);
  for (int index : slots) {
    setParticle(index % width, index / width, materialId);
    auto &p = grid[index];
    p.velocityX = directionX / directionLength * speed;
    p.velocityY = directionY / directionLength * speed;
    p.anchored = false;
  }
  structuralActivityTicks = 240;
  return static_cast<int>(slots.size());
}

bool World::beginDrag(float x, float y, float strength) {
  endDrag();
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(strength) || x < 0 || y < 0 ||
      x >= width || y >= height)
    return false;
  auto state = rigidGrid();
  return rigidBodies.beginDrag(state, x, y, 1500.f * std::clamp(strength, 1.f, 100.f));
}

void World::dragTo(float x, float y, float strength) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(strength)) {
    endDrag();
    return;
  }
  rigidBodies.dragTo(std::clamp(x, -static_cast<float>(width), 2.f * width),
                     std::clamp(y, -static_cast<float>(height), 2.f * height),
                     1500.f * std::clamp(strength, 1.f, 100.f));
}

void World::endDrag() {
  rigidBodies.endDrag();
  rigidBodies.endAim();
}

bool World::installEmitter(const Emitter &device) {
  if (!inBounds(device.x, device.y) || emitters.size() >= 64 || device.mode == ForceMode::Anchor ||
      device.mode == ForceMode::Release || device.materialId < 0 || device.materialId >= 256)
    return false;
  Emitter configured = device;
  const float magnitude = std::hypot(configured.directionX, configured.directionY);
  if (!std::isfinite(magnitude) || magnitude < 0.0001f || !std::isfinite(configured.intensity) ||
      !std::isfinite(configured.radius))
    return false;
  configured.directionX /= magnitude;
  configured.directionY /= magnitude;
  configured.intensity = std::clamp(configured.intensity, 0.1f, 100.0f);
  configured.radius = std::clamp(configured.radius, 1.0f, 40.0f);
  for (const auto &current : emitters)
    if (current.x == device.x && current.y == device.y)
      return false;
  emitters.push_back(configured);
  return true;
}

void World::clearEmitters() { emitters.clear(); }

void World::updateEmitters() {
  ++emitterTickCounter;
  if (emitterTickCounter % 3 != 0)
    return;
  const auto &db = MaterialDB::getInstance();
  for (const auto &emitter : emitters) {
    if (emitter.mode == ForceMode::Explosion && emitterTickCounter % 30 != 0)
      continue;
    if (emitter.mode == ForceMode::Launch) {
      const int id = emitter.materialId > 0 ? emitter.materialId : db.getId("Stone");
      emitMaterial(emitter.x, emitter.y, id, 5, emitter.intensity, emitter.directionX,
                   emitter.directionY);
    } else {
      applyForce(emitter.x, emitter.y, emitter.radius, emitter.intensity, emitter.mode,
                 emitter.directionX, emitter.directionY, emitter.materialId, true);
    }
  }
}

bool World::integrateMotion(int x, int y, const MaterialDef &material) {
  const int index = getIndex(x, y);
  Particle &particle = grid[index];
  if (particle.anchored ||
      (std::abs(particle.velocityX) < 0.08f && std::abs(particle.velocityY) < 0.08f)) {
    if (material.state != MatterState::Liquid)
      particle.velocityX = particle.velocityY = 0.0f;
    return false;
  }
  const float vx = particle.velocityX;
  const float vy = particle.velocityY;
  const float magnitude = std::max(std::abs(vx), std::abs(vy));
  particle.subcellX = std::clamp(particle.subcellX + vx, -6.0f, 6.0f);
  particle.subcellY = std::clamp(particle.subcellY + vy, -6.0f, 6.0f);
  const int intendedX = std::clamp(static_cast<int>(std::trunc(particle.subcellX)), -6, 6);
  const int intendedY = std::clamp(static_cast<int>(std::trunc(particle.subcellY)), -6, 6);
  if (!intendedX && !intendedY)
    return false;
  const int steps = std::clamp(std::max(std::abs(intendedX), std::abs(intendedY)), 1, 6);
  int cx = x, cy = y;
  bool moved = false;
  bool collided = false;
  for (int step = 1; step <= steps; ++step) {
    const int nx = x + static_cast<int>(std::round(intendedX * static_cast<float>(step) / steps));
    const int ny = y + static_cast<int>(std::round(intendedY * static_cast<float>(step) / steps));
    if (!inBounds(nx, ny))
      break;
    if (nx == cx && ny == cy)
      continue;
    auto facePassable = [&](int faceX, int faceY) {
      const auto &cell = grid[getIndex(faceX, faceY)];
      if (!cell.matId)
        return true;
      const auto &other = MaterialDB::getInstance().getMaterial(cell.matId);
      if (other.state != MatterState::Liquid && other.state != MatterState::Gas &&
          other.state != MatterState::Plasma)
        return false;
      return material.state == MatterState::Gas || material.state == MatterState::Plasma
                 ? material.density < other.density
                 : material.density > other.density;
    };
    const bool closedCorner =
        nx != cx && ny != cy && !facePassable(nx, cy) && !facePassable(cx, ny);
    if (closedCorner || !tryMove(cx, cy, nx, ny, material)) {
      collided = true;
      const float impact = magnitude * std::clamp(material.density, 0.3f, 4.0f) * 0.10f;
      if (grid[getIndex(nx, ny)].matId)
        damageStructure(nx, ny, impact);
      damageStructure(cx, cy, impact * 0.15f);
      auto &current = grid[getIndex(cx, cy)];
      if (material.state == MatterState::Liquid && magnitude > 1.25f) {
        const float splash = std::min(2.5f, magnitude * material.turbulence);
        for (int side : {-1, 1}) {
          const int sx = cx + side;
          if (!inBounds(sx, cy))
            continue;
          auto &neighbor = grid[getIndex(sx, cy)];
          if (neighbor.matId != current.matId)
            continue;
          neighbor.velocityX = std::clamp(neighbor.velocityX + side * splash, -5.0f, 5.0f);
          neighbor.velocityY = std::min(neighbor.velocityY, -0.4f - splash * 0.7f);
          wakeAt(sx, cy);
        }
        current.velocityX += (std::rand() % 2 ? 1.0f : -1.0f) * splash * 0.65f;
      }
      current.subcellX = current.subcellY = 0.0f;
      current.velocityX *= -0.20f;
      current.velocityY *= material.state == MatterState::Liquid ? -0.22f : -0.13f;
      if (std::abs(current.velocityX) < 0.4f)
        current.velocityX = 0.0f;
      if (std::abs(current.velocityY) < 0.4f)
        current.velocityY = 0.0f;
      break;
    }
    cx = nx;
    cy = ny;
    moved = true;
  }
  if (grid[getIndex(cx, cy)].matId == material.id) {
    auto &current = grid[getIndex(cx, cy)];
    if (!collided) {
      current.subcellX = std::clamp(current.subcellX - (cx - x), -1.0f, 1.0f);
      current.subcellY = std::clamp(current.subcellY - (cy - y), -1.0f, 1.0f);
    }
    const float drag = material.state == MatterState::Gas ? 0.93f
                       : material.state == MatterState::Liquid
                           ? 0.993f - material.viscosity * 0.050f
                           : 0.84f;
    current.velocityX *= drag;
    current.velocityY =
        std::clamp(current.velocityY * drag + (material.state == MatterState::Gas      ? -0.05f
                                               : material.state == MatterState::Liquid ? 0.0f
                                                                                       : 0.12f),
                   -6.0f, 6.0f);
    current.updated_this_frame = moved;
  }
  return moved;
}

void World::updateStructures() {
  auto state = rigidGrid();
  if (!rigidBodies.step(state, fixedTimeStep(), gravityScale))
    throw std::runtime_error("Rigid body integration: " + rigidBodies.lastError());
  for (std::size_t b = 0; b < rigidBodies.bodyCount(); ++b) {
    const auto &body = rigidBodies.body(b);
    if (!body.anchored && std::abs(body.vx) + std::abs(body.vy) + std::abs(body.omega) > 1e-5f)
      for (const auto &cell : body.cells)
        wakeAt(cell.gridIndex % width, cell.gridIndex / width);
  }
}
