#include "World.h"
#include "SimulationTuning.h"
#include "TempPaths.h"
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <vector>

namespace {

struct Digest {
  std::uint64_t value = 14695981039346656037ull;
  void add(std::uint32_t v) {
    for (int b = 0; b < 4; ++b) {
      value ^= (v >> (b * 8)) & 255u;
      value *= 1099511628211ull;
    }
  }
  void real(float v) {
    std::uint32_t bits;
    std::memcpy(&bits, &v, sizeof(bits));
    add(bits);
  }
};

std::uint64_t stateDigest(const World &world) {
  const auto state = world.captureSnapshot();
  Digest h;
  h.real(state.elapsedTime);
  h.real(state.timeOfDay);
  h.real(state.daylight);
  h.add(static_cast<std::uint32_t>(state.reactions));
  for (const auto &p : state.grid) {
    h.add(p.matId);
    h.add(p.age);
    h.real(p.lifetime_counter);
    h.add(p.burnResidue);
    h.real(p.volume);
    h.add(p.species);
    h.real(p.velocityX);
    h.real(p.velocityY);
    h.real(p.subcellX);
    h.real(p.subcellY);
    h.real(p.damage);
    h.add(p.anchored);
    h.add(p.updated_this_frame);
  }
  for (const auto *field : {&state.temperature, &state.humidity, &state.nutrients, &state.soilWater,
                            &state.atmosphericVapor, &state.atmosphericCloud})
    for (float v : *field)
      h.real(v);
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x)
      h.real(world.getPressure(x, y));
  for (const auto &body : world.getRigidBodies().exportState()) {
    h.add(static_cast<std::uint32_t>(body.id));
    h.add(static_cast<std::uint32_t>(body.id >> 32));
    h.real(body.x);
    h.real(body.y);
    h.real(body.angle);
    h.real(body.vx);
    h.real(body.vy);
    h.real(body.omega);
    for (const auto &cell : body.cells) {
      h.real(cell.localX);
      h.real(cell.localY);
      h.add(static_cast<std::uint32_t>(cell.gridIndex));
      h.add(static_cast<std::uint32_t>(cell.particle.matId));
      h.real(cell.particle.volume);
    }
  }
  return h.value;
}

void arrange(World &world, int scenario) {
  auto &db = MaterialDB::getInstance();
  world.automaticWeather = false;
  world.wind = 0.0f;
  for (int x = 0; x < world.getWidth(); ++x) {
    world.setParticle(x, 94, db.getId("Wall"));
    world.getParticleRef(x, 94).anchored = true;
  }
  if (scenario == 0) {

    world.setParticle(48, 83, db.getId("Granite"));
  } else if (scenario == 1) {

    for (int y = 12; y < 22; ++y)
      for (int x = 38; x < 58; ++x)
        world.setParticle(x, y, db.getId("Concrete"));
  } else if (scenario == 2) {
    for (int y = 10; y < 14; ++y)
      for (int x = 40; x < 48; ++x)
        world.setParticle(x, y, db.getId("Gravel"));
  } else {
    for (int y = 12; y < 18; ++y)
      for (int x = 32; x < 56; ++x)
        world.setParticle(x, y, db.getId("Water"));
    World::Emitter source;
    source.x = 25;
    source.y = 25;
    source.materialId = db.getId("Water");
    source.mode = World::ForceMode::Launch;
    source.intensity = 0.5f;
    source.directionX = 1.0f;
    assert(world.installEmitter(source));
  }
}

std::vector<std::uint64_t> trajectory(int scenario, int hz) {
  std::srand(81573);
  World world(96, 96);
  arrange(world, scenario);
  const auto initialParticles = world.getStats().particles;
  std::vector<std::uint64_t> checkpoints;
  for (int frame = 0; frame < 300; ++frame) {
    const int rates[] = {30, 120, 60};
    const int currentHz = hz == 0 ? rates[(frame / 30) % 3] : hz;
    for (int i = 0; i < currentHz / 30; ++i)
      world.update(1.0f / currentHz);
    checkpoints.push_back(stateDigest(world));
    if (scenario != 3)
      assert(world.getStats().particles == initialParticles);
  }
  assert(std::abs(world.elapsedTime - 10.0f) < 0.001f);
  assert(world.getSimulationSteps() == 600);
  return checkpoints;
}

