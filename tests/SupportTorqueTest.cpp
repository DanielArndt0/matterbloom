#include "World.h"
#include "PhysicsObservations.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
struct Result {
  double x = 0, y = 0, xy = 0;
  int count = 0;
};
Result run(int hz, bool centered, bool anchored, bool left = false) {
  std::srand(9411);
  auto &db = MaterialDB::getInstance();
  const int beam = db.getId("Metal"), support = db.getId("Wall");
  World world(96, 96);
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.wind = 0;
  for (int x = 40; x < 48; ++x)
    for (int y = 30; y < 32; ++y) {
      world.setParticle(x, y, beam);
      world.getParticleRef(x, y).anchored = anchored;
    }
  const int first = centered ? 43 : left ? 47 : 40;
  const int last = centered ? 44 : first;
  for (int x = first; x <= last; ++x)
    for (int y = 32; y < 90; ++y) {
      world.setParticle(x, y, support);
      world.getParticleRef(x, y).anchored = true;
    }
  bool tilted = false;
  for (int n = 0; n < hz; ++n) {
    world.update(1.0f / hz);
    const auto cells = physics_test::points(world, beam);
    double sx = 0, sy = 0, sxy = 0;
    for (const auto &cell : cells) {
      sx += cell.x;
      sy += cell.y;
      sxy += cell.x * cell.y;
    }
    const double covariance = sxy / 16.0 - (sx / 16.0) * (sy / 16.0);
    tilted |= sy / 16.0 > 31.0 && (left ? covariance < -0.1 : covariance > 0.1);
  }
  Result result;
  std::vector<std::pair<double, double>> positions;
  for (const auto &p : physics_test::points(world, beam)) {
    ++result.count;
    positions.push_back({p.x, p.y});
    result.x += p.x;
    result.y += p.y;
    result.xy += (p.x - 43.5) * (p.y - 30.5);
    assert(std::isfinite(p.vx) && std::isfinite(p.vy));
    assert(p.volume == 1.0f && p.damage == 0.0f);
  }
  assert(result.count == 16);
  std::vector<double> expectedDistances, actualDistances;
  for (int a = 0; a < 16; ++a)
    for (int b = a + 1; b < 16; ++b) {
      const int dx = a % 8 - b % 8, dy = a / 8 - b / 8;
      expectedDistances.push_back(dx * dx + dy * dy);
      const double px = positions[a].first - positions[b].first;
      const double py = positions[a].second - positions[b].second;
      actualDistances.push_back(px * px + py * py);
    }
  std::sort(expectedDistances.begin(), expectedDistances.end());
  std::sort(actualDistances.begin(), actualDistances.end());
  for (std::size_t i = 0; i < expectedDistances.size(); ++i)
    assert(std::abs(expectedDistances[i] - actualDistances[i]) < .001);
  if (centered || anchored) {
    assert(std::abs(result.y / 16 - 30.5) < 0.25);
    assert(std::abs(result.xy) < 0.1);
  } else {
    assert(tilted);
  }
  return result;
}

Result longRun(int hz, int beamWidth, int ticks, int beamHeight, bool release = false) {
  std::srand(9411);
  auto &db = MaterialDB::getInstance();
  const int material = db.getId("Metal"), support = db.getId("Wall");
  World world(128, 160);
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.wind = 0;
  for (int y = 30; y < 30 + beamHeight; ++y)
    for (int x = 40; x < 40 + beamWidth; ++x)
      world.setParticle(x, y, material);
  for (int y = 30 + beamHeight; y < 150; ++y) {
    world.setParticle(40, y, support);
    world.getParticleRef(40, y).anchored = true;
  }
  for (int n = 0; n < ticks * hz / 60; ++n) {
    if (release && n == hz / 10)
      for (int y = 30 + beamHeight; y < 150; ++y)
        world.setParticle(40, y, 0);
    world.update(1.0f / hz);
  }
  Result result;
  std::vector<std::pair<double, double>> positions;
  for (const auto &p : physics_test::points(world, material)) {
    assert(p.damage == 0 && p.volume == 1);
    positions.push_back({p.x, p.y});
    ++result.count;
    result.x += positions.back().first;
    result.y += positions.back().second;
    result.xy += positions.back().first * positions.back().second;
  }
  assert(result.count == beamWidth * beamHeight);
  assert(result.y / result.count > 30 + (beamHeight - 1) * .5 + .5);
  std::vector<double> expected, actual;
  for (int a = 0; a < result.count; ++a)
    for (int b = a + 1; b < result.count; ++b) {
      const int dx = a % beamWidth - b % beamWidth, dy = a / beamWidth - b / beamWidth;
      expected.push_back(dx * dx + dy * dy);
      const double px = positions[a].first - positions[b].first;
      const double py = positions[a].second - positions[b].second;
      actual.push_back(px * px + py * py);
    }
  std::sort(expected.begin(), expected.end());
  std::sort(actual.begin(), actual.end());
  for (std::size_t i = 0; i < expected.size(); ++i)
    assert(std::abs(expected[i] - actual[i]) < .005);
  if (release) {
    double angularMomentum = 0;
    const double cx = result.x / result.count, cy = result.y / result.count;
    for (const auto &p : physics_test::points(world, material))
      angularMomentum += (p.x - cx) * p.vy - (p.y - cy) * p.vx;
    assert(std::abs(angularMomentum) > .01);
  }
  return result;
}

