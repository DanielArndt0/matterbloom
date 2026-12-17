#include "RigidBodySystem.h"
#include "MaterialDB.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <chrono>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
struct Fixture {
  int w = 128, h = 160;
  std::vector<Particle> cells = std::vector<Particle>(w * h);
  std::array<std::vector<float>, 8> fields;
  Fixture() {
    for (auto &f : fields)
      f.resize(w * h);
  }
  RigidBodySystem::Grid grid() {
    return {w,
            h,
            cells,
            {&fields[0], &fields[1]},
            {&fields[2], &fields[3]},
            {&fields[4], &fields[5]},
            {&fields[6], &fields[7]}};
  }
  void rect(int x, int y, int width, int height, int material, bool fixed = false) {
    for (int yy = y; yy < y + height; ++yy)
      for (int xx = x; xx < x + width; ++xx) {
        auto &p = cells[yy * w + xx];
        p = Particle{};
        p.matId = material;
        p.anchored = fixed;
        p.color = MaterialDB::getInstance().getMaterial(material).baseColor;
      }
  }
  int count(int material) const {
    int n = 0;
    for (const auto &p : cells)
      n += p.matId == material;
    return n;
  }
};
void advance(RigidBodySystem &system, Fixture &fixture, int ticks, float gravity = 1) {
  auto grid = fixture.grid();
  for (int i = 0; i < ticks; ++i) {
    if (!system.step(grid, 1.0f / 60, gravity))
      std::cerr << "tick=" << i << " " << system.lastError() << '\n';
    assert(system.lastError().empty());
  }
}
std::vector<RigidBodySystem::BodyState> moving(const RigidBodySystem &system) {
  auto result = system.exportState();
  result.erase(
      std::remove_if(result.begin(), result.end(), [](const auto &s) { return s.anchored; }),
      result.end());
  return result;
}
void analyticFall() {
  Fixture fixture;
  const int metal = MaterialDB::getInstance().getId("Metal");
  fixture.rect(40, 20, 3, 2, metal);
  RigidBodySystem system;
  advance(system, fixture, 30);
  const auto state = moving(system);
  assert(state.size() == 1 && state[0].cells.size() == 6);
  double cy = 0;
  for (const auto &cell : state[0].cells)
    cy += state[0].y + std::sin(state[0].angle) * cell.localX +
          std::cos(state[0].angle) * cell.localY;
  cy /= 6;
  assert(std::abs(cy - (20.5 + 0.5 * 9.81 * 0.5 * 0.5 / .08)) < .3);
  assert(std::abs(state[0].vy - 9.81 * .5 / .08) < .05);
  assert(std::abs(state[0].angle) < 1e-6);
  assert(fixture.count(metal) == 6);
}
void tippingAndPayload() {
  Fixture fixture;
  auto &db = MaterialDB::getInstance();
  const int metal = db.getId("Metal"), wall = db.getId("Wall"), water = db.getId("Water");
  fixture.rect(40, 31, 20, 4, metal);
  fixture.rect(40, 35, 2, 100, wall, true);
  fixture.rect(0, 135, 128, 1, wall, true);
  fixture.rect(70, 80, 10, 20, water);
  fixture.fields[0][32 * 128 + 45] = .7f;
  fixture.fields[1][32 * 128 + 45] = .7f;
  fixture.cells[32 * 128 + 45].age = 87;
  RigidBodySystem system;
  advance(system, fixture, 90);
  const auto states = moving(system);
  assert(states.size() == 1 && std::abs(states[0].angle) > .3);
  assert(fixture.count(metal) == 80 && fixture.count(water) == 200);
  double temperature = 0;
  int aged = 0;
  for (std::size_t i = 0; i < fixture.cells.size(); ++i) {
    temperature += fixture.fields[0][i];
    aged += fixture.cells[i].matId == metal && fixture.cells[i].age == 87;
  }
  assert(std::abs(temperature - .7) < 1e-5 && aged == 1);
  assert(system.stats().dynamicShapes < 80);
}
void pileAndRemoval() {
  Fixture fixture;
  auto &db = MaterialDB::getInstance();
  const int metal = db.getId("Metal"), granite = db.getId("Granite"), wall = db.getId("Wall");
  fixture.rect(40, 96, 8, 4, metal);
  fixture.rect(40, 92, 8, 4, granite);
  fixture.rect(35, 100, 20, 1, wall, true);
  RigidBodySystem system;
  advance(system, fixture, 120);
  const auto before = moving(system);
  assert(before.size() == 2);
  assert(fixture.count(metal) == 32 && fixture.count(granite) == 32);
  fixture.rect(35, 100, 20, 1, 0);
  advance(system, fixture, 30);
  const auto after = moving(system);
  for (const auto &old : before)
    for (const auto &now : after)
      if (old.id == now.id)
        assert(now.y > old.y + 10);
}
void saveState() {
  Fixture fixture;
  const int metal = MaterialDB::getInstance().getId("Metal");
  fixture.rect(40, 20, 4, 3, metal);
  fixture.cells[20 * 128 + 40].velocityY = .3f;
  RigidBodySystem original;
  advance(original, fixture, 12);
  const auto states = original.exportState();
  Fixture copy = fixture;
  RigidBodySystem restored;
  auto grid = copy.grid();
  restored.restoreState(states, grid);
  for (const auto &cell : states[0].cells)
    assert(restored.owns(cell.gridIndex));
  auto invalid = states;
  invalid.push_back(states[0]);
  bool rejected = false;
  try {
    restored.restoreState(invalid, grid);
  } catch (const std::runtime_error &) {
    rejected = true;
  }
  assert(rejected && restored.bodyCount() == states.size());
  advance(original, fixture, 12);
  advance(restored, copy, 12);
  const auto a = original.exportState(), b = restored.exportState();
  assert(a.size() == b.size() && a.size() == 1);
  assert(std::abs(a[0].x - b[0].x) < 1e-4 && std::abs(a[0].y - b[0].y) < 1e-4);
  assert(std::abs(a[0].angle - b[0].angle) < 1e-4);
}