void lifecycle() {
  World world(96, 96);
  const auto initial = stateDigest(world);
  for (float dt : {0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN(),
                   std::numeric_limits<float>::infinity()}) {
    world.update(dt);
    assert(stateDigest(world) == initial);
  }
  world.update(1.0f / 120.0f);
  assert(stateDigest(world) == initial);
  assert(world.getSimulationSteps() == 0);
  world.clear();
  const auto cleared = stateDigest(world);
  world.update(1.0f / 120.0f);
  assert(stateDigest(world) == cleared);
  world.resize(96, 96);
  const auto resized = stateDigest(world);
  world.update(1.0f / 120.0f);
  assert(stateDigest(world) == resized);
  assert(world.getSimulationSteps() == 0);

  const auto halfStep = world.captureSnapshot();
  world.update(1.0f / 120.0f);
  assert(world.elapsedTime > halfStep.elapsedTime);
  world.restoreSnapshot(halfStep);
  world.update(1.0f / 120.0f);
  assert(world.elapsedTime > halfStep.elapsedTime);
  const auto path = testTempFile("matterbloom-fixed-step.mbw");
  assert(world.save(path));
  world.update(1.0f / 120.0f);
  assert(world.load(path));
  const auto loaded = stateDigest(world);
  world.update(1.0f / 120.0f);
  assert(stateDigest(world) == loaded);

  const auto stepsBeforeN = world.getSimulationSteps();
  world.update(World::fixedTimeStep());
  assert(world.getSimulationSteps() == stepsBeforeN + 1);
  world.clear();
  world.update(1.0f / 120.0f);
  const auto fractional = world.captureSnapshot();
  assert(std::abs(fractional.pendingSimulationSeconds - 1.0 / 120.0) < 1e-8);
  assert(world.save(path));
  world.update(1.0f / 120.0f);
  assert(world.load(path));
  assert(world.getSimulationSteps() == fractional.simulationSteps);
  assert(world.captureSnapshot().pendingSimulationSeconds == fractional.pendingSimulationSeconds);
  world.update(1.0f / 120.0f);
  assert(world.getSimulationSteps() == fractional.simulationSteps + 1);
  std::filesystem::remove(path);
}

void renderPacing() {
  for (int fps : {30, 60, 120})
    for (int hz : {30, 60, 120}) {
      SimulationTuning tuning;
      tuning.physicsHz = hz;
      SimulationPacer pacer;
      World world(64, 64);
      world.automaticWeather = false;
      for (int frame = 0; frame < fps * 10; ++frame) {
        pacer.push(1.0f / fps, tuning);
        int steps = 0;
        while (pacer.ready(tuning) && steps < tuning.maxUpdatesPerFrame) {
          world.update(tuning.timeStep());
          pacer.consume(tuning);
          ++steps;
        }
      }
      assert(std::abs(world.elapsedTime + world.captureSnapshot().pendingSimulationSeconds +
                      pacer.debt - 10.0) < 0.001);
      while (pacer.ready(tuning)) {
        int steps = 0;
        while (pacer.ready(tuning) && steps < tuning.maxUpdatesPerFrame) {
          world.update(tuning.timeStep());
          pacer.consume(tuning);
          ++steps;
        }
      }
      assert(std::abs(world.elapsedTime - 10.0f) < 0.001f);
      assert(world.getSimulationSteps() == 600);
    }
}
}

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  for (int scene = 0; scene < 4; ++scene) {
    const auto reference = trajectory(scene, 60);
    for (int hz : {30, 120, 0}) {
      const auto actual = trajectory(scene, hz);
      for (std::size_t i = 0; i < reference.size(); ++i) {
        if (actual[i] != reference[i])
          std::cerr << "Temporal divergence scene=" << scene << " hz=" << hz
                    << " checkpoint=" << i + 1 << "/30s\n";
        assert(actual[i] == reference[i]);
      }
    }
  }
  lifecycle();
  renderPacing();
  std::cout << "Fixed-step trajectories, mass, fields, lifecycle and FPS pacing passed\n";
}
