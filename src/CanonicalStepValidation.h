#pragma once
#include "World.h"
#include "SimulationTuning.h"
#include <chrono>
#include <cmath>
#include <cstring>
#include <ostream>
#include <stdexcept>

namespace CanonicalStepValidation {
inline void require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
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

inline std::uint64_t stateDigest(const World &world) {
  const auto state = world.captureSnapshot();
  Digest h;
  h.real(state.elapsedTime);
  h.real(state.timeOfDay);
  h.real(state.daylight);
  h.add(static_cast<std::uint32_t>(state.reactions));
  const auto particle = [&](const Particle &p) {
    h.add(p.matId);
    h.add(p.age);
    h.real(p.lifetime_counter);
    h.add(p.burnResidue);
    h.real(p.volume);
    h.real(p.brineFraction);
    h.add(p.secondaryMatId);
    h.real(p.secondaryFraction);
    h.add(p.species);
    h.real(p.velocityX);
    h.real(p.velocityY);
    h.real(p.subcellX);
    h.real(p.subcellY);
    h.real(p.damage);
    h.real(p.electricCharge);
    h.add(p.anchored);
    h.add(p.updated_this_frame);
    h.add(p.assemblyId);
    h.add(p.partId);
    h.add(p.tissue);
    h.add(p.color.r);
    h.add(p.color.g);
    h.add(p.color.b);
    h.add(p.color.a);
  };
  for (const auto &p : state.grid)
    particle(p);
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
      particle(cell.particle);
      for (const auto *field :
           {&cell.temperature, &cell.humidity, &cell.nutrients, &cell.soilWater})
        for (float value : *field)
          h.real(value);
    }
  }
  return h.value;
}

inline void arrange(World &world) {
  world.createPhysicsExperiment(1, 719);
  const int metal = MaterialDB::getInstance().getId("Metal");
  for (int y = 10; y < 14; ++y)
    for (int x = 28; x < 34; ++x)
      world.setParticle(x, y, metal);
  World::Emitter source;
  source.x = 25;
  source.y = 18;
  source.materialId = MaterialDB::getInstance().getId("Water");
  source.mode = World::ForceMode::Launch;
  source.intensity = .5f;
  require(world.installEmitter(source), "emitter installation failed");
}
inline void drivenStep(World &world) {
  world.applyForce(30, 42, 12, .05f, World::ForceMode::Fan, 1, 0);
  world.advanceFixedStep();
}
inline void run(std::ostream &out) {
  using Clock = std::chrono::steady_clock;
  World legacy(96, 96);
  arrange(legacy);
  legacy.update(1.f / 20);
  require(legacy.getSimulationSteps() == 3, "legacy reproduction must execute three steps");
  World exact(96, 96);
  arrange(exact);
  SimulationTuning settings;
  settings.physicsHz = 20;
  SimulationPacer pacer;
  pacer.push(.05f, settings);
  out << "frame,physical_steps,debt_seconds,simulation_ms\n";
  for (int frame = 0; frame < 3; ++frame) {
    require(pacer.readyCanonical(settings), "admitted batch lost");
    const auto before = exact.getSimulationSteps();
    const auto start = Clock::now();
    exact.advanceFixedStep();
    pacer.consumeCanonical();
    out << frame << ',' << exact.getSimulationSteps() - before << ',' << pacer.debt << ','
        << std::chrono::duration<double, std::milli>(Clock::now() - start).count() << '\n';
    require(exact.getSimulationSteps() == before + 1, "quota one must execute exactly one step");
  }
  require(!pacer.readyCanonical(settings), "batch did not drain");
  require(stateDigest(exact) == stateDigest(legacy), "batch partition changed physical state");
  for (int fps : {30, 60, 120})
    for (int hz : {20, 30, 60, 120}) {
      World world(96, 96);
      arrange(world);
      pacer.reset();
      settings.physicsHz = hz;
      for (int frame = 0; frame < fps; ++frame) {
        pacer.push(1.f / fps, settings);
        if (pacer.readyCanonical(settings)) {
          drivenStep(world);
          pacer.consumeCanonical();
        }
      }
      while (pacer.readyCanonical(settings)) {
        drivenStep(world);
        pacer.consumeCanonical();
      }
      World reference(96, 96);
      arrange(reference);
      for (int step = 0; step < 60; ++step)
        drivenStep(reference);
      require(world.getSimulationSteps() == 60, "FPS or Hz changed elapsed time");
      require(stateDigest(world) == stateDigest(reference), "FPS or Hz changed material or fields");
      require(std::abs(pacer.debt) < 1e-6, "pending time lost");
    }
  for (double cost : {6., 12.}) {
    World world(96, 96);
    arrange(world);
    pacer.reset();
    settings.physicsHz = 20;
    pacer.push(.05f, settings);
    int count = 0;
    double used = 0;
    while (pacer.readyCanonical(settings) && count < 8 && (count == 0 || used < 10)) {
      world.advanceFixedStep();
      pacer.consumeCanonical();
      ++count;
      used += cost;
    }
    require(count == (cost == 6 ? 2 : 1), "budget not checked between complete ticks");
    require(std::abs(pacer.debt + count / 60. - .05) < 1e-7, "budget discarded debt");
    const auto paused = stateDigest(world);
    const double debt = pacer.debt;
    require(stateDigest(world) == paused && pacer.debt == debt, "pause changed state");
  }
  out << "Canonical batch parity, 12 FPS/Hz trajectories, quotas and virtual CPU budgets passed\n";
}
}