void floorContact(int hz, int beamWidth, int beamHeight, int supportWidth = 1) {
  auto &db = MaterialDB::getInstance();
  const int beam = db.getId("Metal"), wall = db.getId("Wall");
  World world(96, 96);
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.wind = 0;
  for (int y = 30; y < 30 + beamHeight; ++y)
    for (int x = 40; x < 40 + beamWidth; ++x)
      world.setParticle(x, y, beam);
  for (int y = 30 + beamHeight; y < 70; ++y) {
    for (int x = 40; x < 40 + supportWidth; ++x) {
      world.setParticle(x, y, wall);
      world.getParticleRef(x, y).anchored = true;
    }
  }
  for (int x = 0; x < 96; ++x) {
    world.setParticle(x, 70, wall);
    world.getParticleRef(x, 70).anchored = true;
  }
  for (int step = 0; step < hz * 4; ++step)
    world.update(1.0f / hz);
  double bottom = 0;
  int count = 0;
  for (const auto &p : physics_test::points(world, beam)) {
    ++count;
    bottom =
        std::max(bottom, p.y + .5 * (std::abs(std::cos(p.angle)) + std::abs(std::sin(p.angle))));
    assert(p.y < 70);
  }
  assert(count == beamWidth * beamHeight);
  const double gap = 69.5 - bottom;
  std::cout << "floor contact hz=" << hz << " shape=" << beamWidth << 'x' << beamHeight
            << " gap=" << gap << std::endl;

  assert(gap >= -0.10 && gap <= 0.35);
}

void offCenterImpulse(int hz) {
  auto &db = MaterialDB::getInstance();
  const int metal = db.getId("Metal");
  World world(128, 160);
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.wind = 0;
  for (int y = 30; y < 34; ++y)
    for (int x = 40; x < 48; ++x)
      world.setParticle(x, y, metal);
  world.applyForce(40, 31, 2.0f, 0.3f, World::ForceMode::Launch, 0.0f, 1.0f);
  for (int tick = 0; tick < hz / 10; ++tick)
    world.update(1.0f / hz);
  double x = 0, y = 0, xy = 0;
  int count = 0;
  for (const auto &p : physics_test::points(world, metal)) {
    const double px = p.x, py = p.y;
    x += px;
    y += py;
    xy += px * py;
    ++count;
  }
  assert(count == 32);
  assert(xy / count - (x / count) * (y / count) < -0.01);
}
}
int main() {
  MaterialDB::getInstance().loadMaterials("");
  MaterialDB::getInstance().loadReactions("");
  for (bool centered : {false, true})
    for (bool anchored : {false, true})
      for (bool left : {false, true}) {
        const auto reference = run(60, centered, anchored, left);
        for (int hz : {30, 120}) {
          const auto actual = run(hz, centered, anchored, left);
          assert(actual.x == reference.x && actual.y == reference.y && actual.xy == reference.xy);
        }
      }
  for (int width : {8, 20})
    for (int height : width == 8 ? std::vector<int>{2} : std::vector<int>{4, 10})
      for (int ticks : {30, 60}) {
        const auto reference = longRun(60, width, ticks, height);
        for (int hz : {30, 120}) {
          const auto actual = longRun(hz, width, ticks, height);
          assert(actual.x == reference.x && actual.y == reference.y && actual.xy == reference.xy);
        }
      }
  for (int width : {8, 20}) {
    const auto reference = longRun(60, width, 30, width == 8 ? 2 : 10, true);
    for (int hz : {30, 120}) {
      const auto actual = longRun(hz, width, 30, width == 8 ? 2 : 10, true);
      assert(actual.x == reference.x && actual.y == reference.y && actual.xy == reference.xy);
    }
  }
  for (int hz : {30, 60, 120})
    for (int support : {1, 2})
      for (const auto &shape : {std::pair<int, int>{8, 2}, {20, 4}, {20, 10}})
        floorContact(hz, shape.first, shape.second, support);
  for (int hz : {30, 60, 120})
    offCenterImpulse(hz);
  std::cout << "Support torque: 8x2 beams tip both ways, balanced/anchored beams rest, mass and "
               "schedules preserved\n";
}
