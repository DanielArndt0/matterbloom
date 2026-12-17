#include "MaterialImpact.h"
#include "RigidBodySystem.h"
#include "AqueousMixture.h"
#include "LiquidMixture.h"
#include "GridMatching.h"
#include "MaterialDB.h"
#include "WindField.h"
#include "MaterialCuring.h"
#include <box2d/box2d.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace {
constexpr float cellSize = RigidBodySystem::cellMeters();

constexpr double boxMassScale = 1e10;
double physicalMass(b2BodyId body) { return b2Body_GetMass(body) / boxMassScale; }
double physicalInertia(b2BodyId body) { return b2Body_GetRotationalInertia(body) / boxMassScale; }
using Clock = std::chrono::steady_clock;
double milliseconds(Clock::time_point from, Clock::time_point to) {
  return std::chrono::duration<double, std::milli>(to - from).count();
}
bool cohesive(int id) {
  const auto &m = MaterialDB::getInstance().getMaterial(id);
  if (!id || m.state != MatterState::Solid)
    return false;
  for (const char *name : {"Plant", "Moss", "Algae", "Grass", "Flower", "PineNeedles", "Mushroom",
                           "Mycelium", "Shrub", "Roots"})
    if (m.name == name)
      return false;
  return true;
}
double massOf(const Particle &p) {
  return std::max(.1f, MaterialDB::getInstance().getMaterial(p.matId).density) * 1000. * cellSize *
         cellSize * std::max(0.f, p.volume);
}
float materialStrength(const Particle &p) {
  const auto &m = MaterialDB::getInstance().getMaterial(p.matId);
  return std::max(.24f, .32f + m.pressureResistance * .72f + m.cohesion * .58f) *
         MaterialCuring::strengthMultiplier(p, MaterialDB::getInstance());
}
bool compatible(const RigidBodySystem::CellState &a, const RigidBodySystem::CellState &b) {
  const auto &pa = a.particle;
  const auto &pb = b.particle;
  if (pa.assemblyId || pb.assemblyId) {
    if (pa.assemblyId != pb.assemblyId || pa.partId != pb.partId)
      return false;
  } else if (pa.matId != pb.matId)
    return false;
  if ((a.particle.volume != 1.f || b.particle.volume != 1.f) &&
      .5f * (std::sqrt(std::max(0.f, a.particle.volume)) +
             std::sqrt(std::max(0.f, b.particle.volume))) <
          .999f)
    return false;
  return true;
}
std::uint64_t localKey(const RigidBodySystem::CellState &c) {
  const auto x =
      static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(c.localX * 1024)));
  const auto y =
      static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(c.localY * 1024)));
  return (static_cast<std::uint64_t>(x) << 32) | y;
}
std::uint64_t mixLocal(std::uint64_t value) {
  value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
  value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
  return value ^ (value >> 31);
}
bool bond(const RigidBodySystem::CellState &a, const RigidBodySystem::CellState &b) {
  if (!compatible(a, b))
    return false;
  const auto &pa = a.particle;
  const auto &pb = b.particle;
  const float stress = .5f * (pa.damage / materialStrength(pa) + pb.damage / materialStrength(pb));
  if (stress < .4f)
    return true;
  const auto ka = localKey(a), kb = localKey(b);
  const auto hash = mixLocal(std::min(ka, kb)) ^ mixLocal(std::max(ka, kb) ^ 0x9e3779b97f4a7c15ull);
  return stress < .44f + static_cast<float>((hash >> 12) & 255u) * (.42f / 255);
}
struct Rectangle {
  float x, y, w, h;
  int material;
};
std::vector<Rectangle> rectangles(const std::vector<RigidBodySystem::CellState> &cells) {
  std::vector<Rectangle> result;
  if (cells.empty())
    return result;
  float minX = cells[0].localX, minY = cells[0].localY;
  for (const auto &c : cells) {
    minX = std::min(minX, c.localX);
    minY = std::min(minY, c.localY);
  }
  std::map<std::pair<int, int>, int> mask;
  for (const auto &c : cells) {
    if (c.particle.volume != 1.f) {
      const float side = std::sqrt(std::max(0.f, c.particle.volume));
      if (side > 0)
        result.push_back({c.localX, c.localY, side, side, c.particle.matId});
    } else
      mask[{static_cast<int>(std::lround((c.localY - minY) * 1024)),
            static_cast<int>(std::lround((c.localX - minX) * 1024))}] = c.particle.matId;
  }
  while (!mask.empty()) {
    const int y = mask.begin()->first.first, x = mask.begin()->first.second,
              material = mask.begin()->second;
    int w = 1, h = 1;
    while (mask.count({y, x + w * 1024}) && mask.at({y, x + w * 1024}) == material)
      ++w;
    bool row = true;
    while (row) {
      for (int dx = 0; dx < w; ++dx)
        if (!mask.count({y + h * 1024, x + dx * 1024}) ||
            mask.at({y + h * 1024, x + dx * 1024}) != material) {
          row = false;
          break;
        }
      if (row)
        ++h;
    }
    for (int dy = 0; dy < h; ++dy)
      for (int dx = 0; dx < w; ++dx)
        mask.erase({y + dy * 1024, x + dx * 1024});
    result.push_back({minX + x / 1024.f + (w - 1) * .5f, minY + y / 1024.f + (h - 1) * .5f,
                      static_cast<float>(w), static_cast<float>(h), material});
  }
  return result;
}
}

