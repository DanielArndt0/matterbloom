#include "ProjectileSystem.h"
#include "World.h"
#include "LiquidMixture.h"
#include "Units.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

namespace {
constexpr std::array<ProjectileSystem::WeaponDef, 3> weapons{
    {{"Pistola", 280.f, .008f, .22f, .008f, 1},
     {"Rifle", 640.f, .004f, .11f, .004f, 1},
     {"Espingarda", 280.f, .0035f, .8f, .07f, 7}}};
constexpr std::array<int, 3> capacities{{120, 90, 24}};
int weaponIndex(ProjectileSystem::Weapon weapon) { return static_cast<int>(weapon); }
float impactResistance(const MaterialDef &material, const Particle &particle, float energy,
                       float mass, float distanceCells, const LiquidMixture &mixture) {
  if (material.state == MatterState::Gas || material.state == MatterState::Plasma)
    return 0;
  if (material.state == MatterState::Liquid) {
    const float area = .000012f + .000018f * mass / .008f;
    const float exponent = mixture.density(particle) * .6f * area * Units::CellMeters *
                           distanceCells * particle.volume / mass;
    return energy * (-std::expm1(-std::max(0.f, exponent)));
  }
  float specific = 160.f * (.25f + material.cohesion) * (.25f + material.pressureResistance);
  if (material.name == "Metal" || material.name == "ReinforcedConcrete")
    specific = 900;
  else if (material.name == "Wood")
    specific = 100;
  else if (material.name == "Glass")
    specific = 15;
  else if (material.name == "Flesh")
    specific = 10;
  else if (material.name == "Bone")
    specific = 80;
  if (material.state == MatterState::Granular)
    specific *= .18f;
  const float targetMass = std::max(.05f, material.density) * 1000 * Units::CellMeters *
                           Units::CellMeters * particle.volume;
  return std::max(0.f, targetMass * specific * distanceCells);
}
}
const ProjectileSystem::WeaponDef &ProjectileSystem::specification(Weapon weapon) {
  return weapons[std::clamp(weaponIndex(weapon), 0, 2)];
}
int ProjectileSystem::ammo(Weapon weapon) const {
  const int index = weaponIndex(weapon);
  return index >= 0 && index < 3 ? data.ammunition[index] : 0;
}
void ProjectileSystem::reload(Weapon weapon) {
  const int index = weaponIndex(weapon);
  if (index >= 0 && index < 3)
    data.ammunition[index] = capacities[index];
}
void ProjectileSystem::emitFeedback(FeedbackEvent::Kind kind, Weapon weapon, int material, float x,
                                    float y, float dx, float dy, float time, float energy) {
  if (!std::isfinite(energy) || energy <= 0 || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(time))
    return;
  if (kind == FeedbackEvent::Kind::Impact && (energy < .5f || feedbackImpacts_++ >= 8))
    return;
  const auto serial = ++feedbackSerial_;
  feedback_[(serial - 1) % feedbackCapacity] = {kind, serial, weapon, material, x,
                                                y,    dx,     dy,     time,     energy};
}
void ProjectileSystem::reset() {
  data = State{};
  stats_ = {};
  feedback_ = {};
  feedbackSerial_ = 0;
  feedbackImpacts_ = 0;
  ++feedbackGeneration_;
}
bool ProjectileSystem::fire(World &world, float x, float y, float dx, float dy, Weapon weapon) {
  const int index = weaponIndex(weapon);
  if (index < 0 || index >= 3 || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(dx) ||
      !std::isfinite(dy) || x < 0 || y < 0 || x >= world.getWidth() || y >= world.getHeight() ||
      data.cooldown[index] > 1e-6f || data.ammunition[index] <= 0)
    return false;
  const float length = std::hypot(dx, dy);
  if (!std::isfinite(length) || length < 1e-6f)
    return false;
  dx /= length;
  dy /= length;
  const auto &gun = weapons[index];
  if (data.projectiles.size() + gun.pellets > maximumProjectiles)
    return false;
  data.projectiles.reserve(maximumProjectiles);
  const float jitter =
      (float((data.serial * 1664525u + 1013904223u) & 65535u) / 65535.f - .5f) * gun.spread * .2f;
  for (int pellet = 0; pellet < gun.pellets; ++pellet) {
    const float spread =
        gun.pellets > 1 ? gun.spread * (2.f * pellet / (gun.pellets - 1) - 1.f) : 0;
    const float angle = spread + jitter, c = std::cos(angle), s = std::sin(angle);
    Projectile p;
    p.x = p.previousX = x;
    p.y = p.previousY = y;
    p.vx = (dx * c - dy * s) * gun.muzzleSpeed;
    p.vy = (dx * s + dy * c) * gun.muzzleSpeed;
    p.mass = gun.mass;
    p.energy = .5f * p.mass * gun.muzzleSpeed * gun.muzzleSpeed;
    p.lifetime = 2.5f;
    data.projectiles.push_back(p);
    stats_.injectedEnergyJ += p.energy;
  }
  --data.ammunition[index];
  data.cooldown[index] = gun.cooldown;
  ++data.serial;
  ++stats_.shots;
  emitFeedback(FeedbackEvent::Kind::Shot, weapon, 0, x, y, dx, dy, world.elapsedTime,
               .5f * gun.mass * gun.muzzleSpeed * gun.muzzleSpeed * gun.pellets);
  stats_.active = static_cast<int>(data.projectiles.size());
  return true;
}
void ProjectileSystem::step(World &world, float dt) {
  if (!std::isfinite(dt) || dt <= 0 || dt > .1f)
    return;
  const auto start = std::chrono::steady_clock::now();
  stats_.hits = 0;
  stats_.absorbedEnergyJ = stats_.expiredEnergyJ = 0;
  feedbackImpacts_ = 0;
  for (float &cooldown : data.cooldown)
    cooldown = std::max(0.f, cooldown - dt);
  const auto &db = MaterialDB::getInstance();
  const LiquidMixture mixture(db);
  std::size_t alive = 0;
  for (auto p : data.projectiles) {
    p.previousX = p.x;
    p.previousY = p.y;
    p.lifetime -= dt;
    p.vy += 9.81f * world.getGravityScale() * dt;
    p.energy = .5f * p.mass * (p.vx * p.vx + p.vy * p.vy);
    float remaining = dt;
    bool stopped = false;

    for (int visits = 0;
         remaining > 0 && !stopped && visits < world.getWidth() + world.getHeight() + 8; ++visits) {
      const int x = static_cast<int>(std::floor(p.x)), y = static_cast<int>(std::floor(p.y));
      if (!world.inBounds(x, y)) {
        stopped = true;
        break;
      }
      const float oldSpeed = std::hypot(p.vx, p.vy);
      const float boundX = p.vx > 0 ? float(x + 1) : float(x),
                  boundY = p.vy > 0 ? float(y + 1) : float(y);
      const float estimateX = p.vx == 0 ? std::numeric_limits<float>::infinity()
                                        : std::max(0.f, (boundX - p.x) * Units::CellMeters / p.vx);
      const float estimateY = p.vy == 0 ? std::numeric_limits<float>::infinity()
                                        : std::max(0.f, (boundY - p.y) * Units::CellMeters / p.vy);
      const float travelCells =
          oldSpeed * std::min({remaining, estimateX, estimateY}) / Units::CellMeters;
      const auto particle = world.getParticle(x, y);
      if (particle.matId && particle.volume > 0) {
        const auto &material = db.getMaterial(particle.matId);
        const float absorbed =
            std::clamp(impactResistance(material, particle, p.energy, p.mass, travelCells, mixture),
                       0.f, p.energy);
        if (absorbed > 0) {
          const float speed = std::hypot(p.vx, p.vy),
                      nextEnergy = std::max(0.f, p.energy - absorbed);
          const float nextSpeed = std::sqrt(2 * nextEnergy / p.mass);
          const float impulse = p.mass * (speed - nextSpeed), dx = speed > 0 ? p.vx / speed : 0,
                      dy = speed > 0 ? p.vy / speed : 0;
          world.applyProjectileHit(x, y, absorbed, dx * impulse, dy * impulse);
          emitFeedback(FeedbackEvent::Kind::Impact, Weapon::Pistol, particle.matId, p.x, p.y, dx,
                       dy, world.elapsedTime, absorbed);
          p.energy = nextEnergy;
          p.vx = dx * nextSpeed;
          p.vy = dy * nextSpeed;
          stats_.absorbedEnergyJ += absorbed;
          ++stats_.hits;
          if (p.energy <= .5f) {
            stopped = true;
            break;
          }
        }
      }
      const float cx = p.vx / Units::CellMeters, cy = p.vy / Units::CellMeters;
      const float infinity = std::numeric_limits<float>::infinity();
      const float edgeX = cx > 0 ? float(x + 1) : float(x),
                  edgeY = cy > 0 ? float(y + 1) : float(y);
      const float tx = cx == 0 ? infinity : std::max(0.f, (edgeX - p.x) / cx);
      const float ty = cy == 0 ? infinity : std::max(0.f, (edgeY - p.y) / cy);
      const float untilExit = std::min(tx, ty);
      if (untilExit < remaining && std::abs(tx - ty) < 1e-7f) {
        const int nx = x + (cx > 0 ? 1 : -1), ny = y + (cy > 0 ? 1 : -1);
        auto barrier = [&](int bx, int by) {
          if (!world.inBounds(bx, by))
            return false;
          const auto cell = world.getParticle(bx, by);
          return cell.matId && cell.volume >= .5f &&
                 db.getMaterial(cell.matId).state == MatterState::Solid;
        };
        if (barrier(nx, y) && barrier(x, ny)) {
          const float energy = p.energy * .5f, ix = p.mass * p.vx * .5f, iy = p.mass * p.vy * .5f;
          world.applyProjectileHit(nx, y, energy, ix, iy);
          world.applyProjectileHit(x, ny, energy, ix, iy);
          emitFeedback(FeedbackEvent::Kind::Impact, Weapon::Pistol, world.getParticle(nx, y).matId,
                       p.x + cx * untilExit, p.y + cy * untilExit,
                       oldSpeed > 0 ? p.vx / oldSpeed : 0, oldSpeed > 0 ? p.vy / oldSpeed : 0,
                       world.elapsedTime, p.energy);
          stats_.absorbedEnergyJ += p.energy;
          stats_.hits += 2;
          p.energy = 0;
          p.x += cx * untilExit;
          p.y += cy * untilExit;
          stopped = true;
          break;
        }
      }
      if (untilExit >= remaining || !std::isfinite(untilExit)) {
        p.x += cx * remaining;
        p.y += cy * remaining;
        remaining = 0;
      } else {
        p.x += cx * untilExit;
        p.y += cy * untilExit;
        remaining -= untilExit;
        if (tx <= ty)
          p.x = std::nextafter(edgeX, edgeX + (cx > 0 ? 1.f : -1.f));
        if (ty <= tx)
          p.y = std::nextafter(edgeY, edgeY + (cy > 0 ? 1.f : -1.f));
      }
    }
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.energy) || p.lifetime <= 0 ||
        p.energy <= .5f || p.x < 0 || p.y < 0 || p.x >= world.getWidth() ||
        p.y >= world.getHeight())
      stopped = true;
    if (stopped)
      stats_.expiredEnergyJ += std::max(0.f, p.energy);
    else
      data.projectiles[alive++] = p;
  }
  data.projectiles.resize(alive);
  stats_.active = static_cast<int>(alive);
  stats_.stepMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
