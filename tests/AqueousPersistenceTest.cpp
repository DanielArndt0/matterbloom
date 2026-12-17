#include "World.h"
#include "TempPaths.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <vector>

namespace {
std::vector<char> readBytes(const std::filesystem::path &path) {
  std::ifstream input(path, std::ios::binary);
  assert(input);
  return {std::istreambuf_iterator<char>(input), {}};
}
void writeBytes(const std::filesystem::path &path, const std::vector<char> &bytes) {
  std::ofstream output(path, std::ios::binary);
  output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  assert(output);
}
}

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  const int water = db.getId("Water"), saltwater = db.getId("Saltwater"), metal = db.getId("Metal");
  World original(64, 64);
  original.createLaboratory(719);
  original.setParticle(32, 30, metal);
  original.getParticleRef(32, 30).anchored = true;
  original.update(World::fixedTimeStep());
  original.setParticle(20, 20, water);
  original.setParticle(21, 20, saltwater);
  auto &first = original.getParticleRef(20, 20);
  first.volume = .4f;
  first.brineFraction = .23f;
  first.velocityX = .17f;
  first.velocityY = -.08f;
  first.secondaryMatId = db.getId("Resin");
  first.secondaryFraction = .25f;
  original.getParticleRef(21, 20).brineFraction = .81f;
  original.changeTemperature(20, 20, .27f);
  const auto snapshot = original.captureSnapshot();
  const auto path = testTempFile("matterbloom-aqueous-v11.mbw");
  const auto legacyPath = testTempFile("matterbloom-aqueous-v10.mbw");
  const auto brokenPath = testTempFile("matterbloom-aqueous-invalid.mbw");
  assert(original.save(path));
  World loaded(128, 128);
  assert(loaded.load(path));
  auto state = loaded.captureSnapshot();
  assert(state.width == 64 && state.height == 64 &&
         state.simulationSteps == snapshot.simulationSteps);
  assert(state.rigidBodies.size() == snapshot.rigidBodies.size() && !state.rigidBodies.empty());
  assert(state.temperature == snapshot.temperature && state.humidity == snapshot.humidity &&
         state.nutrients == snapshot.nutrients);
  for (std::size_t i = 0; i < snapshot.grid.size(); ++i) {
    const auto &a = snapshot.grid[i], &b = state.grid[i];
    assert(a.matId == b.matId && a.volume == b.volume && a.brineFraction == b.brineFraction);
    assert(a.secondaryMatId == b.secondaryMatId && a.secondaryFraction == b.secondaryFraction);
    assert(a.velocityX == b.velocityX && a.velocityY == b.velocityY);
  }
  loaded.setParticle(20, 20, 0);
  loaded.restoreSnapshot(snapshot);
  assert(loaded.getParticle(20, 20).brineFraction == .23f);

  auto bytes = readBytes(path);
  const std::size_t compositionBytes = snapshot.grid.size() * sizeof(float);
  const std::size_t phasesBytes = snapshot.grid.size() * (sizeof(int) + sizeof(float));
  assert(bytes.size() > compositionBytes + phasesBytes &&
         std::string(bytes.data(), 8) == "MBWRLD15");
  const std::size_t electricalBytes = snapshot.grid.size() * sizeof(float) +
                                      2 * sizeof(std::uint32_t) +
                                      snapshot.windField.velocities().size() * 2 * sizeof(float);
  const std::size_t objectBytes =
      snapshot.grid.size() *
          (sizeof(std::uint32_t) + sizeof(std::uint16_t) + sizeof(std::uint8_t)) +
      snapshot.connections.size() * (sizeof(std::uint8_t) + 2 * sizeof(float)) +
      sizeof(std::uint32_t) + 3 * sizeof(int) + 3 * sizeof(float) + sizeof(std::uint32_t);
  const std::size_t phasesOffset =
      bytes.size() - sizeof(std::uint32_t) - objectBytes - electricalBytes - phasesBytes;
  const std::size_t compositionOffset = phasesOffset - compositionBytes;
  const std::size_t firstOffset = compositionOffset + original.getIndex(20, 20) * sizeof(float);
  for (float invalid : {std::numeric_limits<float>::quiet_NaN(), -1.01f, 1.01f}) {
    auto invalidSnapshot = snapshot;
    invalidSnapshot.grid[original.getIndex(20, 20)].brineFraction = invalid;
    loaded.restoreSnapshot(invalidSnapshot);
    assert(loaded.getParticle(20, 20).brineFraction == .23f);
    auto bad = bytes;
    std::memcpy(bad.data() + firstOffset, &invalid, sizeof(invalid));
    writeBytes(brokenPath, bad);
    assert(!loaded.load(brokenPath));
    assert(loaded.getParticle(20, 20).brineFraction == .23f);
    assert(loaded.getSimulationSteps() == snapshot.simulationSteps);
  }
  const std::size_t secondaryOffset =
      phasesOffset + original.getIndex(20, 20) * (sizeof(int) + sizeof(float));
  for (const auto invalid : {std::pair<int, float>{db.getId("Resin"), .51f},
                             {db.getId("Resin"), -.1f},
                             {db.getId("Resin"), std::numeric_limits<float>::quiet_NaN()},
                             {water, .25f},
                             {metal, .25f},
                             {255, .25f},
                             {0, .25f}}) {
    auto invalidSnapshot = snapshot;
    auto &particle = invalidSnapshot.grid[original.getIndex(20, 20)];
    particle.secondaryMatId = invalid.first;
    particle.secondaryFraction = invalid.second;
    loaded.restoreSnapshot(invalidSnapshot);
    assert(loaded.getParticle(20, 20).secondaryMatId == db.getId("Resin"));
    assert(loaded.getParticle(20, 20).secondaryFraction == .25f);
    auto bad = bytes;
    std::memcpy(bad.data() + secondaryOffset, &invalid.first, sizeof(int));
    std::memcpy(bad.data() + secondaryOffset + sizeof(int), &invalid.second, sizeof(float));
    writeBytes(brokenPath, bad);
    assert(!loaded.load(brokenPath));
    assert(loaded.getParticle(20, 20).secondaryFraction == .25f);
  }
  auto truncated = bytes;
  truncated.pop_back();
  writeBytes(brokenPath, truncated);
  assert(!loaded.load(brokenPath));
  assert(loaded.getParticle(20, 20).brineFraction == .23f);

  bytes.resize(phasesOffset);
  bytes[7] = '1';
  writeBytes(legacyPath, bytes);
  assert(loaded.load(legacyPath));
  assert(loaded.getParticle(20, 20).brineFraction == .23f);
  assert(loaded.getParticle(20, 20).secondaryMatId == 0 &&
         loaded.getParticle(20, 20).secondaryFraction == 0);
  bytes.resize(compositionOffset);
  bytes[7] = '0';
  writeBytes(legacyPath, bytes);
  assert(loaded.load(legacyPath));
  state = loaded.captureSnapshot();
  assert(state.simulationSteps == snapshot.simulationSteps);
  assert(state.rigidBodies.size() == snapshot.rigidBodies.size());
  assert(state.temperature == snapshot.temperature);
  assert(loaded.getParticle(20, 20).matId == water &&
         loaded.getParticle(21, 20).matId == saltwater);
  assert(loaded.getParticle(20, 20).brineFraction == -1.f &&
         loaded.getParticle(21, 20).brineFraction == -1.f);
  assert(loaded.getParticle(20, 20).volume == .4f && loaded.getParticle(20, 20).velocityX == .17f);
  for (const auto &file : {path, legacyPath, brokenPath})
    std::filesystem::remove(file);
  std::cout << "Two-phase composition save/snapshot, v11/v10 migration, body/clock retention and "
               "atomic invalid load passed\n";
}