void pressureCoupling() {
  Fixture fixture;
  auto &db = MaterialDB::getInstance();
  const int water = db.getId("Water"), fabric = db.getId("Wood");
  auto &wood = const_cast<MaterialDef &>(db.getMaterial(fabric));
  const float density = wood.density;
  wood.density = .5f;
  fixture.rect(20, 30, 80, 80, water);
  fixture.rect(50, 60, 4, 4, fabric);
  const int initialWater = fixture.count(water);
  std::vector<float> pressure(fixture.w * fixture.h);
  for (int y = 30; y < 110; ++y)
    for (int x = 20; x < 100; ++x)
      pressure[y * fixture.w + x] = 1000 * 9.81f * .08f * (y - 30 + .5f);
  auto grid = fixture.grid();
  grid.liquidPressure = &pressure;
  RigidBodySystem system;
  for (int tick = 0; tick < 20; ++tick)
    assert(system.step(grid, 1.0f / 60, 1));
  const auto bodies = moving(system);
  assert(bodies.size() == 1 && bodies[0].cells.size() == 16);
  assert(bodies[0].vy < 0 && bodies[0].y < 61.5f);
  assert(fixture.count(water) == initialWater);
  double momentum = 0;
  for (const auto &p : fixture.cells)
    if (p.matId == water)
      momentum += p.velocityY;
  assert(momentum > 0);
  wood.density = density;
}
void uniformPressureEquilibrium() {
  Fixture fixture;
  auto &db = MaterialDB::getInstance();
  const int water = db.getId("Water"), metal = db.getId("Metal");
  fixture.rect(20, 30, 80, 80, water);
  fixture.rect(50, 60, 4, 4, metal);
  std::vector<float> pressure(fixture.w * fixture.h, 100000.f);
  auto grid = fixture.grid();
  grid.liquidPressure = &pressure;
  RigidBodySystem system;
  assert(system.step(grid, 1.f / 60, 0));
  const auto bodies = moving(system);
  assert(bodies.size() == 1 && bodies[0].cells.size() == 16);
  assert(std::abs(bodies[0].vx) < 1e-6f && std::abs(bodies[0].vy) < 1e-6f);
  double kinetic = 0;
  for (const auto &p : fixture.cells)
    if (p.matId == water)
      kinetic += p.volume * (p.velocityX * p.velocityX + p.velocityY * p.velocityY);
  std::cout << "uniform pressure fluid kinetic=" << kinetic << std::endl;
  assert(kinetic < 1e-12);
}
void partialPressureAcceleration() {
  auto &db = MaterialDB::getInstance();
  const int water = db.getId("Water"), metal = db.getId("Metal");
  auto velocity = [&](float volume) {
    Fixture fixture;
    fixture.rect(40, 40, 5, 5, water);
    fixture.rect(42, 42, 1, 1, metal);
    fixture.cells[42 * fixture.w + 42].volume = volume;
    fixture.cells[42 * fixture.w + 43].volume = .5f;
    std::vector<float> pressure(fixture.w * fixture.h, 0);
    for (int y = 40; y < 45; ++y)
      for (int x = 40; x < 45; ++x)
        pressure[y * fixture.w + x] = 1000.f + 10.f * (y - 40);
    auto grid = fixture.grid();
    grid.liquidPressure = &pressure;
    RigidBodySystem system;
    assert(system.step(grid, 1.f / 60, 0));
    const auto states = moving(system);
    assert(states.size() == 1 && states[0].cells.size() == 1);
    assert(states[0].cells[0].particle.volume == volume);
    assert(std::isfinite(states[0].vx) && std::isfinite(states[0].vy));
    return std::pair<float, float>{states[0].vx, states[0].vy};
  };
  const auto resolved = velocity(.25f), tiny = velocity(1e-8f);
  std::cout << "partial pressure resolved=" << resolved.first << ',' << resolved.second
            << " tiny=" << tiny.first << ',' << tiny.second << std::endl;
  const double reference = std::hypot(resolved.first, resolved.second);
  const double difference = std::hypot(tiny.first - resolved.first, tiny.second - resolved.second);
  assert(std::abs(resolved.first) < 1e-5f && std::abs(tiny.first) < 1e-5f);
  assert(resolved.second < -1e-5f && tiny.second < -1e-5f);
  assert(reference > 1e-5 && difference < reference * .02);
}
void pressureReactionMomentum() {
  Fixture fixture;
  auto &db = MaterialDB::getInstance();
  const int water = db.getId("Water"), metal = db.getId("Metal");
  fixture.rect(20, 30, 80, 80, water);
  fixture.rect(50, 60, 6, 3, metal);
  std::vector<float> pressure(fixture.w * fixture.h);
  for (int y = 30; y < 110; ++y)
    for (int x = 20; x < 100; ++x)
      pressure[y * fixture.w + x] =
          std::max(0.f, 1000.f + 5.f * (x - 52) * (y - 62) + 20.f * (y - 60));
  auto grid = fixture.grid();
  grid.liquidPressure = &pressure;
  RigidBodySystem system;
  assert(system.step(grid, 1.f / 60, 0));
  const auto bodies = moving(system);
  assert(bodies.size() == 1 && std::abs(bodies[0].omega) > 1e-5f);
  constexpr double cell = RigidBodySystem::cellMeters();
  double px = 0, py = 0, angular = 0, bodyMomentum = 0;
  for (const auto &body : bodies) {
    const double cosine = std::cos(body.angle), sine = std::sin(body.angle);
    for (const auto &piece : body.cells) {
      const auto &particle = piece.particle;
      const double mass = std::max(.1f, db.getMaterial(particle.matId).density) * 1000 * cell *
                          cell * particle.volume;
      const double rx = piece.localX * cosine - piece.localY * sine,
                   ry = piece.localX * sine + piece.localY * cosine;
      const double x = (body.x + rx) * cell, y = (body.y + ry) * cell;
      const double vx = (body.vx - body.omega * ry) * cell, vy = (body.vy + body.omega * rx) * cell;
      px += mass * vx;
      py += mass * vy;
      angular += mass * (x * vy - y * vx) + mass * particle.volume * cell * cell * body.omega / 6;
      bodyMomentum += mass * std::hypot(vx, vy);
    }
  }
  for (int i = 0; i < fixture.w * fixture.h; ++i) {
    const auto &particle = fixture.cells[i];
    if (particle.matId != water)
      continue;
    const double mass =
        std::max(.05f, db.getMaterial(water).density) * 1000 * cell * cell * particle.volume;
    const double vx = particle.velocityX * cell * 60, vy = particle.velocityY * cell * 60;
    px += mass * vx;
    py += mass * vy;
    angular += mass * ((i % fixture.w) * cell * vy - (i / fixture.w) * cell * vx);
  }
  std::cout << "pressure reaction momentum=" << px << ',' << py << " angular=" << angular
            << std::endl;
  assert(bodyMomentum > 1e-4);
  assert(std::hypot(px, py) < 1e-4 && std::abs(angular) < 1e-4);
}
void submergedImpactKeepsTracerLocal() {
  Fixture fixture;
  auto &db = MaterialDB::getInstance();
  const int water = db.getId("Water"), metal = db.getId("Metal");
  fixture.rect(30, 20, 60, 100, water);
  fixture.rect(60, 40, 1, 12, metal);
  for (int y = 40; y < 52; ++y)
    fixture.cells[y * fixture.w + 60].velocityY = 1.2f;
  const int origin = 52 * fixture.w + 60;
  fixture.cells[origin].age = 9901;
  for (int buffer = 0; buffer < 2; ++buffer)
    fixture.fields[buffer][origin] = .37f;
  const int waterCount = fixture.count(water);
  auto momentumAndEnergy = [&]() {
    std::array<double, 3> result{};
    constexpr double cell = RigidBodySystem::cellMeters();
    for (const auto &particle : fixture.cells) {
      if (particle.matId != water && particle.matId != metal)
        continue;
      const double density =
          std::max(particle.matId == water ? .05f : .1f, db.getMaterial(particle.matId).density) *
          1000;
      const double mass = density * cell * cell * particle.volume;
      const double vx = particle.velocityX * cell * 60, vy = particle.velocityY * cell * 60;
      result[0] += mass * vx;
      result[1] += mass * vy;
      result[2] += .5 * mass * (vx * vx + vy * vy);
    }
    return result;
  };
  const auto before = momentumAndEnergy();
  RigidBodySystem system;
  auto grid = fixture.grid();
  assert(system.step(grid, 1.f / 60, 0));
  const auto bodies = moving(system);
  assert(bodies.size() == 1 && bodies[0].cells.size() == 12 && bodies[0].y > 46.f);
  assert(fixture.count(water) == waterCount && fixture.count(metal) == 12);
  int tagged = 0, distance = -1;
  double volume = 0, heatA = 0, heatB = 0;
  for (int i = 0; i < fixture.w * fixture.h; ++i) {
    const auto &particle = fixture.cells[i];
    if (particle.matId != water)
      continue;
    volume += particle.volume;
    heatA += particle.volume * fixture.fields[0][i];
    heatB += particle.volume * fixture.fields[1][i];
    if (particle.age != 9901)
      continue;
    ++tagged;
    distance = std::abs(i % fixture.w - 60) + std::abs(i / fixture.w - 52);
    assert(fixture.fields[0][i] == .37f && fixture.fields[1][i] == .37f);
  }
  std::cout << "submerged impact tracer distance=" << distance << " body_y=" << bodies[0].y
            << std::endl;
  assert(tagged == 1 && distance <= 1);
  assert(volume == waterCount && std::abs(heatA - .37) < 1e-6 && std::abs(heatB - .37) < 1e-6);
  const auto after = momentumAndEnergy();
  const double momentumError = std::hypot(after[0] - before[0], after[1] - before[1]);
  std::cout << "submerged impact momentum_error=" << momentumError << " energy=" << before[2]
            << " -> " << after[2] << std::endl;
  assert(momentumError < 1e-6 * std::max(1.0, std::hypot(before[0], before[1])));
  assert(after[2] <= before[2] * (1 + 1e-6));
}
void fragmentation(int side) {
  Fixture fixture;
  const int metal = MaterialDB::getInstance().getId("Metal");
  fixture.rect(16, 20, side, side, metal);
  for (int y = 20; y < 20 + side; ++y)
    for (int x = 16; x < 16 + side; ++x) {
      auto &p = fixture.cells[y * fixture.w + x];
      p.velocityX = .1f - .002f * (y - 20 - side * .5f);
      p.velocityY = .2f + .002f * (x - 16 - side * .5f);
    }
  RigidBodySystem system;
  auto grid = fixture.grid();
  system.synchronize(grid);
  const auto before = system.exportState();
  assert(before.size() == 1);
  for (auto &p : fixture.cells)
    if (p.matId == metal)
      p.damage = 2.0f;
  const auto start = std::chrono::steady_clock::now();
  system.synchronize(grid);
  const double elapsed =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  assert(system.bodyCount() == static_cast<std::size_t>(side * side));
  double momentumX = 0, momentumY = 0, volume = 0, angular = 0, originalAngular = 0;
  for (const auto &cell : before[0].cells) {
    const double c = std::cos(before[0].angle), s = std::sin(before[0].angle);
    const double rx = c * cell.localX - s * cell.localY, ry = s * cell.localX + c * cell.localY;
    const double x = before[0].x + rx, y = before[0].y + ry;
    originalAngular += x * (before[0].vy + before[0].omega * rx) -
                       y * (before[0].vx - before[0].omega * ry) + before[0].omega / 6.;
  }
  for (std::size_t i = 0; i < system.bodyCount(); ++i) {
    const auto &b = system.body(i);
    assert(b.cells.size() == 1);
    momentumX += b.vx;
    momentumY += b.vy;
    volume += b.cells[0].particle.volume;
    const double x =
        b.x + std::cos(b.angle) * b.cells[0].localX - std::sin(b.angle) * b.cells[0].localY;
    const double y =
        b.y + std::sin(b.angle) * b.cells[0].localX + std::cos(b.angle) * b.cells[0].localY;
    angular += x * b.vy - y * b.vx + b.omega / 6.;
    assert(b.cells[0].particle.damage == 2.0f);
  }
  assert(std::abs(momentumX - before[0].vx * side * side) < side * side * 1e-4);
  assert(std::abs(momentumY - before[0].vy * side * side) < side * side * 1e-4);
  assert(volume == side * side && fixture.count(metal) == side * side);
  assert(std::abs(angular - originalAngular) < side * side * .002);
  const auto rebuilds = system.stats().geometryRebuilds;
  for (int step = 0; step < 4; ++step)
    system.synchronize(grid);
  assert(system.stats().geometryRebuilds == rebuilds);
  std::cout << "fragmentation cells=" << side * side << " bodies=" << system.bodyCount()
            << " ms=" << elapsed << std::endl;
}
void damageWithoutGeometryChange() {
  Fixture fixture;
  const int metal = MaterialDB::getInstance().getId("Metal");
  fixture.rect(40, 20, 8, 4, metal);
  for (int y = 20; y < 24; ++y)
    for (int x = 40; x < 48; ++x) {
      const int index = y * fixture.w + x;
      fixture.cells[index].velocityX = .1f;
      fixture.cells[index].velocityY = .2f;
      fixture.fields[0][index] = fixture.fields[1][index] = .37f;
    }
  RigidBodySystem system;
  auto grid = fixture.grid();
  system.synchronize(grid);
  const auto before = system.exportState();
  assert(before.size() == 1);
  const auto rebuilds = system.stats().geometryRebuilds;
  for (int tick = 1; tick <= 20; ++tick) {
    const float damage = tick * .001f;
    for (auto &p : fixture.cells)
      if (p.matId == metal)
        p.damage = damage;
    system.synchronize(grid);
    assert(system.stats().geometryRebuilds == rebuilds);
    assert(system.stats().fragmentsCreated == 0 && system.bodyCount() == 1);
    const auto &body = system.body(0);
    assert(body.id == before[0].id && body.cells.size() == 32);
    assert(std::abs(body.x - before[0].x) < 1e-6f && std::abs(body.y - before[0].y) < 1e-6f);
    assert(std::abs(body.angle - before[0].angle) < 1e-6f);
    assert(std::abs(body.vx - before[0].vx) < 1e-6f && std::abs(body.vy - before[0].vy) < 1e-6f);
    assert(std::abs(body.omega - before[0].omega) < 1e-6f);
    for (const auto &cell : body.cells)
      assert(cell.particle.damage == damage);
  }
  const auto &material = MaterialDB::getInstance().getMaterial(metal);
  const float strength =
      std::max(.24f, .32f + material.pressureResistance * .72f + material.cohesion * .58f);
  for (auto &p : fixture.cells)
    if (p.matId == metal)
      p.damage = .41f * strength;
  system.synchronize(grid);
  assert(system.stats().geometryRebuilds == rebuilds && system.stats().fragmentsCreated == 0);
  assert(system.bodyCount() == 1 && system.body(0).id == before[0].id);
  for (auto &p : fixture.cells)
    if (p.matId == metal)
      p.damage = 2;
  system.synchronize(grid);
  assert(system.bodyCount() == 32 && system.stats().fragmentsCreated == 32);
  const auto fragmentedRebuilds = system.stats().geometryRebuilds;
  for (auto &p : fixture.cells)
    if (p.matId == metal)
      p.damage = 2.1f;
  system.synchronize(grid);
  assert(system.stats().geometryRebuilds == fragmentedRebuilds);
  assert(system.stats().fragmentsCreated == 0 && system.bodyCount() == 32);
  double volume = 0, heat = 0, momentumX = 0, momentumY = 0;
  for (const auto &body : system.exportState())
    for (const auto &cell : body.cells) {
      volume += cell.particle.volume;
      heat += cell.temperature[0] * cell.particle.volume;
      momentumX += body.vx * cell.particle.volume;
      momentumY += body.vy * cell.particle.volume;
      assert(cell.particle.damage == 2.1f);
    }
  assert(volume == 32 && fixture.count(metal) == 32);
  assert(std::abs(heat - 32 * .37) < 1e-5);
  assert(std::abs(momentumX - 32 * before[0].vx) < 1e-5 &&
         std::abs(momentumY - 32 * before[0].vy) < 1e-5);
}
void movingFragments() {
  Fixture fixture;
  const int metal = MaterialDB::getInstance().getId("Metal");
  for (int y = 0; y < 16; ++y)
    for (int x = 0; x < 16; ++x) {
      fixture.rect(16 + x * 3, 20 + y * 3, 1, 1, metal);
      auto &p = fixture.cells[(20 + y * 3) * fixture.w + 16 + x * 3];
      p.velocityX = .12f;
      p.velocityY = .11f;
      p.age = y * 16 + x;
      fixture.fields[0][(20 + y * 3) * fixture.w + 16 + x * 3] = p.age * .001f;
    }
  RigidBodySystem system;
  auto grid = fixture.grid();
  std::size_t matchingVisits = 0;
  for (int tick = 0; tick < 60; ++tick) {
    assert(system.step(grid, 1.0f / 60, 0));
    matchingVisits += system.stats().matchingVisits;
  }
  assert(system.bodyCount() == 256 && fixture.count(metal) == 256);
  assert(matchingVisits <= 256 * 60 * 2);
  double temperature = 0, age = 0;
  for (std::size_t i = 0; i < fixture.cells.size(); ++i) {
    temperature += fixture.fields[0][i];
    if (fixture.cells[i].matId == metal)
      age += fixture.cells[i].age;
  }
  assert(age == 255 * 256 / 2 && std::abs(temperature - age * .001) < 1e-4);
}
void rotatedRasterCapacity() {
  Fixture fixture;
  const int metal = MaterialDB::getInstance().getId("Metal");
  fixture.rect(40, 40, 18, 12, metal);
  for (int y = 40; y < 52; ++y)
    for (int x = 40; x < 58; ++x) {
      const int index = y * fixture.w + x;
      fixture.cells[index].age = (y - 40) * 18 + x - 40;
      fixture.fields[0][index] = fixture.fields[1][index] = fixture.cells[index].age * .001f;
    }
  RigidBodySystem original;
  auto grid = fixture.grid();
  original.synchronize(grid);
  auto states = original.exportState();
  assert(states.size() == 1);
  states[0].angle = .73f;
  RigidBodySystem rotated;
  rotated.restoreState(states, grid);
  assert(rotated.step(grid, 1.f / 60, 0));
  assert(rotated.bodyCount() == 1 && fixture.count(metal) == 216);
  assert(rotated.stats().rejectedSteps == 0 && rotated.stats().rasterConstraints == 0);
  double heat = 0, age = 0;
  std::vector<unsigned char> seen(fixture.cells.size());
  for (const auto &cell : rotated.body(0).cells) {
    assert(!seen[cell.gridIndex] && rotated.owns(cell.gridIndex));
    seen[cell.gridIndex] = 1;
    const auto &particle = fixture.cells[cell.gridIndex];
    assert(particle.matId == metal && particle.volume == 1);
    assert(std::isfinite(particle.subcellX) && std::isfinite(particle.subcellY));
    age += particle.age;
    heat += fixture.fields[0][cell.gridIndex];
  }
  assert(age == 215 * 216 / 2 && std::abs(heat - age * .001) < 1e-4);
  std::cout << "rotated raster matching visits=" << rotated.stats().matchingVisits << std::endl;
}
void partialPhaseContact() {
  Fixture fixture;
  auto &db = MaterialDB::getInstance();
  const int metal = db.getId("Metal"), water = db.getId("Water");
  fixture.rect(60, 80, 1, 1, water, true);
  fixture.cells[80 * fixture.w + 60].volume = 1e-8f;
  fixture.rect(56, 80, 1, 1, metal);
  fixture.cells[80 * fixture.w + 56].velocityX = .05f;
  RigidBodySystem system;
  auto grid = fixture.grid();
  system.synchronize(grid);
  fixture.cells[80 * fixture.w + 60].matId = metal;
  advance(system, fixture, 120, 0);
  const auto states = moving(system);
  assert(states.size() == 1);
  std::cout << "partial phase contact x=" << states[0].x << std::endl;
  assert(states[0].x > 59.3f && states[0].x < 59.6f);
  double volume = 0;
  for (const auto &p : fixture.cells)
    if (p.matId == metal)
      volume += p.volume;
  assert(std::abs(volume - (1. + 1e-8)) < 1e-12);
  assert(fixture.count(metal) == 2 && system.stats().rejectedSteps == 0);
  fixture.cells[80 * fixture.w + 60].matId = water;
  fixture.cells[80 * fixture.w + 60].anchored = false;
  for (auto &p : fixture.cells)
    if (p.matId == metal)
      p.velocityX = .05f;
  advance(system, fixture, 30, 0);
  assert(moving(system)[0].x > 60.5f);
  assert(fixture.count(metal) == 1 && fixture.count(water) == 1);
}
void partialVolumeRefresh() {
  Fixture fixture;
  const int metal = MaterialDB::getInstance().getId("Metal");
  fixture.rect(60, 80, 1, 1, metal, true);
  fixture.rect(56, 80, 1, 1, metal);
  fixture.cells[80 * fixture.w + 56].velocityX = .05f;
  RigidBodySystem system;
  advance(system, fixture, 120, 0);
  assert(moving(system)[0].x < 59.1f);
  fixture.cells[80 * fixture.w + 60].volume = .01f;
  for (auto &p : fixture.cells)
    if (p.matId == metal && !p.anchored)
      p.velocityX = .05f;
  advance(system, fixture, 60, 0);
  assert(moving(system)[0].x > 59.3f && moving(system)[0].x < 59.55f);
  Fixture thin;
  thin.rect(40, 20, 1, 1, metal);
  thin.cells[20 * thin.w + 40].volume = 1e-8f;
  RigidBodySystem falling;
  advance(falling, thin, 30);
  const auto state = moving(falling)[0];
  assert(std::abs(state.y - (20 + 0.5 * 9.81 * .5 * .5 / .08)) < .3);
  assert(std::abs(state.vy - 9.81 * .5 / .08) < .05);
  assert(std::isfinite(state.omega) && state.cells[0].particle.volume == 1e-8f);
}
void separatedPartialCells() {
  Fixture fixture;
  const int ice = MaterialDB::getInstance().getId("Ice");
  fixture.rect(40, 20, 3, 1, ice);
  fixture.cells[20 * fixture.w + 40].volume = .01f;
  fixture.cells[20 * fixture.w + 41].volume = .01f;
  RigidBodySystem system;
  auto grid = fixture.grid();
  system.synchronize(grid);
  assert(system.bodyCount() == 3);
  advance(system, fixture, 10, 0);
  assert(system.bodyCount() == 3 && fixture.count(ice) == 3);
}
void laboratoryWindAndDrag() {
  auto &db = MaterialDB::getInstance();
  const int wood = db.getId("Wood"), wall = db.getId("Wall"), metal = db.getId("Metal");
  Fixture windy, still;
  for (auto *fixture : {&windy, &still}) {
    fixture->rect(48, 80, 4, 20, wood);
    fixture->rect(12, 100, 100, 2, wall, true);
  }
  RigidBodySystem windSystem, stillSystem;
  auto windGrid = windy.grid();
  windGrid.windSpeed = 80;
  auto stillGrid = still.grid();
  for (int tick = 0; tick < 30; ++tick) {
    assert(windSystem.step(windGrid, 1.f / 60, 1));
    assert(stillSystem.step(stillGrid, 1.f / 60, 1));
  }
  double rotation = 0, quiet = 0;
  for (const auto &b : moving(windSystem))
    rotation = std::max(rotation, double(std::abs(b.angle)));
  for (const auto &b : moving(stillSystem))
    quiet = std::max(quiet, double(std::abs(b.angle)));
  std::cout << "wind rotation=" << rotation << " still=" << quiet << std::endl;
  assert(rotation > .2 && quiet < .05 && windy.count(wood) == 80);

  Fixture dragged;
  dragged.rect(30, 30, 4, 4, metal);
  dragged.rect(60, 0, 2, 160, wall, true);
  RigidBodySystem dragSystem;
  auto dragGrid = dragged.grid();
  assert(dragSystem.beginDrag(dragGrid, 30, 30, 20000));
  dragSystem.dragTo(90, 30, 20000);
  assert(dragSystem.step(dragGrid, 1.f / 60, 0));
  const auto first = moving(dragSystem);
  assert(first.size() == 1 && first[0].x < 33);
  for (int tick = 0; tick < 120; ++tick)
    assert(dragSystem.step(dragGrid, 1.f / 60, 0));
  assert(dragged.count(metal) == 16);
  for (const auto &b : moving(dragSystem))
    for (const auto &c : b.cells)
      assert(c.gridIndex % dragged.w < 60);
  assert(dragSystem.isDragging());
  dragSystem.endDrag();
  assert(!dragSystem.isDragging());
  assert(!dragSystem.beginDrag(dragGrid, 60, 30, 20000));
}
void materialImpactFracture() {
  auto &db = MaterialDB::getInstance();
  const int wall = db.getId("Wall");
  auto sample = [&](int material, float speed, bool floor) {
    Fixture fixture;
    fixture.rect(48, 60, 8, 6, material);
    if (floor)
      fixture.rect(10, 76, 108, 2, wall, true);
    for (auto &p : fixture.cells)
      if (p.matId == material)
        p.velocityY = speed / .08f / 60.f;
    RigidBodySystem system;
    advance(system, fixture, 12, 0);
    assert(fixture.count(material) == 48);
    return moving(system).size();
  };
  const auto glass = sample(db.getId("Glass"), 12, true),
             metal = sample(db.getId("Metal"), 12, true);
  const auto slow = sample(db.getId("Glass"), .5f, true),
             free = sample(db.getId("Glass"), 12, false);
  std::cout << "impact pieces glass=" << glass << " metal=" << metal << " slow=" << slow
            << " free=" << free << std::endl;
  assert(glass > 1 && metal == 1 && slow == 1 && free == 1);
}
void submergedShearAndWindCadence() {
  auto &db = MaterialDB::getInstance();
  const int metal = db.getId("Metal"), water = db.getId("Water");
  Fixture fixture;
  fixture.rect(40, 60, 20, 2, metal);
  fixture.rect(40, 59, 20, 1, water);
  fixture.rect(40, 62, 20, 1, water);
  for (auto &p : fixture.cells)
    if (p.matId == metal)
      p.velocityX = .4f;
  auto energy = [&]() {
    std::array<double, 2> result{};
    for (const auto &p : fixture.cells)
      if (p.matId == metal || p.matId == water) {
        const double mass = db.getMaterial(p.matId).density * 1000. * .08 * .08 * p.volume;
        const double vx = p.velocityX * .08 * 60, vy = p.velocityY * .08 * 60;
        result[0] += mass * vx;
        result[1] += .5 * mass * (vx * vx + vy * vy);
      }
    return result;
  };
  const auto before = energy();
  RigidBodySystem system;
  auto grid = fixture.grid();
  assert(system.step(grid, 1.f / 60, 0));
  const auto after = energy();
  const auto body = moving(system);
  assert(body.size() == 1 && body[0].vx < 24 - .01f);
  assert(std::abs(after[0] - before[0]) < before[0] * 1e-5);
  assert(after[1] < before[1]);
  double fluidMomentum = 0;
  for (const auto &p : fixture.cells)
    if (p.matId == water)
      fluidMomentum += p.velocityX;
  assert(fluidMomentum > 0 && fixture.count(water) == 40 && fixture.count(metal) == 40);
  std::cout << "submerged shear momentum_error=" << after[0] - before[0] << " energy=" << before[1]
            << " -> " << after[1] << std::endl;
  auto windSample = [&](int hz) {
    Fixture f;
    f.rect(30, 30, 4, 4, metal);
    auto g = f.grid();
    g.windSpeed = 60;
    RigidBodySystem s;
    for (int i = 0; i < hz / 2; ++i)
      assert(s.step(g, 1.f / hz, 0));
    return moving(s).at(0).x;
  };
  const auto x60 = windSample(60), x120 = windSample(120);
  std::cout << "wind cadence x60=" << x60 << " x120=" << x120 << std::endl;
  assert(std::abs(x60 - x120) < .15);
}
}
void traceMassRemainsDynamic() {
  const int material = MaterialDB::getInstance().getId("Ice");
  float reference = 0;
  for (float volume : {1.f, 1e-20f, 1e-32f, std::numeric_limits<float>::denorm_min()}) {
    Fixture fixture;
    fixture.rect(60, 30, 1, 1, material);
    fixture.cells[30 * fixture.w + 60].volume = volume;
    RigidBodySystem system;
    advance(system, fixture, 30);
    const auto bodies = moving(system);
    assert(bodies.size() == 1 && bodies[0].cells.size() == 1);
    const auto &body = bodies[0];
    assert(std::isfinite(body.x) && std::isfinite(body.y) && std::isfinite(body.vx) &&
           std::isfinite(body.vy) && std::isfinite(body.omega));
    assert(body.cells[0].particle.volume == volume);
    if (volume == 1)
      reference = body.y;
    assert(body.y > 40 && std::abs(body.y - reference) < .01f);
  }
  std::cout << "Trace solid masses retain volume and gravitational acceleration without reciprocal "
               "overflow\n";
}
int main(int argc, char **argv) {
  MaterialDB::getInstance().loadMaterials("");
  MaterialDB::getInstance().loadReactions("");
  if (argc > 1 && std::string(argv[1]) == "--fragments") {
    fragmentation(96);
    return 0;
  }
  std::cout << "fall" << std::endl;
  analyticFall();
  std::cout << "tip" << std::endl;
  tippingAndPayload();
  std::cout << "pile" << std::endl;
  pileAndRemoval();
  std::cout << "save" << std::endl;
  saveState();
  std::cout << "pressure" << std::endl;
  pressureCoupling();
  uniformPressureEquilibrium();
  partialPressureAcceleration();
  pressureReactionMomentum();
  submergedImpactKeepsTracerLocal();
  fragmentation(32);
  damageWithoutGeometryChange();
  movingFragments();
  rotatedRasterCapacity();
  partialPhaseContact();
  partialVolumeRefresh();
  separatedPartialCells();
  laboratoryWindAndDrag();
  materialImpactFracture();
  submergedShearAndWindCadence();
  traceMassRemainsDynamic();
  std::cout << "Production rigid bodies: analytic gravity, tipping, contacts, payload and restore "
               "passed\n";
}
