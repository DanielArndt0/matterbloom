#include "ConstructionTools.h"
#include "World.h"
#include "LiquidMixture.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_set>
#include <unordered_map>

namespace Construction {
namespace {
bool pointLess(Point a, Point b) { return a.y == b.y ? a.x < b.x : a.y < b.y; }
bool pointEqual(Point a, Point b) { return a.x == b.x && a.y == b.y; }
bool finiteField(float value) { return std::isfinite(value) && value >= 0 && value <= 1; }
bool validCell(const Cell &cell) {
  const auto &particle = cell.particle;
  const auto &db = MaterialDB::getInstance();
  const auto &definition = db.getMaterial(particle.matId);
  if (particle.tissue > 3 || ((particle.assemblyId == 0) != (particle.partId == 0)) ||
      (!particle.assemblyId && particle.tissue))
    return false;
  const bool mixture = particle.secondaryMatId > 0;
  if (!std::isfinite(particle.secondaryFraction) ||
      (mixture ? (particle.secondaryFraction <= 0 || particle.secondaryFraction > .5f ||
                  particle.anchored || particle.secondaryMatId == particle.matId ||
                  definition.state != MatterState::Liquid ||
                  AqueousMixture(db).compatible(particle.matId, particle.secondaryMatId) ||
                  db.getMaterial(particle.secondaryMatId).id != particle.secondaryMatId ||
                  db.getMaterial(particle.secondaryMatId).state != MatterState::Liquid)
               : (particle.secondaryMatId != 0 || particle.secondaryFraction != 0)))
    return false;
  return particle.matId > 0 && definition.id == particle.matId &&
         std::isfinite(particle.electricCharge) && std::isfinite(particle.volume) &&
         particle.volume > 0 && particle.volume <= 1 && std::isfinite(particle.velocityX) &&
         std::isfinite(particle.velocityY) && std::isfinite(particle.subcellX) &&
         std::isfinite(particle.subcellY) && std::isfinite(particle.brineFraction) &&
         particle.brineFraction >= -1 && particle.brineFraction <= 1 &&
         std::isfinite(cell.temperature) && cell.temperature >= -1 && cell.temperature <= 1 &&
         finiteField(cell.humidity) && finiteField(cell.nutrients) && finiteField(cell.soilWater);
}
bool validBodies(const Stamp &stamp) {
  if (stamp.bodies.empty() && stamp.connections.empty())
    return true;
  const int count = stamp.width * stamp.height;
  std::unordered_map<int, const Cell *> cells;
  for (const auto &cell : stamp.cells)
    cells.emplace(cell.y * stamp.width + cell.x, &cell);
  std::unordered_set<int> owned;
  std::unordered_set<std::uint64_t> bodies, connections;
  for (const auto &body : stamp.bodies) {
    if (!body.id || body.id == std::numeric_limits<std::uint64_t>::max() ||
        !bodies.insert(body.id).second || body.cells.empty())
      return false;
    for (float value : {body.x, body.y, body.angle, body.vx, body.vy, body.omega})
      if (!std::isfinite(value))
        return false;
    if (std::abs(body.x) > 4096 || std::abs(body.y) > 4096 || std::abs(body.angle) > 100000 ||
        std::abs(body.vx) > 1000000 || std::abs(body.vy) > 1000000 || std::abs(body.omega) > 100000)
      return false;
    const float cosine = std::cos(body.angle), sine = std::sin(body.angle);
    for (const auto &cell : body.cells) {
      const auto found = cells.find(cell.gridIndex);
      if (cell.gridIndex < 0 || cell.gridIndex >= count || found == cells.end() ||
          !owned.insert(cell.gridIndex).second || !std::isfinite(cell.localX) ||
          !std::isfinite(cell.localY) || std::abs(cell.localX) > 4096 ||
          std::abs(cell.localY) > 4096 ||
          !RigidBodySystem::isCohesiveMaterial(found->second->particle.matId) ||
          cell.particle.matId != found->second->particle.matId)
        return false;
      const float x = body.x + cell.localX * cosine - cell.localY * sine,
                  y = body.y + cell.localX * sine + cell.localY * cosine;
      if (std::abs(x - cell.gridIndex % stamp.width) > 4 ||
          std::abs(y - cell.gridIndex / stamp.width) > 4)
        return false;
    }
  }
  const auto exists = [&](std::uint64_t id) { return id == 0 || bodies.count(id) != 0; };
  for (const auto &link : stamp.connections) {
    if (!link.id || !connections.insert(link.id).second || link.bodyA == link.bodyB ||
        !exists(link.bodyA) || !exists(link.bodyB) || static_cast<int>(link.type) < 0 ||
        static_cast<int>(link.type) > 3 || link.length < 0 || link.stiffness <= 0 ||
        link.damping < 0 || link.maxForce <= 0 || link.maxTorque <= 0 ||
        link.lowerAngle > link.upperAngle)
      return false;
    for (float value : {link.localAx, link.localAy, link.localBx, link.localBy, link.length,
                        link.referenceAngle, link.stiffness, link.damping, link.maxForce,
                        link.maxTorque, link.lowerAngle, link.upperAngle})
      if (!std::isfinite(value))
        return false;
  }
  return true;
}
void rotatePayload(Particle &particle) {
  const float vx = particle.velocityX, sx = particle.subcellX;
  particle.velocityX = -particle.velocityY;
  particle.velocityY = vx;
  particle.subcellX = -particle.subcellY;
  particle.subcellY = sx;
}
void removeTouchedBodies(World::Snapshot &state, const std::vector<int> &touched) {
  std::unordered_set<int> indices(touched.begin(), touched.end());
  state.rigidBodies.erase(
      std::remove_if(state.rigidBodies.begin(), state.rigidBodies.end(),
                     [&](const auto &body) {
                       return std::any_of(
                           body.cells.begin(), body.cells.end(),
                           [&](const auto &cell) { return indices.count(cell.gridIndex) != 0; });
                     }),
      state.rigidBodies.end());
  const auto exists = [&](std::uint64_t id) {
    return id == 0 || std::any_of(state.rigidBodies.begin(), state.rigidBodies.end(),
                                  [&](const auto &body) { return body.id == id; });
  };
  state.connections.erase(
      std::remove_if(state.connections.begin(), state.connections.end(),
                     [&](const auto &c) { return !exists(c.bodyA) || !exists(c.bodyB); }),
      state.connections.end());
}
}

std::vector<Point> shapeCells(Shape shape, Point a, Point b, bool filled, int thickness) {
  const std::int64_t spanX = std::abs(static_cast<std::int64_t>(a.x) - b.x);
  const std::int64_t spanY = std::abs(static_cast<std::int64_t>(a.y) - b.y);
  if (spanX >= 1024 || spanY >= 1024 || thickness < 1 || thickness > 64)
    return {};
  std::vector<Point> result;
  if (shape == Shape::Line) {
    const int dx = static_cast<int>(spanX), dy = -static_cast<int>(spanY);
    const int sx = a.x < b.x ? 1 : -1, sy = a.y < b.y ? 1 : -1;
    int error = dx + dy;
    for (;;) {
      for (int oy = -thickness / 2; oy < (thickness + 1) / 2; ++oy)
        for (int ox = -thickness / 2; ox < (thickness + 1) / 2; ++ox) {
          const std::int64_t x = static_cast<std::int64_t>(a.x) + ox,
                             y = static_cast<std::int64_t>(a.y) + oy;
          if (x < std::numeric_limits<int>::min() || x > std::numeric_limits<int>::max() ||
              y < std::numeric_limits<int>::min() || y > std::numeric_limits<int>::max())
            return {};
          result.push_back({static_cast<int>(x), static_cast<int>(y)});
        }
      if (a.x == b.x && a.y == b.y)
        break;
      const int twice = 2 * error;
      if (twice >= dy) {
        error += dy;
        a.x += sx;
      }
      if (twice <= dx) {
        error += dx;
        a.y += sy;
      }
    }
  } else {
    const int left = std::min(a.x, b.x), right = std::max(a.x, b.x);
    const int top = std::min(a.y, b.y), bottom = std::max(a.y, b.y);
    const double cx = left + spanX * .5, cy = top + spanY * .5, rx = (spanX + 1) * .5,
                 ry = (spanY + 1) * .5;
    auto ellipse = [&](int x, int y, double radiusX, double radiusY) {
      if (radiusX < 0 || radiusY < 0)
        return false;
      if (radiusX == 0 && x != cx)
        return false;
      if (radiusY == 0 && y != cy)
        return false;
      const double nx = radiusX == 0 ? 0 : (x - cx) / radiusX,
                   ny = radiusY == 0 ? 0 : (y - cy) / radiusY;
      return nx * nx + ny * ny <= 1 + 1e-10;
    };
    for (int oy = 0; oy <= spanY; ++oy)
      for (int ox = 0; ox <= spanX; ++ox) {
        const int x = left + ox, y = top + oy;
        const bool included = shape == Shape::Rectangle
                                  ? filled || ox < thickness || oy < thickness ||
                                        right - x < thickness || bottom - y < thickness
                                  : ellipse(x, y, rx, ry) &&
                                        (filled || !ellipse(x, y, rx - thickness, ry - thickness));
        if (included)
          result.push_back({x, y});
      }
  }
  std::sort(result.begin(), result.end(), pointLess);
  result.erase(std::unique(result.begin(), result.end(), pointEqual), result.end());
  return result;
}

Stamp copyRegion(const World &world, Point a, Point b) {
  const int left = std::max(0, std::min(a.x, b.x)),
            right = std::min(world.getWidth() - 1, std::max(a.x, b.x));
  const int top = std::max(0, std::min(a.y, b.y)),
            bottom = std::min(world.getHeight() - 1, std::max(a.y, b.y));
  if (left > right || top > bottom)
    return {};
  Stamp result;
  result.width = right - left + 1;
  result.height = bottom - top + 1;
  const auto state = world.captureSnapshot();
  for (int y = top; y <= bottom; ++y)
    for (int x = left; x <= right; ++x) {
      const auto i = world.getIndex(x, y);
      if (!state.grid[i].matId)
        continue;
      result.cells.push_back({x - left, y - top, state.grid[i], state.temperature[i],
                              state.humidity[i], state.nutrients[i], state.soilWater[i]});
    }
  std::unordered_set<std::uint32_t> selectedAssemblies;
  for (const auto &cell : result.cells)
    if (cell.particle.tissue && cell.particle.assemblyId)
      selectedAssemblies.insert(cell.particle.assemblyId);
  for (const auto &human : state.humans)
    if (selectedAssemblies.count(human.assemblyId))
      result.humans.push_back(human);
  std::unordered_set<std::uint64_t> selectedBodies;
  const auto inside = [&](int index) {
    const int x = index % state.width, y = index / state.width;
    return x >= left && x <= right && y >= top && y <= bottom;
  };
  for (const auto &body : state.rigidBodies) {
    if (body.cells.empty() ||
        !std::all_of(body.cells.begin(), body.cells.end(),
                     [&](const auto &cell) { return inside(cell.gridIndex); }))
      continue;
    result.bodies.push_back(body);
    selectedBodies.insert(body.id);
    auto &copy = result.bodies.back();
    copy.x -= left;
    copy.y -= top;
    for (auto &cell : copy.cells)
      cell.gridIndex =
          (cell.gridIndex / state.width - top) * result.width + cell.gridIndex % state.width - left;
  }
  const auto groundInside = [&](float x, float y) {
    return x >= left && x <= right && y >= top && y <= bottom;
  };
  for (const auto &link : state.connections) {
    if ((link.bodyA ? !selectedBodies.count(link.bodyA)
                    : !groundInside(link.localAx, link.localAy)) ||
        (link.bodyB ? !selectedBodies.count(link.bodyB)
                    : !groundInside(link.localBx, link.localBy)))
      continue;
    result.connections.push_back(link);
    auto &copy = result.connections.back();
    if (!copy.bodyA) {
      copy.localAx -= left;
      copy.localAy -= top;
    }
    if (!copy.bodyB) {
      copy.localBx -= left;
      copy.localBy -= top;
    }
  }
  return result;
}

void rotateClockwise(Stamp &stamp) {
  if (stamp.width <= 0 || stamp.height <= 0)
    return;
  const int oldWidth = stamp.width, oldHeight = stamp.height;
  for (auto &cell : stamp.cells) {
    const int x = cell.x;
    cell.x = oldHeight - 1 - cell.y;
    cell.y = x;
    rotatePayload(cell.particle);
  }
  constexpr float quarterTurn = 1.57079632679489661923f;
  for (auto &body : stamp.bodies) {
    const float x = body.x, vx = body.vx;
    body.x = oldHeight - 1 - body.y;
    body.y = x;
    body.angle = std::remainder(body.angle + quarterTurn, quarterTurn * 4);
    body.vx = -body.vy;
    body.vy = vx;
    for (auto &cell : body.cells) {
      const int x = cell.gridIndex % oldWidth, y = cell.gridIndex / oldWidth;
      cell.gridIndex = x * oldHeight + oldHeight - 1 - y;
      rotatePayload(cell.particle);
    }
  }
  for (auto &link : stamp.connections) {
    if (!link.bodyA) {
      const float x = link.localAx;
      link.localAx = oldHeight - 1 - link.localAy;
      link.localAy = x;
    }
    if (!link.bodyB) {
      const float x = link.localBx;
      link.localBx = oldHeight - 1 - link.localBy;
      link.localBy = x;
    }
    if (!link.bodyA || !link.bodyB)
      link.referenceAngle = std::remainder(
          link.referenceAngle + quarterTurn * ((link.bodyB ? 1 : 0) - (link.bodyA ? 1 : 0)),
          quarterTurn * 4);
  }
  std::swap(stamp.width, stamp.height);
}

bool canPaste(const World &world, const Stamp &stamp, Point origin, bool replaceUnanchored) {
  if (stamp.width <= 0 || stamp.height <= 0 || stamp.width > 1024 || stamp.height > 1024 ||
      stamp.empty())
    return false;
  if (origin.x < 0 || origin.y < 0 ||
      static_cast<std::int64_t>(origin.x) + stamp.width > world.getWidth() ||
      static_cast<std::int64_t>(origin.y) + stamp.height > world.getHeight())
    return false;
  std::vector<unsigned char> occupied(static_cast<std::size_t>(stamp.width) * stamp.height, 0);
  for (const auto &cell : stamp.cells) {
    if (cell.x < 0 || cell.y < 0 || cell.x >= stamp.width || cell.y >= stamp.height ||
        !validCell(cell))
      return false;
    const std::int64_t x = static_cast<std::int64_t>(origin.x) + cell.x,
                       y = static_cast<std::int64_t>(origin.y) + cell.y;
    if (x < 0 || y < 0 || x >= world.getWidth() || y >= world.getHeight())
      return false;
    const int local = cell.y * stamp.width + cell.x;
    if (occupied[local]++)
      return false;
    const auto target = world.getParticle(static_cast<int>(x), static_cast<int>(y));
    if (target.anchored || (target.matId && !replaceUnanchored))
      return false;
  }
  return validBodies(stamp);
}

bool pasteAtomic(World &world, const Stamp &stamp, Point origin, bool replaceUnanchored) {
  if (!canPaste(world, stamp, origin, replaceUnanchored))
    return false;
  Anatomy validatedHumans;
  if (!validatedHumans.restore(stamp.humans))
    return false;
  auto state = world.captureSnapshot();
  std::unordered_set<std::uint32_t> assemblyIds;
  for (const auto &particle : state.grid)
    if (particle.assemblyId)
      assemblyIds.insert(particle.assemblyId);
  std::unordered_map<std::uint32_t, std::uint32_t> assemblies;
  std::uint32_t nextAssembly = 1;
  for (const auto &cell : stamp.cells)
    if (cell.particle.assemblyId || cell.particle.partId) {
      const auto source = cell.particle.assemblyId;
      if (assemblies.count(source))
        continue;
      while (assemblyIds.count(nextAssembly) &&
             nextAssembly < std::numeric_limits<std::uint32_t>::max())
        ++nextAssembly;
      if (nextAssembly == std::numeric_limits<std::uint32_t>::max())
        return false;
      assemblies.emplace(source, nextAssembly);
      assemblyIds.insert(nextAssembly++);
    }
  std::vector<int> touched;
  touched.reserve(stamp.cells.size());
  for (const auto &cell : stamp.cells) {
    const int index = world.getIndex(origin.x + cell.x, origin.y + cell.y);
    touched.push_back(index);
    state.grid[index] = cell.particle;
    auto &particle = state.grid[index];
    particle.updated_this_frame = false;
    if (particle.assemblyId || particle.partId)
      particle.assemblyId = assemblies.at(particle.assemblyId);
    state.temperature[index] = cell.temperature;
    state.humidity[index] = cell.humidity;
    state.nutrients[index] = cell.nutrients;
    state.soilWater[index] = cell.soilWater;
  }
  removeTouchedBodies(state, touched);
  std::unordered_set<std::uint64_t> bodyIds, linkIds;
  for (const auto &body : state.rigidBodies)
    bodyIds.insert(body.id);
  for (const auto &link : state.connections)
    linkIds.insert(link.id);
  auto allocate = [](auto &used, std::uint64_t &next) {
    while (used.count(next) && next < std::numeric_limits<std::uint64_t>::max())
      ++next;
    if (next == std::numeric_limits<std::uint64_t>::max())
      return std::uint64_t{0};
    used.insert(next);
    return next++;
  };
  std::unordered_map<std::uint64_t, std::uint64_t> bodies;
  std::uint64_t nextBody = 1, nextLink = 1;
  for (auto body : stamp.bodies) {
    const auto id = allocate(bodyIds, nextBody);
    if (!id)
      return false;
    bodies.emplace(body.id, id);
    body.id = id;
    body.x += origin.x;
    body.y += origin.y;
    for (auto &cell : body.cells) {
      cell.gridIndex = world.getIndex(origin.x + cell.gridIndex % stamp.width,
                                      origin.y + cell.gridIndex / stamp.width);
      cell.particle = state.grid[cell.gridIndex];
      cell.temperature = {state.temperature[cell.gridIndex], state.temperature[cell.gridIndex]};
      cell.humidity = {state.humidity[cell.gridIndex], state.humidity[cell.gridIndex]};
      cell.nutrients = {state.nutrients[cell.gridIndex], state.nutrients[cell.gridIndex]};
      cell.soilWater = {state.soilWater[cell.gridIndex], state.soilWater[cell.gridIndex]};
    }
    state.rigidBodies.push_back(std::move(body));
  }
  for (auto link : stamp.connections) {
    link.id = allocate(linkIds, nextLink);
    if (!link.id)
      return false;
    if (link.bodyA)
      link.bodyA = bodies.at(link.bodyA);
    else {
      link.localAx += origin.x;
      link.localAy += origin.y;
    }
    if (link.bodyB)
      link.bodyB = bodies.at(link.bodyB);
    else {
      link.localBx += origin.x;
      link.localBy += origin.y;
    }
    state.connections.push_back(link);
  }
  for (auto human : stamp.humans) {
    const auto mapping = assemblies.find(human.assemblyId);
    if (mapping == assemblies.end())
      return false;
    human.assemblyId = mapping->second;
    state.humans.erase(
        std::remove_if(state.humans.begin(), state.humans.end(),
                       [&](const auto &old) { return old.assemblyId == human.assemblyId; }),
        state.humans.end());
    state.humans.push_back(human);
  }
  world.restoreSnapshot(state);
  return true;
}

bool paintAtomic(World &world, const std::vector<Point> &points, int material, bool anchored,
                 bool replaceUnanchored) {
  const auto &definition = MaterialDB::getInstance().getMaterial(material);
  if (points.empty() || material < 0 || definition.id != material ||
      (anchored && definition.state != MatterState::Solid))
    return false;
  std::vector<Point> unique = points;
  std::sort(unique.begin(), unique.end(), pointLess);
  unique.erase(std::unique(unique.begin(), unique.end(), pointEqual), unique.end());
  for (const auto p : unique) {
    if (!world.inBounds(p.x, p.y))
      return false;
    const auto target = world.getParticle(p.x, p.y);
    if (target.anchored || (target.matId && !replaceUnanchored))
      return false;
  }
  auto state = world.captureSnapshot();
  std::vector<int> touched;
  touched.reserve(unique.size());
  for (const auto p : unique) {
    const int i = world.getIndex(p.x, p.y);
    touched.push_back(i);
    Particle particle;
    particle.matId = material;
    particle.color = definition.baseColor;
    particle.anchored = anchored;
    particle.lifetime_counter =
        definition.lifetime > 0 ? static_cast<float>(definition.lifetime) : -1;
    state.grid[i] = particle;
    state.soilWater[i] = std::min(state.soilWater[i], definition.porosity);
    if (definition.initialTemperature <= 1)
      state.temperature[i] = definition.initialTemperature;
  }
  removeTouchedBodies(state, touched);
  world.restoreSnapshot(state);
  return true;
}
}
