#include "World.h"
#include "PhysicsObservations.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

namespace {
constexpr int left = 100, top = 20, bodyWidth = 20, bodyHeight = 10;
constexpr int durationSteps = 30;

struct Observation {
  int count = 0, minX = 512, maxX = 0, minY = 512, maxY = 0;
  float velocityY = 0.0f;
  double centerY = 0.0;
  std::uint64_t hash = 14695981039346656037ull;
  void add(std::uint32_t value) {
    hash ^= value;
    hash *= 1099511628211ull;
  }
  void real(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    add(bits);
  }
};

Observation observe(const World &world, int material) {
  Observation result;

  for (int y = 10; y < 160; ++y)
    for (int x = 90; x < 130; ++x) {
      const auto p = world.getParticle(x, y);
      if (!p.matId)
        continue;
      assert(p.matId == material);
      ++result.count;
      result.minX = std::min(result.minX, x);
      result.maxX = std::max(result.maxX, x);
      result.minY = std::min(result.minY, y);
      result.maxY = std::max(result.maxY, y);
      result.add(x);
      result.add(y);
      result.add(p.matId);
      result.real(p.volume);
      result.real(p.velocityX);
      result.real(p.velocityY);
      result.real(p.subcellX);
      result.real(p.subcellY);
      result.real(p.damage);
      assert(p.damage == 0.0f && p.volume == 1.0f && !p.anchored);
    }
  assert(result.count == bodyWidth * bodyHeight);
  assert(result.minX == left && result.maxX == left + bodyWidth - 1);
  assert(result.maxY - result.minY == bodyHeight - 1);
  const auto points = physics_test::points(world, material);
  assert(points.size() == bodyWidth * bodyHeight);
  for (const auto &point : points) {
    result.centerY += point.y / points.size();
    result.velocityY += static_cast<float>(point.vy / points.size());
    result.real(static_cast<float>(point.x));
    result.real(static_cast<float>(point.y));
  }
  return result;
}

std::vector<Observation> trajectory(int width, int height, int material, int hz) {
  std::srand(81574);
  World world(width, height);
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.wind = 0.0f;
  world.setGravityScale(0.70f);
  for (int y = top; y < top + bodyHeight; ++y)
    for (int x = left; x < left + bodyWidth; ++x)
      world.setParticle(x, y, material);
  std::vector<Observation> result;
  result.push_back(observe(world, material));

  for (int submitted = 0; submitted < hz / 2; ++submitted) {
    world.update(1.0f / static_cast<float>(hz));
    if (hz == 120 && submitted % 2 == 0)
      continue;
    result.push_back(observe(world, material));
  }
  assert(world.getSimulationSteps() == durationSteps);
  assert(std::abs(world.elapsedTime - 0.5f) < 0.00001f);

  assert(world.getStats().particles == bodyWidth * bodyHeight);
  int materialCount = 0;
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x)
      materialCount += world.getParticle(x, y).matId == material;
  assert(materialCount == bodyWidth * bodyHeight);
  return result;
}
}

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  for (const char *name : {"Granite", "Stone", "Concrete", "Metal", "Brick", "Glass"}) {
    const int material = db.getId(name);
    assert(material > 0);
    const auto reference = trajectory(512, 512, material, 60);
    std::cout << name << " reference512 y2=" << reference[2].minY << " y12=" << reference[12].minY
              << " y30=" << reference[30].minY << " vy30=" << reference[30].velocityY << std::endl;
    const double acceleration = 9.81 * 0.70 / RigidBodySystem::cellMeters();
    const double mass = db.getMaterial(material).density * 1000. * bodyWidth * bodyHeight *
                        std::pow(RigidBodySystem::cellMeters(), 2);
    const double terminal = std::sqrt(2 * mass * 9.81 * .70 /
                                      (1.225 * 1.2 * bodyWidth * RigidBodySystem::cellMeters())) /
                            RigidBodySystem::cellMeters();
    const double initialY = top + (bodyHeight - 1) * 0.5;
    for (std::size_t step = 0; step < reference.size(); ++step) {
      const double seconds = step / 60.0;
      const double expected = initialY + 0.5 * acceleration * seconds * seconds;
      const double integrationError = acceleration * seconds / 480.0 + 0.001;
      assert(std::abs(reference[step].centerY - expected) <= integrationError);
      assert(std::abs(reference[step].velocityY -
                      terminal * std::tanh(acceleration * seconds / terminal)) < 0.002);
    }
    for (int hz : {60, 30, 120})
      for (bool large : {false, true}) {
        const auto actual = trajectory(large ? 1024 : 512, large ? 768 : 512, material, hz);
        for (std::size_t i = 0; i < actual.size(); ++i) {
          const std::size_t physicalStep = i * (hz == 30 ? 2 : 1);
          if (actual[i].hash != reference[physicalStep].hash)
            std::cerr << "Structural cadence divergence material=" << name
                      << " world=" << (large ? "1024x768" : "512x512") << " hz=" << hz
                      << " step=" << physicalStep << " expectedY=" << reference[physicalStep].minY
                      << " actualY=" << actual[i].minY << std::endl;
          assert(actual[i].hash == reference[physicalStep].hash);
        }
      }
  }
  std::cout
      << "Structural cadence, shape, mass and motion match across world sizes and schedules\n";
}