struct RigidBodySystem::Impl {
  struct Record {
    BodyState state;
    b2BodyId body = b2_nullBodyId;
    std::size_t shapes = 0;
    bool dirty = false, geometryDirty = false;
  };
  struct Chunk {
    b2BodyId body = b2_nullBodyId;
    std::uint64_t hash = 0;
    std::size_t shapes = 0;
  };
  b2WorldId world = b2_nullWorldId;
  b2BodyId ground = b2_nullBodyId;
  std::uint64_t nextConnectionId = 1;
  std::vector<ConnectionState> connections;
  std::vector<ConnectionView> connectionViews;
  std::vector<b2JointId> joints;
  int width = 0, height = 0;
  std::uint64_t nextId = 1;
  std::vector<Record> records;
  std::vector<std::uint64_t> owners;
  std::vector<Chunk> chunks;
  std::unordered_set<int> invalidated;
  std::unordered_set<std::uint64_t> pressureHeld;
  std::vector<std::size_t> blockedRecords;
  bool blockedByRaster = false;
  std::uint64_t draggedId = 0;
  std::size_t draggedCells = 0;
  b2Vec2 grabLocal{}, dragTarget{};
  float dragForce = 0;
  std::vector<HumanControl> humanControls;
  std::vector<HumanWork> humanWork;
  struct MotorBudget {
    b2JointId joint;
    double reserve, angle;
    std::size_t work;
  };
  std::vector<MotorBudget> motorBudgets;
  std::unordered_map<std::uint32_t, float> supportTime;
  std::uint64_t aimedId = 0;
  float aimAngle = 0, aimTorque = 0;
  struct Impact {
    float energy = 0, speed = 0;
    b2Vec2 point{};
  };
  std::vector<Impact> impacts;
  std::array<PhysicalEvent, eventCapacity> physicalEvents{};
  std::array<PhysicalEvent, eventCapacity> pendingEvents{};
  std::size_t pendingEventCount = 0;
  std::size_t weakestPendingEvent = 0;
  std::uint64_t eventSerial = 0;
  Stats stats;
  std::string error;
  b2BodyId connectionBody(std::uint64_t id) const {
    if (!id)
      return ground;
    for (const auto &record : records)
      if (record.state.id == id)
        return record.body;
    return b2_nullBodyId;
  }
  b2JointId createConnection(const ConnectionState &s) {
    const auto a = connectionBody(s.bodyA), b = connectionBody(s.bodyB);
    if (B2_IS_NULL(a) || B2_IS_NULL(b) || B2_ID_EQUALS(a, b))
      return b2_nullJointId;
    const b2Vec2 la{s.localAx * cellSize, s.localAy * cellSize},
        lb{s.localBx * cellSize, s.localBy * cellSize};
    if (s.type == ConnectionType::Hinge) {
      auto d = b2DefaultRevoluteJointDef();
      d.bodyIdA = a;
      d.bodyIdB = b;
      d.localAnchorA = la;
      d.localAnchorB = lb;
      d.referenceAngle = s.referenceAngle;
      d.enableLimit = s.limitEnabled;
      d.lowerAngle = s.lowerAngle;
      d.upperAngle = s.upperAngle;
      return b2CreateRevoluteJoint(world, &d);
    }
    if (s.type == ConnectionType::Weld) {
      auto d = b2DefaultWeldJointDef();
      d.bodyIdA = a;
      d.bodyIdB = b;
      d.localAnchorA = la;
      d.localAnchorB = lb;
      d.referenceAngle = s.referenceAngle;
      return b2CreateWeldJoint(world, &d);
    }
    auto d = b2DefaultDistanceJointDef();
    d.bodyIdA = a;
    d.bodyIdB = b;
    d.localAnchorA = la;
    d.localAnchorB = lb;
    d.length = std::max(.005f, s.length * cellSize);
    d.enableSpring = true;
    d.hertz = s.type == ConnectionType::Rope ? 0 : s.stiffness;
    d.dampingRatio = s.damping;
    d.enableLimit = s.type == ConnectionType::Rope;
    d.minLength = .005f;
    d.maxLength = d.length;
    return b2CreateDistanceJoint(world, &d);
  }
  void eraseConnection(std::size_t index) {
    if (b2Joint_IsValid(joints[index]))
      b2DestroyJoint(joints[index]);
    connections.erase(connections.begin() + index);
    joints.erase(joints.begin() + index);
  }
  void repairConnections() {
    for (std::size_t i = 0; i < connections.size(); ++i) {
      if (b2Joint_IsValid(joints[i]))
        continue;
      auto &connection = connections[i];
      auto supported = [&](std::uint64_t &id, float &x, float &y) {
        if (id == 0)
          return true;
        const Record *original = nullptr;
        for (const auto &record : records)
          if (record.state.id == id) {
            original = &record;
            break;
          }
        if (!original || original->state.cells.empty())
          return false;
        const auto &identity = original->state.cells.front().particle;
        if (!identity.assemblyId)
          return true;
        for (const auto &cell : original->state.cells)
          if (std::hypot(cell.localX - x, cell.localY - y) < 2.1f)
            return true;
        for (const auto &record : records) {
          if (record.state.cells.empty() ||
              record.state.cells.front().particle.assemblyId != identity.assemblyId ||
              record.state.cells.front().particle.partId != identity.partId ||
              std::abs(record.state.x - original->state.x) > 1e-4f ||
              std::abs(record.state.y - original->state.y) > 1e-4f ||
              std::abs(record.state.angle - original->state.angle) > 1e-4f)
            continue;
          for (const auto &cell : record.state.cells)
            if (std::hypot(cell.localX - x, cell.localY - y) < 2.1f) {
              id = record.state.id;
              return true;
            }
        }
        return false;
      };
      if (supported(connection.bodyA, connection.localAx, connection.localAy) &&
          supported(connection.bodyB, connection.localBx, connection.localBy))
        joints[i] = createConnection(connection);
    }
  }
  void updateConnections(bool breakOverloaded = false) {
    connectionViews.clear();
    connectionViews.reserve(connections.size());
    for (std::size_t i = 0; i < connections.size();) {
      if (!b2Joint_IsValid(joints[i])) {
        eraseConnection(i);
        continue;
      }
      const auto &s = connections[i];
      const auto force = b2Joint_GetConstraintForce(joints[i]);
      const float n = static_cast<float>(
          std::hypot(static_cast<double>(force.x), static_cast<double>(force.y)) / boxMassScale);
      const float torque = static_cast<float>(
          std::abs(static_cast<double>(b2Joint_GetConstraintTorque(joints[i]))) / boxMassScale);
      if (breakOverloaded &&
          (n > s.maxForce || torque > s.maxTorque || !std::isfinite(n) || !std::isfinite(torque))) {
        eraseConnection(i);
        ++stats.brokenConnections;
        continue;
      }
      const auto a = b2Body_GetWorldPoint(connectionBody(s.bodyA),
                                          {s.localAx * cellSize, s.localAy * cellSize});
      const auto b = b2Body_GetWorldPoint(connectionBody(s.bodyB),
                                          {s.localBx * cellSize, s.localBy * cellSize});
      connectionViews.push_back(
          {s, a.x / cellSize, a.y / cellSize, b.x / cellSize, b.y / cellSize, n, torque});
      ++i;
    }
  }
  void emit(PhysicalEvent::Kind kind, int material, float x, float y, float energy, float speed) {
    if (!std::isfinite(energy) || !std::isfinite(speed) || energy < .001f || speed < .35f)
      return;
    const PhysicalEvent event{0, kind, material, x, y, energy, speed};
    if (pendingEventCount < eventCapacity) {
      const auto index = pendingEventCount++;
      pendingEvents[index] = event;
      if (index == 0 || energy < pendingEvents[weakestPendingEvent].energy)
        weakestPendingEvent = index;
    } else if (energy > pendingEvents[weakestPendingEvent].energy) {
      pendingEvents[weakestPendingEvent] = event;
      auto weakest =
          std::min_element(pendingEvents.begin(), pendingEvents.end(),
                           [](const auto &a, const auto &b) { return a.energy < b.energy; });
      weakestPendingEvent = static_cast<std::size_t>(weakest - pendingEvents.begin());
    }
  }
  void commitEvents() {
    for (std::size_t i = 0; i < pendingEventCount; ++i) {
      auto &event = physicalEvents[eventSerial % eventCapacity];
      event = pendingEvents[i];
      event.serial = ++eventSerial;
    }
    pendingEventCount = 0;
  }
  ~Impl() {
    if (B2_IS_NON_NULL(world))
      b2DestroyWorld(world);
  }
  void ensure(Grid &g) {
    if (width == g.width && height == g.height && B2_IS_NON_NULL(world))
      return;
    if (B2_IS_NON_NULL(world))
      b2DestroyWorld(world);
    width = g.width;
    height = g.height;
    records.clear();
    chunks.clear();
    nextId = 1;
    draggedId = 0;
    connections.clear();
    joints.clear();
    connectionViews.clear();
    nextConnectionId = 1;
    physicalEvents = {};
    eventSerial = 0;
    owners.assign(g.particles.size(), 0);
    b2WorldDef def = b2DefaultWorldDef();
    def.gravity = {0, 9.81f};
    world = b2CreateWorld(&def);
    chunks.resize(((width + 31) / 32) * ((height + 31) / 32));
    b2BodyDef boundary = b2DefaultBodyDef();
    const auto body = b2CreateBody(world, &boundary);
    ground = body;
    b2ShapeDef shape = b2DefaultShapeDef();
    shape.material.friction = .6f;
    for (const auto &r :
         std::array<Rectangle, 4>{{{-1.f, height * .5f, 1.f, height + 2.f, 0},
                                   {width * 1.f, height * .5f, 1.f, height + 2.f, 0},
                                   {width * .5f, -1.f, width + 2.f, 1.f, 0},
                                   {width * .5f, height * 1.f, width + 2.f, 1.f, 0}}}) {
      const auto polygon = b2MakeOffsetBox(r.w * .5f * cellSize, r.h * .5f * cellSize,
                                           {r.x * cellSize, r.y * cellSize}, b2Rot_identity);
      b2CreatePolygonShape(body, &shape, &polygon);
    }
  }
  CellState capture(const Grid &g, int index, float lx = 0, float ly = 0) const {
    CellState c;
    c.localX = lx;
    c.localY = ly;
    c.gridIndex = index;
    c.particle = g.particles[index];
    for (int b = 0; b < 2; ++b) {
      c.temperature[b] = (*g.temperature[b])[index];
      c.humidity[b] = (*g.humidity[b])[index];
      c.nutrients[b] = (*g.nutrients[b])[index];
      c.soilWater[b] = (*g.soilWater[b])[index];
    }
    return c;
  }
  void write(Grid &g, int index, const CellState &c) {
    g.particles[index] = c.particle;
    for (int b = 0; b < 2; ++b) {
      (*g.temperature[b])[index] = c.temperature[b];
      (*g.humidity[b])[index] = c.humidity[b];
      (*g.nutrients[b])[index] = c.nutrients[b];
      (*g.soilWater[b])[index] = c.soilWater[b];
    }
  }
  void pull(Record &record) {
    const auto p = b2Body_GetPosition(record.body);
    const auto r = b2Body_GetRotation(record.body);
    const auto v = b2Body_GetLinearVelocity(record.body);
    record.state.x = p.x / cellSize;
    record.state.y = p.y / cellSize;
    record.state.angle = std::atan2(r.s, r.c);
    record.state.vx = v.x / cellSize;
    record.state.vy = v.y / cellSize;
    record.state.omega = b2Body_GetAngularVelocity(record.body);
  }
  void create(Record &r) {
    const auto begin = Clock::now();
    std::unordered_set<std::uint64_t> mask;
    auto key = [](int x, int y) {
      return static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32 |
             static_cast<std::uint32_t>(y);
    };
    for (const auto &c : r.state.cells)
      mask.insert(key(static_cast<int>(std::lround(c.localX * 1024)),
                      static_cast<int>(std::lround(c.localY * 1024))));
    for (auto &c : r.state.cells) {
      const int x = static_cast<int>(std::lround(c.localX * 1024)),
                y = static_cast<int>(std::lround(c.localY * 1024));
      c.exposedEdges = static_cast<unsigned char>(
          (!mask.count(key(x - 1024, y)) ? 1 : 0) | (!mask.count(key(x + 1024, y)) ? 2 : 0) |
          (!mask.count(key(x, y - 1024)) ? 4 : 0) | (!mask.count(key(x, y + 1024)) ? 8 : 0));
    }
    b2BodyDef body = b2DefaultBodyDef();
    body.type = r.state.anchored ? b2_staticBody : b2_dynamicBody;
    body.position = {r.state.x * cellSize, r.state.y * cellSize};
    body.rotation = {std::cos(r.state.angle), std::sin(r.state.angle)};
    body.linearVelocity = {r.state.vx * cellSize, r.state.vy * cellSize};
    body.angularVelocity = r.state.omega;
    body.linearDamping = 0;
    body.angularDamping = 0;
    body.isBullet = !r.state.anchored;
    r.body = b2CreateBody(world, &body);
    const auto rects = rectangles(r.state.cells);
    r.shapes = rects.size();
    for (const auto &rect : rects) {
      const auto &m = MaterialDB::getInstance().getMaterial(rect.material);
      b2ShapeDef shape = b2DefaultShapeDef();
      shape.density = static_cast<float>(std::max(.1f, m.density) * 1000. * boxMassScale);
      shape.updateBodyMass = false;
      shape.enableHitEvents = true;
      shape.material.friction = std::clamp(m.friction, 0.f, 1.f);
      shape.material.restitution = m.name == "Rubber" ? .65f : m.name == "Metal" ? .12f : .03f;
      const auto polygon = b2MakeOffsetBox(rect.w * .5f * cellSize, rect.h * .5f * cellSize,
                                           {rect.x * cellSize, rect.y * cellSize}, b2Rot_identity);
      b2CreatePolygonShape(r.body, &shape, &polygon);
    }
    b2Body_ApplyMassFromShapes(r.body);
    if (!r.state.anchored) {
      double mass = 0, cx = 0, cy = 0, inertia = 0;
      for (const auto &c : r.state.cells) {
        const double m = massOf(c.particle);
        mass += m;
        cx += m * c.localX;
        cy += m * c.localY;
      }
      if (mass > 0) {
        cx /= mass;
        cy /= mass;
      }
      for (const auto &c : r.state.cells) {
        const double x = c.localX - cx, y = c.localY - cy;
        inertia +=
            massOf(c.particle) * (x * x + y * y + c.particle.volume / 6.) * cellSize * cellSize;
      }
      float rotationalInertia = static_cast<float>(inertia * boxMassScale);

      if (rotationalInertia > 0 && !std::isfinite(1.f / rotationalInertia))
        rotationalInertia = 0;
      if (mass > 0)
        b2Body_SetMassData(r.body,
                           {static_cast<float>(mass * boxMassScale),
                            {static_cast<float>(cx * cellSize), static_cast<float>(cy * cellSize)},
                            rotationalInertia});
      b2Body_SetLinearVelocity(r.body, {r.state.vx * cellSize, r.state.vy * cellSize});
    }
    ++stats.geometryRebuilds;
    stats.createMs += milliseconds(begin, Clock::now());
    for (const auto &c : r.state.cells)
      owners[c.gridIndex] = r.state.id;
  }
  void refresh(Record &r, Grid &g) {
    pull(r);
    const auto center = b2Body_GetWorldCenterOfMass(r.body);
    const float cosine = std::cos(r.state.angle), sine = std::sin(r.state.angle);
    double dx = 0, dy = 0, angular = 0;
    for (auto &c : r.state.cells) {
      const int index = c.gridIndex;
      const auto &p = g.particles[index];
      const bool changed = p.matId != c.particle.matId || p.anchored != c.particle.anchored;
      r.geometryDirty = r.geometryDirty || changed || invalidated.count(index) > 0 ||
                        p.volume != c.particle.volume;
      r.dirty = r.dirty || r.geometryDirty || p.damage != c.particle.damage;
      if (!changed && !r.state.anchored &&
          (p.velocityX != c.particle.velocityX || p.velocityY != c.particle.velocityY)) {
        const float mass = massOf(p);
        const float vx = (p.velocityX - c.particle.velocityX) * 60 * cellSize;
        const float vy = (p.velocityY - c.particle.velocityY) * 60 * cellSize;
        const float px = (r.state.x + c.localX * cosine - c.localY * sine) * cellSize - center.x;
        const float py = (r.state.y + c.localX * sine + c.localY * cosine) * cellSize - center.y;
        dx += mass * vx;
        dy += mass * vy;
        angular += mass * (px * vy - py * vx);
      }
      const auto edges = c.exposedEdges;
      c = capture(g, index, c.localX, c.localY);
      c.exposedEdges = edges;
    }
    if (!r.state.anchored && (dx != 0 || dy != 0 || angular != 0)) {
      const double mass = physicalMass(r.body), inertia = physicalInertia(r.body);
      const auto v = b2Body_GetLinearVelocity(r.body);
      b2Body_SetLinearVelocity(
          r.body, {v.x + static_cast<float>(dx / mass), v.y + static_cast<float>(dy / mass)});
      if (inertia > 0)
        b2Body_SetAngularVelocity(r.body, b2Body_GetAngularVelocity(r.body) +
                                              static_cast<float>(angular / inertia));
      pull(r);
    }
  }
  void split(Record &old, std::vector<Record> &replacement) {
    if (!old.geometryDirty) {
      bool mayBreak = false;
      for (const auto &cell : old.state.cells) {
        const auto &material = MaterialDB::getInstance().getMaterial(cell.particle.matId);
        const float strength =
            std::max(.24f, .32f + material.pressureResistance * .72f + material.cohesion * .58f) *
            MaterialCuring::strengthMultiplier(cell.particle, MaterialDB::getInstance());
        mayBreak |= cell.particle.damage >= .4f * strength;
      }
      if (!mayBreak || old.state.cells.size() == 1) {
        old.dirty = false;
        replacement.push_back(std::move(old));
        return;
      }
    }
    std::vector<CellState> cells;
    for (auto &cell : old.state.cells)
      if (cohesive(cell.particle.matId) && cell.particle.volume > 0)
        cells.push_back(cell);
    std::vector<unsigned char> seen(cells.size(), 0);
    std::map<std::pair<int, int>, std::size_t> lookup;
    for (std::size_t i = 0; i < cells.size(); ++i)
      lookup[{static_cast<int>(std::lround(cells[i].localX * 1024)),
              static_cast<int>(std::lround(cells[i].localY * 1024))}] = i;
    const auto oldCenter = b2Body_GetWorldCenterOfMass(old.body);
    bool first = true;
    if (cells.empty()) {
      for (const auto &cell : old.state.cells)
        owners[cell.gridIndex] = 0;
      b2DestroyBody(old.body);
      return;
    }
    for (std::size_t origin = 0; origin < cells.size(); ++origin) {
      if (seen[origin])
        continue;
      Record r;
      r.state.x = old.state.x;
      r.state.y = old.state.y;
      r.state.angle = old.state.angle;
      r.state.vx = old.state.vx;
      r.state.vy = old.state.vy;
      r.state.omega = old.state.omega;
      std::vector<std::size_t> queue{origin};
      seen[origin] = 1;
      r.state.anchored = false;
      for (std::size_t head = 0; head < queue.size(); ++head) {
        const auto i = queue[head];
        r.state.cells.push_back(cells[i]);
        r.state.anchored |= cells[i].particle.anchored;
        const int x = static_cast<int>(std::lround(cells[i].localX * 1024)),
                  y = static_cast<int>(std::lround(cells[i].localY * 1024));
        for (const auto &d :
             std::array<std::pair<int, int>, 4>{{{1024, 0}, {-1024, 0}, {0, 1024}, {0, -1024}}}) {
          const auto found = lookup.find({x + d.first, y + d.second});
          if (found != lookup.end() && !seen[found->second] &&
              bond(cells[i], cells[found->second])) {
            seen[found->second] = 1;
            queue.push_back(found->second);
          }
        }
      }
      if (first) {
        if (!old.geometryDirty && r.state.cells.size() == cells.size()) {
          old.dirty = false;
          replacement.push_back(std::move(old));
          return;
        }
        for (const auto &cell : old.state.cells)
          owners[cell.gridIndex] = 0;
        b2DestroyBody(old.body);
      }
      r.state.id = first ? old.state.id : nextId++;
      first = false;
      double mass = 0, cx = 0, cy = 0;
      for (const auto &c : r.state.cells) {
        const float m = massOf(c.particle);
        mass += m;
        cx += m * c.localX;
        cy += m * c.localY;
      }
      const float cosine = std::cos(r.state.angle), sine = std::sin(r.state.angle);
      const float px = (r.state.x + static_cast<float>(cx / mass) * cosine -
                        static_cast<float>(cy / mass) * sine) *
                       cellSize;
      const float py = (r.state.y + static_cast<float>(cx / mass) * sine +
                        static_cast<float>(cy / mass) * cosine) *
                       cellSize;
      r.state.vx += -r.state.omega * (py - oldCenter.y) / cellSize;
      r.state.vy += r.state.omega * (px - oldCenter.x) / cellSize;
      if (r.state.anchored)
        r.state.vx = r.state.vy = r.state.omega = 0;
      create(r);
      replacement.push_back(std::move(r));
      ++stats.fragmentsCreated;
    }
  }
  void discover(Grid &g) {
    std::vector<unsigned char> seen(g.particles.size(), 0);
    for (int origin = 0; origin < width * height; ++origin) {
      if (owners[origin] || seen[origin] || !g.particles[origin].matId ||
          !cohesive(g.particles[origin].matId) || g.particles[origin].volume <= 0)
        continue;
      const int originX = origin % width, originY = origin / width;
      std::vector<int> indices{origin};
      seen[origin] = 1;
      double regionMass = 0, offsetX = 0, offsetY = 0;
      bool mayBreak = false;
      for (std::size_t head = 0; head < indices.size(); ++head) {
        const int i = indices[head], x = i % width, y = i / width;
        const auto &p = g.particles[i];
        const double mass = massOf(p);
        regionMass += mass;
        offsetX += mass * (x - originX + p.subcellX);
        offsetY += mass * (y - originY + p.subcellY);
        mayBreak = mayBreak || p.damage >= .4f * materialStrength(p);
        for (const auto &d :
             std::array<std::pair<int, int>, 4>{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}}) {
          const int xx = x + d.first, yy = y + d.second;
          if (xx < 0 || yy < 0 || xx >= width || yy >= height)
            continue;
          const int target = yy * width + xx;
          if (!owners[target] && !seen[target] && cohesive(g.particles[target].matId) &&
              g.particles[target].volume > 0 && compatible(capture(g, i), capture(g, target))) {
            seen[target] = 1;
            indices.push_back(target);
          }
        }
      }
      offsetX /= regionMass;
      offsetY /= regionMass;
      auto local = [&](int i) {
        const auto &p = g.particles[i];
        return capture(g, i, static_cast<float>(i % width - originX + p.subcellX - offsetX),
                       static_cast<float>(i / width - originY + p.subcellY - offsetY));
      };
      auto createComponent = [&](const std::vector<int> &component) {
        Record r;
        r.state.id = nextId++;
        r.state.x = static_cast<float>(originX + offsetX);
        r.state.y = static_cast<float>(originY + offsetY);
        double mass = 0, cx = 0, cy = 0, mx = 0, my = 0;
        for (int i : component) {
          auto c = local(i);
          const double m = massOf(c.particle);
          mass += m;
          cx += m * c.localX;
          cy += m * c.localY;
          mx += m * c.particle.velocityX * 60;
          my += m * c.particle.velocityY * 60;
          r.state.anchored |= c.particle.anchored;
          r.state.cells.push_back(std::move(c));
          seen[i] = 2;
        }
        cx /= mass;
        cy /= mass;
        r.state.vx = static_cast<float>(mx / mass);
        r.state.vy = static_cast<float>(my / mass);
        double angular = 0, inertia = 0;
        for (const auto &c : r.state.cells) {
          const double m = massOf(c.particle), x = c.localX - cx, y = c.localY - cy;
          angular += m * (x * c.particle.velocityY * 60 - y * c.particle.velocityX * 60);
          inertia += m * (x * x + y * y + c.particle.volume / 6.);
        }
        if (inertia > 0)
          r.state.omega = static_cast<float>(angular / inertia);
        if (r.state.anchored)
          r.state.vx = r.state.vy = r.state.omega = 0;
        create(r);
        records.push_back(std::move(r));
      };
      if (!mayBreak || indices.size() == 1) {
        createComponent(indices);
        continue;
      }
      for (int first : indices) {
        if (seen[first] != 1)
          continue;
        std::vector<int> component{first};
        seen[first] = 2;
        for (std::size_t head = 0; head < component.size(); ++head) {
          const int i = component[head], x = i % width, y = i / width;
          for (const auto &d :
               std::array<std::pair<int, int>, 4>{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}}) {
            const int xx = x + d.first, yy = y + d.second;
            if (xx < 0 || yy < 0 || xx >= width || yy >= height)
              continue;
            const int target = yy * width + xx;
            if (seen[target] == 1 && bond(local(i), local(target))) {
              seen[target] = 2;
              component.push_back(target);
            }
          }
        }
        createComponent(component);
      }
    }
  }
  void terrain(Grid &g) {
    const int chunksX = (width + 31) / 32;
    for (std::size_t chunkIndex = 0; chunkIndex < chunks.size(); ++chunkIndex) {
      auto &chunk = chunks[chunkIndex];
      const int left = static_cast<int>(chunkIndex) % chunksX * 32;
      const int top = static_cast<int>(chunkIndex) / chunksX * 32;
      std::uint64_t hash = 1469598103934665603ull;
      for (int y = top; y < std::min(top + 32, height); ++y)
        for (int x = left; x < std::min(left + 32, width); ++x) {
          const int i = y * width + x;
          const auto &p = g.particles[i];
          bool solid = false;
          if (!owners[i] && p.matId) {
            const auto state = MaterialDB::getInstance().getMaterial(p.matId).state;
            solid = p.anchored || state == MatterState::Granular || state == MatterState::Solid;
          }
          hash ^= solid ? static_cast<unsigned>(p.matId) : 0;
          hash *= 1099511628211ull;
        }
      if (hash == chunk.hash)
        continue;
      if (B2_IS_NON_NULL(chunk.body))
        b2DestroyBody(chunk.body);
      chunk.body = b2_nullBodyId;
      chunk.hash = hash;
      chunk.shapes = 0;
      std::vector<CellState> cells;
      for (int y = top; y < std::min(top + 32, height); ++y)
        for (int x = left; x < std::min(left + 32, width); ++x) {
          const int i = y * width + x;
          const auto &p = g.particles[i];
          if (owners[i] || !p.matId)
            continue;
          const auto state = MaterialDB::getInstance().getMaterial(p.matId).state;
          if (!p.anchored && state != MatterState::Granular && state != MatterState::Solid)
            continue;
          CellState c;
          c.localX = static_cast<float>(x);
          c.localY = static_cast<float>(y);
          c.particle = p;
          cells.push_back(c);
        }
      if (cells.empty())
        continue;
      b2BodyDef def = b2DefaultBodyDef();
      chunk.body = b2CreateBody(world, &def);
      for (const auto &rect : rectangles(cells)) {
        b2ShapeDef shape = b2DefaultShapeDef();
        shape.material.friction = MaterialDB::getInstance().getMaterial(rect.material).friction;
        const auto polygon =
            b2MakeOffsetBox(rect.w * .5f * cellSize, rect.h * .5f * cellSize,
                            {rect.x * cellSize, rect.y * cellSize}, b2Rot_identity);
        b2CreatePolygonShape(chunk.body, &shape, &polygon);
        ++chunk.shapes;
      }
    }
  }
  void humanForces(Grid &grid, float dt, float) {
    humanWork.clear();
    motorBudgets.clear();
    for (std::size_t j = 0; j < connections.size(); ++j)
      if (connections[j].type == ConnectionType::Hinge && b2Joint_IsValid(joints[j]))
        b2RevoluteJoint_EnableMotor(joints[j], false);
    if (humanControls.empty())
      return;
    auto angle = [](b2BodyId body) {
      const auto r = b2Body_GetRotation(body);
      return std::atan2(r.s, r.c);
    };
    auto wrap = [](float value) { return std::remainder(value, 6.28318530718f); };
    for (const auto &control : humanControls) {
      HumanWork work;
      work.assemblyId = control.assemblyId;
      std::array<Record *, 13> parts{};
      double mass = 0, centerX = 0, velocityX = 0;
      for (auto &r : records) {
        if (r.state.cells.empty())
          continue;
        const auto &p = r.state.cells.front().particle;
        if (!p.tissue || p.assemblyId != control.assemblyId || p.partId < 1 || p.partId > 13)
          continue;
        auto *&selected = parts[p.partId - 1];
        if (!selected || r.state.cells.size() > selected->state.cells.size())
          selected = &r;
      }
      std::array<bool, 13> connected{};
      connected[1] = parts[1] != nullptr;
      for (int pass = 0; pass < 13; ++pass)
        for (std::size_t j = 0; j < connections.size(); ++j) {
          if (!b2Joint_IsValid(joints[j]))
            continue;
          int a = -1, b = -1;
          for (int p = 0; p < 13; ++p)
            if (parts[p]) {
              if (parts[p]->state.id == connections[j].bodyA)
                a = p;
              if (parts[p]->state.id == connections[j].bodyB)
                b = p;
            }
          if (a < 0 || b < 0 || control.strength[a] < .05f || control.strength[b] < .05f)
            continue;
          if (connected[a] || connected[b])
            connected[a] = connected[b] = true;
        }
      float supportMin = 1e9f, supportMax = -1e9f;
      int supportCells = 0;
      std::array<bool, 13> grounded{};
      for (int p = 0; p < 13; ++p)
        if (parts[p] && connected[p]) {
          const double m = physicalMass(parts[p]->body);
          const auto c = b2Body_GetWorldCenterOfMass(parts[p]->body),
                     v = b2Body_GetLinearVelocity(parts[p]->body);
          mass += m;
          centerX += m * c.x;
          velocityX += m * v.x;
          if (p < 11)
            continue;
          std::array<b2ContactData, 32> contacts;
          const int count = b2Body_GetContactData(parts[p]->body, contacts.data(),
                                                  static_cast<int>(contacts.size()));
          for (int contact = 0; contact < count; ++contact) {
            const auto &cdata = contacts[contact];
            const bool footA = B2_ID_EQUALS(b2Shape_GetBody(cdata.shapeIdA), parts[p]->body);
            const auto other = b2Shape_GetBody(footA ? cdata.shapeIdB : cdata.shapeIdA);
            const auto encoded = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(other));
            if (encoded > 0 && encoded <= records.size()) {
              const auto &owner = records[encoded - 1];
              if (B2_ID_EQUALS(owner.body, other) && !owner.state.cells.empty() &&
                  owner.state.cells.front().particle.assemblyId == control.assemblyId)
                continue;
            }
            const float downward = footA ? cdata.manifold.normal.y : -cdata.manifold.normal.y;
            if (downward < .5f)
              continue;
            for (int point = 0; point < cdata.manifold.pointCount; ++point) {
              const auto &cp = cdata.manifold.points[point];
              if (cp.separation > .02f)
                continue;
              grounded[p] = true;
              supportMin = std::min(supportMin, cp.point.x);
              supportMax = std::max(supportMax, cp.point.x);
              ++supportCells;
            }
          }
          for (const auto &cell : parts[p]->state.cells) {
            const int x = cell.gridIndex % grid.width, y = cell.gridIndex / grid.width;
            if (y + 1 >= grid.height)
              continue;
            const Particle *below = nullptr;
            for (int distance = 1; distance <= 2 && y + distance < grid.height; ++distance) {
              const auto &candidate = grid.particles[(y + distance) * grid.width + x];
              if (!candidate.matId || candidate.assemblyId == control.assemblyId)
                continue;
              const auto state = MaterialDB::getInstance().getMaterial(candidate.matId).state;
              if (state == MatterState::Solid || state == MatterState::Granular)
                below = &candidate;
              break;
            }
            if (!below)
              continue;
            grounded[p] = true;
            supportMin = std::min(supportMin, float(x) * cellSize);
            supportMax = std::max(supportMax, float(x) * cellSize);
            ++supportCells;
          }
        }
      work.supported = supportCells > 0 && mass > 0;
      auto &supportedFor = supportTime[control.assemblyId];
      supportedFor = work.supported ? std::min(.3f, supportedFor + dt) : 0;
      if (mass > 0) {
        centerX /= mass;
        velocityX /= mass;
      }
      const double budget = std::isfinite(control.energyJ) ? std::max(0., control.energyJ) : 0;
      const float vitality = std::clamp(control.vitality, 0.f, 1.f);
      const float cold = std::clamp(control.cold, 0.f, 1.f),
                  shock = std::clamp(control.shock, 0.f, 1.f);
      const float supportCenter = (supportMin + supportMax) * .5f;
      const float lean =
          work.supported
              ? std::clamp(float(-(centerX - supportCenter) * .7 - velocityX * .3), -.12f, .12f)
              : 0;
      if (work.supported)
        work.balance = std::clamp(1.f - float(std::abs(centerX - supportCenter) /
                                              std::max(.08f, (supportMax - supportMin) * .5f)),
                                  0.f, 1.f);
      for (std::size_t j = 0; j < connections.size(); ++j) {
        if (connections[j].type != ConnectionType::Hinge || !b2Joint_IsValid(joints[j]))
          continue;
        int pa = -1, pb = -1;
        for (int p = 0; p < 13; ++p)
          if (parts[p]) {
            if (parts[p]->state.id == connections[j].bodyA)
              pa = p;
            if (parts[p]->state.id == connections[j].bodyB)
              pb = p;
          }
        if (pa < 0 || pb < 0 || !connected[pa] || !connected[pb])
          continue;
        auto a = parts[pa]->body, b = parts[pb]->body;
        const double ia = physicalInertia(a), ib = physicalInertia(b);
        if (ia <= 0 || ib <= 0)
          continue;
        const float strength =
            std::clamp(std::min(control.strength[pa], control.strength[pb]), 0.f, 1.f);
        const double relative = b2Body_GetAngularVelocity(b) - b2Body_GetAngularVelocity(a);
        const bool ankle = pb >= 11 && grounded[pb];
        const float current = wrap(angle(b) - angle(a) - connections[j].referenceAngle);
        float target = 0;
        if (work.supported && pa == 1 && (pb == 3 || pb == 5))
          target = (pb == 3 ? -.06f : .06f) * std::sin(control.phase * 1.6f);
        if (ankle)
          target = wrap(angle(b) - lean - connections[j].referenceAngle);
        if (connections[j].limitEnabled)
          target = std::clamp(target, connections[j].lowerAngle, connections[j].upperAngle);
        const double error = wrap(target - current);
        if (!work.supported || strength * vitality <= 0 || budget <= 0)
          continue;
        const double active = strength * vitality * (1 - .9 * shock) * (1 - .85 * cold) *
                              std::clamp((supportedFor - .05f) / .25f, 0.f, 1.f);
        const double remaining = std::max(0., budget - work.positiveWorkJ);
        double speed = error * 8 - relative * .3;
        if (ankle)
          speed = b2Body_GetAngularVelocity(b) + error * 8;
        speed = std::clamp(speed, -12., 12.);
        if (std::abs(speed) < .01)
          speed = 0;
        double torque = connections[j].maxTorque * .3 * active;
        const double travel = std::abs(speed) * dt;
        if (travel > 0)
          torque = std::min(torque, remaining / travel);
        if (torque <= 0)
          continue;

        const double reserve = torque * travel;
        b2RevoluteJoint_EnableMotor(joints[j], true);
        b2RevoluteJoint_SetMotorSpeed(joints[j], static_cast<float>(speed));
        b2RevoluteJoint_SetMaxMotorTorque(joints[j], static_cast<float>(torque * boxMassScale));
        motorBudgets.push_back(
            {joints[j], reserve, b2RevoluteJoint_GetAngle(joints[j]), humanWork.size()});
        work.positiveWorkJ += reserve;
      }
      humanWork.push_back(work);
    }
  }
  void finishHumanWork() {
    for (const auto &motor : motorBudgets) {
      if (!b2Joint_IsValid(motor.joint) || motor.work >= humanWork.size())
        continue;
      const double after = b2RevoluteJoint_GetAngle(motor.joint);
      const double torque = b2RevoluteJoint_GetMotorTorque(motor.joint) / boxMassScale;
      const double work = torque * std::remainder(after - motor.angle, 6.28318530718);
      auto &total = humanWork[motor.work];
      total.motorWorkEstimateJ += work;
      total.motorBoundErrorEstimateJ += std::max(0., work - motor.reserve);
      total.dissipatedJ +=
          motor.reserve - std::clamp(work, 0., motor.reserve) + std::max(0., -work);
    }
  }
  void manipulationForces(Grid &g, float dt) {
    bool foundDrag = false;
    for (auto &record : records) {
      if (record.state.anchored)
        continue;
      if (record.state.id == draggedId && record.state.cells.size() == draggedCells) {
        foundDrag = true;
        const auto point = b2Body_GetWorldPoint(record.body, grabLocal);
        const auto velocity = b2Body_GetWorldPointVelocity(record.body, point);
        const float mass = b2Body_GetMass(record.body), omega = 31.4159265f;
        const float stiffness = mass * omega * omega, damping = 2 * mass * omega;
        const float denominator = 1 + dt * damping / mass + dt * dt * stiffness / mass;
        b2Vec2 force{
            (stiffness * (dragTarget.x - point.x) - (damping + dt * stiffness) * velocity.x) /
                denominator,
            (stiffness * (dragTarget.y - point.y) - (damping + dt * stiffness) * velocity.y) /
                denominator};
        const float length = std::hypot(force.x, force.y);
        const float limit = static_cast<float>(dragForce * boxMassScale);
        if (length > limit) {
          force.x *= limit / length;
          force.y *= limit / length;
        }
        b2Body_ApplyForce(record.body, force, point, true);
      }
      if (record.state.id == aimedId) {
        const auto rotation = b2Body_GetRotation(record.body);
        const float angle = std::atan2(rotation.s, rotation.c);
        const double error = std::remainder(double(aimAngle - angle), 6.283185307179586);
        const double inertia = physicalInertia(record.body),
                     omega = b2Body_GetAngularVelocity(record.body);
        if (inertia > 0) {
          constexpr double frequency = 25.1327412287;
          const double stiffness = inertia * frequency * frequency,
                       damping = 2 * inertia * frequency;
          const double torque = (stiffness * error - (damping + dt * stiffness) * omega) /
                                (1 + dt * damping / inertia + dt * dt * stiffness / inertia);
          b2Body_ApplyTorque(
              record.body,
              static_cast<float>(std::clamp(torque, -double(aimTorque), double(aimTorque)) *
                                 boxMassScale),
              true);
        }
      }
      if (!g.windField && (!std::isfinite(g.windSpeed) || g.windSpeed == 0))
        continue;
      const float c = std::cos(record.state.angle), s = std::sin(record.state.angle);
      for (const auto &cell : record.state.cells) {
        if (!cell.exposedEdges)
          continue;
        const float px = record.state.x + c * cell.localX - s * cell.localY;
        const float py = record.state.y + s * cell.localX + c * cell.localY;
        const float side = std::sqrt(std::max(0.f, cell.particle.volume));
        for (int face = 0; face < 4; ++face) {
          if (!(cell.exposedEdges & (1 << face)))
            continue;
          const float lx = face == 0   ? -1.f
                           : face == 1 ? 1.f
                                       : 0.f,
                      ly = face == 2   ? -1.f
                           : face == 3 ? 1.f
                                       : 0.f;
          const float nx = c * lx - s * ly, ny = s * lx + c * ly;
          const int x = static_cast<int>(std::round(px + nx)),
                    y = static_cast<int>(std::round(py + ny));
          if (x < 0 || y < 0 || x >= width || y >= height)
            continue;
          const auto &p = g.particles[y * width + x];
          if (p.matId) {
            const auto state = MaterialDB::getInstance().getMaterial(p.matId).state;
            if (state != MatterState::Gas && state != MatterState::Plasma)
              continue;
          }
          const b2Vec2 point{(px + nx * .5f * side) * cellSize, (py + ny * .5f * side) * cellSize};
          const auto velocity = b2Body_GetWorldPointVelocity(record.body, point);
          const auto wind = g.windField ? g.windField->sample(px + nx, py + ny)
                                        : WindField::Velocity{g.windSpeed, 0};
          const float closing = (velocity.x - wind.x) * nx + (velocity.y - wind.y) * ny;
          if (closing <= 0)
            continue;
          const float pressure = .5f * 1.225f * 1.2f * closing * closing;
          const auto center = b2Body_GetWorldCenterOfMass(record.body);
          const double mass = physicalMass(record.body), inertia = physicalInertia(record.body);
          const double lever = (point.x - center.x) * ny - (point.y - center.y) * nx;
          const double inverse = 1 / mass + (inertia > 0 ? lever * lever / inertia : 0);
          const double impulse =
              std::min(static_cast<double>(pressure) * cellSize * side * dt, closing / inverse);
          b2Body_ApplyLinearImpulse(record.body,
                                    {-static_cast<float>(impulse * nx * boxMassScale),
                                     -static_cast<float>(impulse * ny * boxMassScale)},
                                    point, true);
        }
      }
    }
    if (!foundDrag)
      draggedId = 0;
  }
  void impactDamage(Grid &g) {
    const auto events = b2World_GetContactEvents(world);
    if (!events.hitCount)
      return;
    impacts.assign(records.size(), Impact{});
    for (int i = 0; i < events.hitCount; ++i) {
      const auto &event = events.hitEvents[i];
      if (!std::isfinite(event.approachSpeed) || event.approachSpeed < 1)
        continue;
      const auto a = b2Shape_GetBody(event.shapeIdA), b = b2Shape_GetBody(event.shapeIdB);
      const auto ca = b2Body_GetWorldCenterOfMass(a), cb = b2Body_GetWorldCenterOfMass(b);
      const double ma = physicalMass(a), mb = physicalMass(b);
      const double ia = physicalInertia(a), ib = physicalInertia(b);
      const float ra =
          (event.point.x - ca.x) * event.normal.y - (event.point.y - ca.y) * event.normal.x;
      const float rb =
          (event.point.x - cb.x) * event.normal.y - (event.point.y - cb.y) * event.normal.x;
      const double inverse = (ma > 0 ? 1 / ma : 0) + (mb > 0 ? 1 / mb : 0) +
                             (ia > 0 ? ra * ra / ia : 0) + (ib > 0 ? rb * rb / ib : 0);
      if (inverse <= 0)
        continue;
      const float energy = .5f * event.approachSpeed * event.approachSpeed / inverse;
      for (auto body : {a, b}) {
        const auto encoded = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(body));
        if (encoded == 0 || encoded > records.size())
          continue;
        const auto index = encoded - 1;
        const auto &record = records[index];
        if (record.state.anchored || !B2_ID_EQUALS(record.body, body))
          continue;
        const float share = energy * (ma > 0 && mb > 0 ? .5f : 1.f);
        if (share > impacts[index].energy)
          impacts[index] = {share, event.approachSpeed, event.point};
      }
    }
    for (std::size_t i = 0; i < records.size(); ++i) {
      const auto &impact = impacts[i];
      if (impact.energy <= 0)
        continue;
      auto &record = records[i];
      const auto point = b2Body_GetLocalPoint(record.body, impact.point);
      int impactMaterial = 0;
      float closest = std::numeric_limits<float>::max();
      for (const auto &cell : record.state.cells) {
        const float distance =
            std::hypot(cell.localX - point.x / cellSize, cell.localY - point.y / cellSize);
        if (distance < closest) {
          closest = distance;
          impactMaterial = cell.particle.matId;
        }
      }
      emit(PhysicalEvent::Kind::Impact, impactMaterial, impact.point.x / cellSize,
           impact.point.y / cellSize, impact.energy, impact.speed);
      const float radius = std::clamp(2.f + impact.speed * .2f, 2.f, 8.f);
      double weightedMass = 0;
      auto weight = [&](const CellState &cell) {
        return std::max(0.f, 1 - std::hypot(cell.localX - point.x / cellSize,
                                            cell.localY - point.y / cellSize) /
                                     radius);
      };
      for (const auto &cell : record.state.cells)
        weightedMass += massOf(cell.particle) * weight(cell);
      if (weightedMass <= 0)
        continue;
      for (auto &cell : record.state.cells) {
        const float influence = weight(cell);
        if (influence <= 0)
          continue;
        const auto &m = MaterialDB::getInstance().getMaterial(cell.particle.matId);
        const float toughness = MaterialImpact::finiteRange(
            m.impactToughness, MaterialImpact::defaultToughness(m), 1, 1e7f);
        const float yieldSpeed = MaterialImpact::finiteRange(
            m.impactYieldSpeed, MaterialImpact::defaultYieldSpeed(m), 0, 1000);
        const float inelastic =
            std::max(0.f, 1 - yieldSpeed * yieldSpeed / (impact.speed * impact.speed));
        const float strength =
            std::max(.24f, .32f + m.pressureResistance * .72f + m.cohesion * .58f);
        const float damage =
            static_cast<float>(impact.energy / weightedMass) * inelastic * influence / toughness *
            strength /
            std::max(.01f,
                     MaterialCuring::strengthMultiplier(cell.particle, MaterialDB::getInstance()));
        if (damage <= 0)
          continue;
        cell.particle.damage = std::min(8.f, cell.particle.damage + damage);
        g.particles[cell.gridIndex].damage = cell.particle.damage;
        record.dirty = true;
      }
    }
  }
  void fluidForces(Grid &g, float dt) {
    const bool hasPressure = g.liquidPressure && g.liquidPressure->size() == g.particles.size();
    const auto &db = MaterialDB::getInstance();
    const AqueousMixture aqueous(db);
    const LiquidMixture mixture(db);
    std::array<float, 256> viscosities{};
    for (int id = 1; id < 256; ++id) {
      const auto &m = db.getMaterial(id);
      if (m.state == MatterState::Liquid)
        viscosities[id] = 1e-6f * std::pow(10.f, 6 * std::clamp(m.viscosity, 0.f, 1.f));
    }
    std::vector<int> wet;
    for (auto &record : records) {
      if (record.state.anchored)
        continue;
      wet.clear();
      const auto center = b2Body_GetWorldCenterOfMass(record.body);
      const double bodyMass = physicalMass(record.body), bodyInertia = physicalInertia(record.body);
      const float c = std::cos(record.state.angle), s = std::sin(record.state.angle);
      double forceX = 0, forceY = 0, torque = 0;
      float splashEnergy = 0, splashSpeed = 0, splashX = 0, splashY = 0;
      int splashMaterial = 0;
      for (const auto &cell : record.state.cells) {
        if (!cell.exposedEdges)
          continue;
        const float px = record.state.x + c * cell.localX - s * cell.localY;
        const float py = record.state.y + s * cell.localX + c * cell.localY;
        const float side = std::sqrt(std::max(0.f, cell.particle.volume));
        for (int face = 0; face < 4; ++face) {
          if (!(cell.exposedEdges & (1 << face)))
            continue;
          const float lx = face == 0 ? -1.f : face == 1 ? 1.f : 0.f;
          const float ly = face == 2 ? -1.f : face == 3 ? 1.f : 0.f;
          const float nx = c * lx - s * ly, ny = s * lx + c * ly;
          const int x = static_cast<int>(std::round(px + nx)),
                    y = static_cast<int>(std::round(py + ny));
          if (x < 0 || y < 0 || x >= width || y >= height)
            continue;
          const int index = y * width + x;
          auto &fluid = g.particles[index];
          const auto &material = db.getMaterial(fluid.matId);
          if (material.state != MatterState::Liquid || fluid.anchored || fluid.volume <= 0)
            continue;
          const b2Vec2 contact{(px + .5f * side * nx) * cellSize,
                               (py + .5f * side * ny) * cellSize};
          const auto velocity = b2Body_GetWorldPointVelocity(record.body, contact);
          const double closing = (velocity.x - fluid.velocityX * cellSize * 60) * nx +
                                 (velocity.y - fluid.velocityY * cellSize * 60) * ny;
          const double fluidDensity = mixture.mixed(fluid) ? mixture.density(fluid)
                                      : aqueous.contains(fluid.matId)
                                          ? aqueous.density(fluid)
                                          : std::max(.05f, material.density) * 1000.;
          const double fluidMass = fluidDensity * cellSize * cellSize * fluid.volume;
          if (closing > 0 && bodyMass > 0 && fluidMass > 0) {
            const double lever = (contact.x - center.x) * ny - (contact.y - center.y) * nx;
            const double inverseMass =
                1 / bodyMass + 1 / fluidMass + (bodyInertia > 0 ? lever * lever / bodyInertia : 0);
            const double impulse = closing / inverseMass;
            const float energy = static_cast<float>(.5 * impulse * closing);
            if (energy > splashEnergy && fluid.volume >= .03f) {
              splashEnergy = energy;
              splashSpeed = static_cast<float>(closing);
              splashX = contact.x / cellSize;
              splashY = contact.y / cellSize;
              splashMaterial = fluid.matId;
            }
            b2Body_ApplyLinearImpulse(record.body,
                                      {-static_cast<float>(impulse * nx * boxMassScale),
                                       -static_cast<float>(impulse * ny * boxMassScale)},
                                      contact, true);
            fluid.velocityX += static_cast<float>(impulse * nx / fluidMass / cellSize / 60);
            fluid.velocityY += static_cast<float>(impulse * ny / fluidMass / cellSize / 60);
          }
          const auto dampedVelocity = b2Body_GetWorldPointVelocity(record.body, contact);
          const float tx = -ny, ty = nx;
          const double slip = (dampedVelocity.x - fluid.velocityX * cellSize * 60) * tx +
                              (dampedVelocity.y - fluid.velocityY * cellSize * 60) * ty;
          if (slip != 0 && bodyMass > 0 && fluidMass > 0) {
            const double lever = (contact.x - center.x) * ty - (contact.y - center.y) * tx;
            const double inverseMass =
                1 / bodyMass + 1 / fluidMass + (bodyInertia > 0 ? lever * lever / bodyInertia : 0);
            const double viscosity =
                mixture.mixed(fluid) ? mixture.viscosity(fluid)
                : aqueous.contains(fluid.matId)
                    ? viscosities[aqueous.water] +
                          aqueous.fraction(fluid) *
                              (viscosities[aqueous.brine] - viscosities[aqueous.water])
                    : viscosities[fluid.matId];
            const double area = cellSize * side * fluid.volume;
            const double drag = fluidDensity * area *
                                (.06 * std::abs(slip) + viscosity / cellSize) * std::abs(slip) * dt;
            const double impulse =
                std::copysign(std::min(drag, std::abs(slip) / inverseMass), slip);
            b2Body_ApplyLinearImpulse(record.body,
                                      {-static_cast<float>(impulse * tx * boxMassScale),
                                       -static_cast<float>(impulse * ty * boxMassScale)},
                                      contact, true);
            fluid.velocityX += static_cast<float>(impulse * tx / fluidMass / cellSize / 60);
            fluid.velocityY += static_cast<float>(impulse * ty / fluidMass / cellSize / 60);
          }
          if (!hasPressure || fluid.volume < .5f)
            continue;
          wet.push_back(index);
          const double pressure = std::max(0.f, (*g.liquidPressure)[index]);

          const double force = pressure * cellSize * cell.particle.volume;
          if (!std::isfinite(force) || force <= 0)
            continue;
          const double fx = -force * nx, fy = -force * ny;
          const double rx = contact.x - center.x;
          const double ry = contact.y - center.y;
          forceX += fx;
          forceY += fy;
          torque += rx * fy - ry * fx;
        }
      }
      emit(PhysicalEvent::Kind::Splash, splashMaterial, splashX, splashY, splashEnergy,
           splashSpeed);
      if (wet.empty() || (forceX == 0 && forceY == 0 && torque == 0))
        continue;
      b2Body_ApplyForceToCenter(
          record.body,
          {static_cast<float>(forceX * boxMassScale), static_cast<float>(forceY * boxMassScale)},
          true);
      b2Body_ApplyTorque(record.body, static_cast<float>(torque * boxMassScale), true);

      if (g.pressureProjected)
        continue;
      std::sort(wet.begin(), wet.end());
      wet.erase(std::unique(wet.begin(), wet.end()), wet.end());
      auto fluidMass = [&](int index) {
        const auto &fluid = g.particles[index];
        const double density = mixture.mixed(fluid) ? mixture.density(fluid)
                               : aqueous.contains(fluid.matId)
                                   ? aqueous.density(fluid)
                                   : std::max(.05f, db.getMaterial(fluid.matId).density) * 1000.;
        return density * cellSize * cellSize * fluid.volume;
      };
      double mass = 0, mx = 0, my = 0;
      for (int index : wet) {
        const double m = fluidMass(index);
        mass += m;
        mx += m * (index % width) * cellSize;
        my += m * (index / width) * cellSize;
      }
      if (mass <= 0)
        continue;
      mx /= mass;
      my /= mass;
      double inertia = 0;
      for (int index : wet) {
        const double rx = (index % width) * cellSize - mx, ry = (index / width) * cellSize - my;
        inertia += fluidMass(index) * (rx * rx + ry * ry);
      }
      const double dvx = -forceX * dt / mass, dvy = -forceY * dt / mass;
      const double spin =
          inertia > 0
              ? (-torque * dt + (mx - center.x) * forceY * dt - (my - center.y) * forceX * dt) /
                    inertia
              : 0;

      for (int index : wet) {
        auto &fluid = g.particles[index];
        const double rx = (index % width) * cellSize - mx, ry = (index / width) * cellSize - my;
        fluid.velocityX += static_cast<float>((dvx - spin * ry) / cellSize / 60);
        fluid.velocityY += static_cast<float>((dvy + spin * rx) / cellSize / 60);
      }
    }
  }
  bool raster(Grid &g) {
    blockedRecords.clear();
    blockedByRaster = false;
    bool unchangedSlots = true;
    std::vector<bool> stationary(records.size(), true);
    std::vector<bool> sleepingUnchanged(records.size(), false);
    for (std::size_t r = 0; r < records.size(); ++r) {
      auto &record = records[r];
      const float oldX = record.state.x, oldY = record.state.y, oldAngle = record.state.angle;
      const bool wasStill = record.state.vx == 0 && record.state.vy == 0 && record.state.omega == 0;
      pull(record);
      sleepingUnchanged[r] = !b2Body_IsAwake(record.body) && wasStill && record.state.x == oldX &&
                             record.state.y == oldY && record.state.angle == oldAngle &&
                             record.state.vx == 0 && record.state.vy == 0 &&
                             record.state.omega == 0;
      if (sleepingUnchanged[r])
        continue;
      if (record.state.anchored || pressureHeld.count(record.state.id))
        continue;
      const float c = std::cos(record.state.angle), s = std::sin(record.state.angle);
      for (const auto &cell : record.state.cells) {
        const float x = record.state.x + c * cell.localX - s * cell.localY;
        const float y = record.state.y + s * cell.localX + c * cell.localY;
        const bool samePosition =
            std::abs(x - cell.gridIndex % width - cell.particle.subcellX) < 1e-6f &&
            std::abs(y - cell.gridIndex / width - cell.particle.subcellY) < 1e-6f;
        if (!samePosition && (static_cast<int>(std::round(x)) != cell.gridIndex % width ||
                              static_cast<int>(std::round(y)) != cell.gridIndex / width)) {
          stationary[r] = false;
          unchangedSlots = false;
          break;
        }
      }
    }
    const auto publishStationary = [&]() {
      for (std::size_t r = 0; r < records.size(); ++r) {
        if (!stationary[r] || sleepingUnchanged[r])
          continue;
        auto &record = records[r];
        const float c = std::cos(record.state.angle), s = std::sin(record.state.angle);
        const auto center = b2Body_GetWorldCenterOfMass(record.body);
        for (auto &cell : record.state.cells) {
          const float x = record.state.x + c * cell.localX - s * cell.localY;
          const float y = record.state.y + s * cell.localX + c * cell.localY;
          cell.particle.velocityX =
              (record.state.vx - record.state.omega * (y - center.y / cellSize)) / 60;
          cell.particle.velocityY =
              (record.state.vy + record.state.omega * (x - center.x / cellSize)) / 60;
          cell.particle.subcellX = x - cell.gridIndex % width;
          cell.particle.subcellY = y - cell.gridIndex / width;
          cell.particle.updated_this_frame = true;
          write(g, cell.gridIndex, cell);
        }
      }
    };
    if (unchangedSlots) {
      publishStationary();
      return true;
    }
    const auto matchingBegin = Clock::now();
    std::vector<int> owner(g.particles.size(), -1);
    for (std::size_t r = 0; r < records.size(); ++r)
      if (stationary[r])
        for (const auto &cell : records[r].state.cells)
          owner[cell.gridIndex] = -2;
    struct Target {
      std::size_t record, cell;
      float x, y;
      std::array<int, 25> candidates{};
      std::size_t count = 0;
    };
    std::vector<Target> targets;
    std::size_t targetCount = 0;
    for (std::size_t r = 0; r < records.size(); ++r)
      if (!stationary[r])
        targetCount += records[r].state.cells.size();
    targets.reserve(targetCount);
    for (std::size_t r = 0; r < records.size(); ++r) {
      if (stationary[r])
        continue;
      const auto &state = records[r].state;
      const float c = std::cos(state.angle), s = std::sin(state.angle);
      for (std::size_t j = 0; j < state.cells.size(); ++j) {
        const auto &cell = state.cells[j];
        Target target{r,
                      j,
                      state.x + c * cell.localX - s * cell.localY,
                      state.y + s * cell.localX + c * cell.localY,
                      {}};
        const int x = static_cast<int>(std::round(target.x)),
                  y = static_cast<int>(std::round(target.y));
        std::array<std::pair<float, int>, 25> candidates;
        std::size_t count = 0;
        const bool fixedRaster = state.anchored || pressureHeld.count(state.id);
        if (fixedRaster)
          target.candidates[target.count++] = cell.gridIndex;
        for (int yy = y - 2; yy <= y + 2 && !fixedRaster; ++yy)
          for (int xx = x - 2; xx <= x + 2; ++xx) {
            if (xx < 0 || yy < 0 || xx >= width || yy >= height)
              continue;
            const int index = yy * width + xx;
            const auto &p = g.particles[index];
            if (owner[index] == -2)
              continue;
            const auto material = MaterialDB::getInstance().getMaterial(p.matId).state;
            if (!owners[index] && p.matId &&
                (p.anchored || material == MatterState::Solid || material == MatterState::Granular))
              continue;
            candidates[count++] = {
                (xx - target.x) * (xx - target.x) + (yy - target.y) * (yy - target.y), index};
          }
        std::sort(candidates.begin(), candidates.begin() + count);
        for (std::size_t candidate = 0; candidate < count; ++candidate)
          target.candidates[target.count++] = candidates[candidate].second;
        targets.push_back(std::move(target));
      }
    }
    const auto assigned = matchGridSlots(targets, owner, stats.matchingVisits);
    std::vector<unsigned char> constrainedRecord(records.size(), 0);
    for (std::size_t cell = 0; cell < targets.size(); ++cell)
      if (assigned[cell] < 0) {
        const auto record = targets[cell].record;
        if (!constrainedRecord[record]) {
          constrainedRecord[record] = 1;
          blockedRecords.push_back(record);
        }
        blockedByRaster = true;
      }
    if (!blockedRecords.empty()) {
      stats.matchingMs += milliseconds(matchingBegin, Clock::now());
      error = "Rigid body raster has insufficient local capacity";
      return false;
    }
    const auto matched = Clock::now();
    stats.matchingMs += milliseconds(matchingBegin, matched);
    std::unordered_set<int> vacated;
    for (std::size_t r = 0; r < records.size(); ++r)
      if (!stationary[r])
        for (const auto &cell : records[r].state.cells)
          if (owner[cell.gridIndex] == -1)
            vacated.insert(cell.gridIndex);
    std::map<int, std::set<int>> vacantRows;
    for (int index : vacated)
      vacantRows[index / width].insert(index % width);
    const auto eraseVacant = [&](int index) {
      if (!vacated.erase(index))
        return false;
      auto row = vacantRows.find(index / width);
      row->second.erase(index % width);
      if (row->second.empty())
        vacantRows.erase(row);
      return true;
    };
    const auto nearestVacant = [&](int target) {
      const int x = target % width, y = target / width;
      int distance = std::numeric_limits<int>::max(), destination = -1;
      auto above = vacantRows.lower_bound(y), below = above;
      bool hasBelow = below != vacantRows.begin();
      if (hasBelow)
        --below;
      while (above != vacantRows.end() || hasBelow) {
        const bool takeBelow =
            hasBelow && (above == vacantRows.end() || y - below->first <= above->first - y);
        const auto row = takeBelow ? below : above;
        const int dy = row->first - y;
        if (dy * dy > distance)
          break;
        const auto column = row->second.lower_bound(x);
        const auto test = [&](int cx) {
          const int d = (cx - x) * (cx - x) + dy * dy, index = row->first * width + cx;
          if (d < distance || (d == distance && (destination < 0 || index < destination))) {
            distance = d;
            destination = index;
          }
        };
        if (column != row->second.end())
          test(*column);
        if (column != row->second.begin())
          test(*std::prev(column));
        if (takeBelow) {
          if (below == vacantRows.begin())
            hasBelow = false;
          else
            --below;
        } else
          ++above;
      }
      return destination;
    };
    std::unordered_map<int, CellState> staged;
    std::unordered_set<int> claimed;
    std::vector<unsigned> searchSeen(g.particles.size(), 0);
    unsigned epoch = 0;
    std::vector<int> searchParent(g.particles.size());
    std::vector<int> entered;
    for (int target : assigned)
      if (!owners[target])
        entered.push_back(target);
    std::unordered_map<int, std::size_t> entryIndex;
    for (std::size_t i = 0; i < entered.size(); ++i)
      entryIndex.emplace(entered[i], i);
    std::vector<unsigned> depth(entered.size(), std::numeric_limits<unsigned>::max());
    std::vector<std::size_t> layers;
    const auto neighbors = [&](int index, auto &&visit) {
      const int x = index % width, y = index / width;
      if (x > 0)
        visit(index - 1);
      if (x + 1 < width)
        visit(index + 1);
      if (y > 0)
        visit(index - width);
      if (y + 1 < height)
        visit(index + width);
    };
    for (std::size_t i = 0; i < entered.size(); ++i) {
      const int index = entered[i];
      const auto id = records[targets[owner[index]].record].state.id;
      neighbors(index, [&](int next) {
        if (owners[next] == id)
          depth[i] = 1;
      });
      if (depth[i] == 1)
        layers.push_back(i);
    }
    for (std::size_t head = 0; head < layers.size(); ++head) {
      const auto i = layers[head];
      const auto record = targets[owner[entered[i]]].record;
      neighbors(entered[i], [&](int next) {
        const auto found = entryIndex.find(next);
        if (found == entryIndex.end())
          return;
        const auto j = found->second;
        if (depth[j] != std::numeric_limits<unsigned>::max() ||
            targets[owner[next]].record != record)
          return;
        depth[j] = depth[i] + 1;
        layers.push_back(j);
      });
    }
    std::stable_sort(entered.begin(), entered.end(), [&](int a, int b) {
      const bool emptyA = g.particles[a].matId == 0, emptyB = g.particles[b].matId == 0;
      if (emptyA != emptyB)
        return emptyA < emptyB;
      return depth[entryIndex.at(a)] < depth[entryIndex.at(b)];
    });
    const auto view = [&](int index) {
      const auto found = staged.find(index);
      if (found != staged.end())
        return found->second;
      if (vacated.count(index))
        return CellState{};
      return capture(g, index);
    };
    std::vector<int> pending;
    for (int target : entered) {
      if (vacated.empty()) {
        error = "Rigid body transfer has inconsistent cardinality";
        return false;
      }
      const auto payload = view(target);
      if (!payload.particle.matId) {
        const int destination = nearestVacant(target);
        staged[destination] = payload;
        eraseVacant(destination);
        claimed.insert(target);
        continue;
      }
      ++epoch;
      pending.clear();
      pending.push_back(target);
      searchSeen[target] = epoch;
      int destination = -1;
      for (std::size_t head = 0; head < pending.size() && destination < 0; ++head) {
        const int index = pending[head];
        if (index != target &&
            (vacated.count(index) || (owner[index] < 0 && !view(index).particle.matId))) {
          destination = index;
          break;
        }
        neighbors(index, [&](int next) {
          if (searchSeen[next] == epoch || claimed.count(next) || owner[next] == -2)
            return;
          if (owner[next] >= 0 && !entryIndex.count(next))
            return;
          const auto cell = view(next);
          const auto &material = MaterialDB::getInstance().getMaterial(cell.particle.matId);
          if (cell.particle.matId &&
              (cell.particle.anchored || material.state == MatterState::Solid ||
               material.state == MatterState::Granular))
            return;
          searchSeen[next] = epoch;
          searchParent[next] = index;
          pending.push_back(next);
        });
      }
      if (destination < 0) {
        blockedRecords.push_back(targets[owner[target]].record);
        continue;
      }
      const auto empty = view(destination);
      if (!eraseVacant(destination)) {
        const int emptySlot =
            vacantRows.begin()->first * width + *vacantRows.begin()->second.begin();
        staged[emptySlot] = empty;
        eraseVacant(emptySlot);
      }

      for (int cursor = destination; cursor != target; cursor = searchParent[cursor])
        staged[cursor] = view(searchParent[cursor]);
      staged[target] = CellState{};
      claimed.insert(target);
    }
    if (!blockedRecords.empty()) {
      error = "Rigid body displacement has no connected free capacity";
      return false;
    }
    for (std::size_t r = 0; r < records.size(); ++r)
      if (!stationary[r])
        for (const auto &cell : records[r].state.cells)
          owners[cell.gridIndex] = 0;
    for (const auto &entry : staged)
      write(g, entry.first, entry.second);
    for (std::size_t i = 0; i < targets.size(); ++i) {
      const auto &target = targets[i];
      auto &r = records[target.record];
      auto &cell = r.state.cells[target.cell];
      cell.gridIndex = assigned[i];
      const auto velocity =
          b2Body_GetWorldPointVelocity(r.body, {target.x * cellSize, target.y * cellSize});
      cell.particle.velocityX = velocity.x / cellSize / 60;
      cell.particle.velocityY = velocity.y / cellSize / 60;
      cell.particle.subcellX = target.x - assigned[i] % width;
      cell.particle.subcellY = target.y - assigned[i] / width;
      cell.particle.updated_this_frame = true;
      owners[assigned[i]] = r.state.id;
      write(g, assigned[i], cell);
    }
    publishStationary();
    stats.displacementMs += milliseconds(matched, Clock::now());
    return true;
  }
};