bool ProjectileSystem::restore(const State &state) {
  if (state.projectiles.size() > maximumProjectiles)
    return false;
  for (int i = 0; i < 3; ++i)
    if (state.ammunition[i] < 0 || state.ammunition[i] > capacities[i] ||
        !std::isfinite(state.cooldown[i]) || state.cooldown[i] < 0 ||
        state.cooldown[i] > weapons[i].cooldown)
      return false;
  for (const auto &p : state.projectiles) {
    for (float v : {p.x, p.y, p.previousX, p.previousY, p.vx, p.vy, p.mass, p.energy, p.lifetime})
      if (!std::isfinite(v))
        return false;
    if (p.x < 0 || p.y < 0 || p.x > 4096 || p.y > 4096 || p.mass <= 0 || p.mass > .1f ||
        p.energy < 0 || p.energy > 1e6f || p.lifetime <= 0 || p.lifetime > 2.5f)
      return false;
    const double kinetic = .5 * double(p.mass) * (double(p.vx) * p.vx + double(p.vy) * p.vy);
    if (std::abs(kinetic - p.energy) > std::max(.01, kinetic * .0001))
      return false;
  }
  data = state;
  stats_.active = static_cast<int>(data.projectiles.size());
  feedback_ = {};
  feedbackSerial_ = 0;
  feedbackImpacts_ = 0;
  ++feedbackGeneration_;
  return true;
}