RigidBodySystem::RigidBodySystem() : impl(std::make_unique<Impl>()) {}
RigidBodySystem::~RigidBodySystem() = default;
RigidBodySystem::RigidBodySystem(RigidBodySystem &&) noexcept = default;
RigidBodySystem &RigidBodySystem::operator=(RigidBodySystem &&) noexcept = default;
void RigidBodySystem::reset() { impl = std::make_unique<Impl>(); }
void RigidBodySystem::invalidate(int index) { impl->invalidated.insert(index); }
bool RigidBodySystem::owns(int index) const {
  return index >= 0 && index < static_cast<int>(impl->owners.size()) && impl->owners[index] != 0;
}
const RigidBodySystem::BodyState *RigidBodySystem::bodyAt(int index) const {
  if (!owns(index))
    return nullptr;
  const auto id = impl->owners[index];
  for (const auto &record : impl->records)
    if (record.state.id == id)
      return &record.state;
  return nullptr;
}
bool RigidBodySystem::isCohesiveMaterial(int materialId) { return cohesive(materialId); }
bool RigidBodySystem::beginDrag(Grid &grid, float x, float y, float maxForce) {
  endDrag();
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(maxForce) || maxForce <= 0)
    return false;
  synchronize(grid);
  const int xx = static_cast<int>(std::round(x)), yy = static_cast<int>(std::round(y));
  if (xx < 0 || yy < 0 || xx >= grid.width || yy >= grid.height)
    return false;
  const auto id = impl->owners[yy * grid.width + xx];
  for (const auto &record : impl->records)
    if (record.state.id == id && !record.state.anchored) {
      impl->draggedId = id;
      impl->draggedCells = record.state.cells.size();
      impl->grabLocal = b2Body_GetLocalPoint(record.body, {x * cellSize, y * cellSize});
      dragTo(x, y, maxForce);
      return true;
    }
  return false;
}
void RigidBodySystem::dragTo(float x, float y, float maxForce) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(maxForce) || maxForce <= 0) {
    endDrag();
    return;
  }
  impl->dragTarget = {std::clamp(x, 0.f, float(std::max(0, impl->width - 1))) * cellSize,
                      std::clamp(y, 0.f, float(std::max(0, impl->height - 1))) * cellSize};
  impl->dragForce = std::min(maxForce, 1e8f);
}
void RigidBodySystem::endDrag() {
  impl->draggedId = 0;
  endAim();
}
bool RigidBodySystem::isDragging() const { return impl->draggedId != 0; }
bool RigidBodySystem::connect(Grid &grid, ConnectionType type, float ax, float ay, float bx,
                              float by, float maxForce, float stiffness, float damping,
                              float maxTorque, bool limitEnabled, float lowerAngle,
                              float upperAngle) {
  if (!std::isfinite(ax) || !std::isfinite(ay) || !std::isfinite(bx) || !std::isfinite(by) ||
      !std::isfinite(lowerAngle) || !std::isfinite(upperAngle) || lowerAngle > upperAngle ||
      !std::isfinite(maxForce) || !std::isfinite(maxTorque) || !std::isfinite(stiffness) ||
      !std::isfinite(damping) || maxForce <= 0 || maxTorque <= 0 || stiffness <= 0 || damping < 0 ||
      static_cast<int>(type) < 0 || static_cast<int>(type) > 3)
    return false;
  synchronize(grid);
  auto pick = [&](float x, float y) -> std::uint64_t {
    if (x < 0 || y < 0 || x > grid.width - 1 || y > grid.height - 1)
      return 0;
    return impl
        ->owners[static_cast<int>(std::lround(y)) * grid.width + static_cast<int>(std::lround(x))];
  };
  ConnectionState s;
  s.bodyA = pick(ax, ay);
  s.bodyB = pick(bx, by);
  s.type = type;
  if (s.bodyA == s.bodyB)
    return false;
  const auto a = impl->connectionBody(s.bodyA), b = impl->connectionBody(s.bodyB);
  if (b2Body_GetType(a) == b2_staticBody && b2Body_GetType(b) == b2_staticBody)
    return false;
  const bool pivot = type == ConnectionType::Hinge || type == ConnectionType::Weld;
  const auto la = b2Body_GetLocalPoint(a, {ax * cellSize, ay * cellSize});
  const auto lb =
      b2Body_GetLocalPoint(b, {(pivot ? ax : bx) * cellSize, (pivot ? ay : by) * cellSize});
  s.localAx = la.x / cellSize;
  s.localAy = la.y / cellSize;
  s.localBx = lb.x / cellSize;
  s.localBy = lb.y / cellSize;
  s.length = std::hypot(bx - ax, by - ay);
  s.stiffness = std::clamp(stiffness, .05f, 30.f);
  s.damping = std::min(damping, 5.f);
  s.limitEnabled = limitEnabled;
  s.lowerAngle = lowerAngle;
  s.upperAngle = upperAngle;
  s.maxForce = std::min(maxForce, 1e12f);
  s.maxTorque = std::min(maxTorque, 1e12f);
  const auto ra = b2Body_GetRotation(a), rb = b2Body_GetRotation(b);
  s.referenceAngle = std::atan2(rb.s, rb.c) - std::atan2(ra.s, ra.c);
  s.id = impl->nextConnectionId++;
  const auto joint = impl->createConnection(s);
  if (B2_IS_NULL(joint))
    return false;
  impl->connections.push_back(s);
  impl->joints.push_back(joint);
  impl->updateConnections();
  return true;
}
bool RigidBodySystem::removeConnection(std::uint64_t id) {
  for (std::size_t i = 0; i < impl->connections.size(); ++i)
    if (impl->connections[i].id == id) {
      impl->eraseConnection(i);
      impl->updateConnections();
      return true;
    }
  return false;
}
std::size_t RigidBodySystem::disconnectAt(float x, float y, float radius) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(radius) || radius < 0)
    return 0;
  std::vector<std::uint64_t> selected;
  for (const auto &v : impl->connectionViews) {
    const float dx = v.bx - v.ax, dy = v.by - v.ay, length2 = dx * dx + dy * dy;
    const float t =
        length2 > 0 ? std::clamp(((x - v.ax) * dx + (y - v.ay) * dy) / length2, 0.f, 1.f) : 0;
    if (std::hypot(x - v.ax - t * dx, y - v.ay - t * dy) <= radius)
      selected.push_back(v.state.id);
  }
  for (auto id : selected)
    removeConnection(id);
  return selected.size();
}
const std::vector<RigidBodySystem::ConnectionState> &RigidBodySystem::connections() const {
  return impl->connections;
}
const std::vector<RigidBodySystem::ConnectionView> &RigidBodySystem::connectionViews() const {
  return impl->connectionViews;
}
void RigidBodySystem::restoreConnections(const std::vector<ConnectionState> &states) {
  if (states.size() > impl->owners.size())
    throw std::runtime_error("Invalid connection count");
  std::unordered_set<std::uint64_t> ids;
  for (const auto &s : states) {
    if (!s.id || s.id == std::numeric_limits<std::uint64_t>::max() || !ids.insert(s.id).second ||
        s.bodyA == s.bodyB || static_cast<int>(s.type) < 0 || static_cast<int>(s.type) > 3 ||
        !std::isfinite(s.localAx) || !std::isfinite(s.localAy) || !std::isfinite(s.localBx) ||
        !std::isfinite(s.localBy) ||
        std::max({std::abs(s.localAx), std::abs(s.localAy), std::abs(s.localBx),
                  std::abs(s.localBy)}) > 8.f * (impl->width + impl->height) ||
        !std::isfinite(s.length) || s.length < 0 || s.length > 8.f * (impl->width + impl->height) ||
        !std::isfinite(s.referenceAngle) || !std::isfinite(s.stiffness) || s.stiffness <= 0 ||
        s.stiffness > 30 || !std::isfinite(s.damping) || s.damping < 0 || s.damping > 5 ||
        !std::isfinite(s.maxForce) || s.maxForce <= 0 || s.maxForce > 1e12f ||
        !std::isfinite(s.maxTorque) || s.maxTorque <= 0 || s.maxTorque > 1e12f ||
        B2_IS_NULL(impl->connectionBody(s.bodyA)) || B2_IS_NULL(impl->connectionBody(s.bodyB)) ||
        (b2Body_GetType(impl->connectionBody(s.bodyA)) == b2_staticBody &&
         b2Body_GetType(impl->connectionBody(s.bodyB)) == b2_staticBody))
      throw std::runtime_error("Invalid connection state");
  }
  const auto restored = states;
  for (auto joint : impl->joints)
    if (b2Joint_IsValid(joint))
      b2DestroyJoint(joint);
  impl->joints.clear();
  impl->connections.clear();
  impl->nextConnectionId = 1;
  for (const auto &s : restored) {
    const auto joint = impl->createConnection(s);
    if (B2_IS_NULL(joint))
      continue;
    impl->connections.push_back(s);
    impl->joints.push_back(joint);
    impl->nextConnectionId = std::max(impl->nextConnectionId, s.id + 1);
  }
  impl->updateConnections();
}
bool RigidBodySystem::aimAt(Grid &grid, float gripX, float gripY, float targetAngleRad,
                            float maxTorqueNm) {
  if (!std::isfinite(gripX) || !std::isfinite(gripY) || !std::isfinite(targetAngleRad) ||
      !std::isfinite(maxTorqueNm) || maxTorqueNm <= 0)
    return false;
  synchronize(grid);
  std::uint64_t selected = impl->draggedId;
  const int x = static_cast<int>(std::lround(gripX)), y = static_cast<int>(std::lround(gripY));
  if (!selected && x >= 0 && y >= 0 && x < grid.width && y < grid.height)
    selected = impl->owners[y * grid.width + x];
  for (const auto &record : impl->records)
    if (record.state.id == selected && !record.state.anchored) {
      impl->aimedId = selected;
      impl->aimAngle = targetAngleRad;
      impl->aimTorque = std::min(maxTorqueNm, 1e8f);
      return true;
    }
  endAim();
  return false;
}
void RigidBodySystem::endAim() { impl->aimedId = 0; }
bool RigidBodySystem::applyImpulse(Grid &grid, float x, float y, float impulseX, float impulseY) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(impulseX) ||
      !std::isfinite(impulseY))
    return false;
  synchronize(grid);
  const int xx = static_cast<int>(std::round(x)), yy = static_cast<int>(std::round(y));
  if (xx < 0 || yy < 0 || xx >= grid.width || yy >= grid.height)
    return false;
  const auto id = impl->owners[yy * grid.width + xx];
  for (auto &record : impl->records)
    if (record.state.id == id && !record.state.anchored) {
      b2Body_ApplyLinearImpulse(record.body,
                                {static_cast<float>(impulseX * boxMassScale),
                                 static_cast<float>(impulseY * boxMassScale)},
                                {x * cellSize, y * cellSize}, true);
      impl->pull(record);
      return true;
    }
  return false;
}
void RigidBodySystem::setHumanControls(const std::vector<HumanControl> &controls) {
  impl->humanControls.clear();
  impl->humanControls.reserve(controls.size());
  for (const auto &c : controls) {
    if (!c.assemblyId || !std::isfinite(c.energyJ) || c.energyJ < 0 || !std::isfinite(c.vitality) ||
        !std::isfinite(c.shock) || !std::isfinite(c.cold) || !std::isfinite(c.phase))
      continue;
    bool valid = true;
    for (float strength : c.strength)
      valid = valid && std::isfinite(strength);
    if (valid)
      impl->humanControls.push_back(c);
  }
  for (auto it = impl->supportTime.begin(); it != impl->supportTime.end();) {
    const bool present =
        std::any_of(impl->humanControls.begin(), impl->humanControls.end(),
                    [&](const HumanControl &c) { return c.assemblyId == it->first; });
    if (!present)
      it = impl->supportTime.erase(it);
    else
      ++it;
  }
}
const std::vector<RigidBodySystem::HumanWork> &RigidBodySystem::humanWork() const {
  return impl->humanWork;
}
const RigidBodySystem::Stats &RigidBodySystem::stats() const { return impl->stats; }
const std::array<RigidBodySystem::PhysicalEvent, RigidBodySystem::eventCapacity> &
RigidBodySystem::physicalEvents() const {
  return impl->physicalEvents;
}
std::uint64_t RigidBodySystem::eventSerial() const { return impl->eventSerial; }
const std::string &RigidBodySystem::lastError() const { return impl->error; }
std::vector<RigidBodySystem::BodyState> RigidBodySystem::exportState() const {
  std::vector<BodyState> result;
  for (const auto &r : impl->records)
    result.push_back(r.state);
  return result;
}
std::size_t RigidBodySystem::bodyCount() const { return impl->records.size(); }
const RigidBodySystem::BodyState &RigidBodySystem::body(std::size_t index) const {
  return impl->records.at(index).state;
}
void RigidBodySystem::restoreState(const std::vector<BodyState> &states, Grid &grid) {
  if (grid.width <= 0 || grid.height <= 0 ||
      static_cast<std::size_t>(grid.width) * grid.height != grid.particles.size())
    throw std::runtime_error("Invalid rigid body restore grid");
  if (states.size() > grid.particles.size())
    throw std::runtime_error("Invalid rigid body save count");
  std::unordered_set<std::uint64_t> ids;
  std::vector<unsigned char> occupied(grid.particles.size(), 0);
  for (const auto &state : states) {
    if (!state.id || state.id == std::numeric_limits<std::uint64_t>::max() ||
        !ids.insert(state.id).second || state.cells.empty() || !std::isfinite(state.x) ||
        !std::isfinite(state.y) || !std::isfinite(state.angle) || !std::isfinite(state.vx) ||
        !std::isfinite(state.vy) || !std::isfinite(state.omega) ||
        std::abs(state.x) > 8.f * (grid.width + grid.height) ||
        std::abs(state.y) > 8.f * (grid.width + grid.height))
      throw std::runtime_error("Invalid rigid body save identity or pose");
    for (const auto &c : state.cells) {
      if (c.gridIndex < 0 || static_cast<std::size_t>(c.gridIndex) >= grid.particles.size() ||
          occupied[c.gridIndex]++ || !cohesive(c.particle.matId) || !std::isfinite(c.localX) ||
          !std::isfinite(c.localY) || !std::isfinite(c.particle.volume) || c.particle.volume < 0 ||
          !std::isfinite(c.particle.damage) || !std::isfinite(c.particle.velocityX) ||
          !std::isfinite(c.particle.velocityY) ||
          std::abs(c.localX) > grid.width + grid.height + 8 ||
          std::abs(c.localY) > grid.width + grid.height + 8)
        throw std::runtime_error("Invalid rigid body save cell");
      for (int buffer = 0; buffer < 2; ++buffer)
        if (!std::isfinite(c.temperature[buffer]) || !std::isfinite(c.humidity[buffer]) ||
            !std::isfinite(c.nutrients[buffer]) || !std::isfinite(c.soilWater[buffer]))
          throw std::runtime_error("Invalid rigid body save fields");
    }
  }
  reset();
  impl->ensure(grid);
  for (const auto &state : states) {
    Impl::Record record;
    record.state = state;
    impl->nextId = std::max(impl->nextId, state.id + 1);
    impl->create(record);
    impl->records.push_back(std::move(record));
  }
}
void RigidBodySystem::synchronize(Grid &grid) {
  impl->ensure(grid);
  impl->stats.refreshMs = impl->stats.splitMs = impl->stats.createMs = 0;
  impl->stats.cellsRefreshed = impl->stats.fragmentsCreated = 0;
  std::vector<Impl::Record> rebuilt;
  rebuilt.reserve(impl->records.size());
  for (auto &r : impl->records) {
    const auto begin = Clock::now();
    impl->stats.cellsRefreshed += r.state.cells.size();
    impl->refresh(r, grid);
    const auto refreshed = Clock::now();
    impl->stats.refreshMs += milliseconds(begin, refreshed);
    if (r.dirty) {
      impl->split(r, rebuilt);
      impl->stats.splitMs += milliseconds(refreshed, Clock::now());
    } else
      rebuilt.push_back(std::move(r));
  }
  impl->records = std::move(rebuilt);
  impl->invalidated.clear();
  const auto begin = Clock::now();
  impl->discover(grid);
  const auto discovered = Clock::now();
  impl->stats.discoverMs = milliseconds(begin, discovered);
  impl->terrain(grid);
  impl->stats.terrainMs = milliseconds(discovered, Clock::now());
  impl->repairConnections();
  impl->updateConnections();
}
bool RigidBodySystem::step(Grid &grid, float dt, float gravityScale) {
  impl->error.clear();
  impl->pendingEventCount = 0;
  if (!std::isfinite(dt) || dt <= 0 || !std::isfinite(gravityScale))
    return true;
  const auto begin = Clock::now();
  synchronize(grid);
  struct SavedPose {
    float x, y, angle, vx, vy, omega;
  };
  std::vector<SavedPose> before;
  before.reserve(impl->records.size());
  for (const auto &r : impl->records)
    before.push_back({r.state.x, r.state.y, r.state.angle, r.state.vx, r.state.vy, r.state.omega});
  impl->pressureHeld.clear();
  impl->stats.matchingMs = impl->stats.displacementMs = 0;
  impl->stats.matchingVisits = 0;
  const auto synchronized = Clock::now();
  b2World_SetGravity(impl->world, {0, 9.81f * gravityScale});
  for (std::size_t i = 0; i < impl->records.size(); ++i)
    b2Body_SetUserData(impl->records[i].body,
                       reinterpret_cast<void *>(static_cast<std::uintptr_t>(i + 1)));
  impl->humanForces(grid, dt, gravityScale);
  impl->manipulationForces(grid, dt);
  impl->fluidForces(grid, dt);
  b2World_Step(impl->world, dt, 4);
  impl->finishHumanWork();
  const auto solved = Clock::now();
  bool rasterized = impl->raster(grid);
  for (std::size_t retry = 0; !rasterized && !impl->blockedRecords.empty() && retry < before.size();
       ++retry) {
    bool constrained = false;
    for (std::size_t index : impl->blockedRecords) {
      auto &r = impl->records[index];
      const auto &saved = before[index];
      if (!impl->pressureHeld.insert(r.state.id).second)
        continue;

      b2Body_SetTransform(r.body, {saved.x * cellSize, saved.y * cellSize},
                          {std::cos(saved.angle), std::sin(saved.angle)});
      b2Body_SetLinearVelocity(r.body, {0, 0});
      b2Body_SetAngularVelocity(r.body, 0);
      if (impl->blockedByRaster)
        ++impl->stats.rasterConstraints;
      else
        ++impl->stats.fluidConstraints;
      constrained = true;
    }
    if (!constrained)
      break;
    rasterized = impl->raster(grid);
  }
  if (!rasterized) {
    for (std::size_t i = 0; i < before.size(); ++i) {
      auto &r = impl->records[i];
      const auto &saved = before[i];
      r.state.x = saved.x;
      r.state.y = saved.y;
      r.state.angle = saved.angle;
      r.state.vx = saved.vx;
      r.state.vy = saved.vy;
      r.state.omega = saved.omega;
      b2Body_SetTransform(r.body, {r.state.x * cellSize, r.state.y * cellSize},
                          {std::cos(r.state.angle), std::sin(r.state.angle)});
      b2Body_SetLinearVelocity(r.body, {r.state.vx * cellSize, r.state.vy * cellSize});
      b2Body_SetAngularVelocity(r.body, r.state.omega);
    }
    ++impl->stats.rejectedSteps;
    return false;
  }
  impl->error.clear();
  impl->impactDamage(grid);
  impl->updateConnections(true);
  impl->commitEvents();
  impl->stats.bodies = impl->records.size();
  impl->stats.dynamicShapes = impl->stats.staticShapes = 0;
  for (const auto &r : impl->records)
    (r.state.anchored ? impl->stats.staticShapes : impl->stats.dynamicShapes) += r.shapes;
  for (const auto &c : impl->chunks)
    impl->stats.staticShapes += c.shapes;
  impl->stats.synchronizeMs = milliseconds(begin, synchronized);
  impl->stats.solverMs = milliseconds(synchronized, solved);
  impl->stats.rasterMs = milliseconds(solved, Clock::now());
  return true;
}
