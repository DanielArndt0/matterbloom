#include "World.h"
#include "TempPaths.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iterator>
#include <iostream>

namespace {
int count(const World &world, int material) {
  int result = 0;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x)
      result += world.getParticle(x, y).matId == material;
  return result;
}
void samePose(const World &a, const World &b) {
  const auto aa = a.getRigidBodies().exportState(), bb = b.getRigidBodies().exportState();
  assert(aa.size() == bb.size());
  for (std::size_t i = 0; i < aa.size(); ++i) {
    assert(aa[i].id == bb[i].id && aa[i].cells.size() == bb[i].cells.size());
    assert(std::abs(aa[i].x - bb[i].x) < 1e-4f && std::abs(aa[i].y - bb[i].y) < 1e-4f);
    assert(std::abs(aa[i].angle - bb[i].angle) < 1e-4f);
    assert(std::abs(aa[i].vx - bb[i].vx) < 1e-4f && std::abs(aa[i].vy - bb[i].vy) < 1e-4f);
    assert(std::abs(aa[i].omega - bb[i].omega) < 1e-4f);
  }
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  const int metal = db.getId("Metal");
  World original(128, 128);
  original.automaticWeather = false;
  original.dayNightEnabled = false;
  original.wind = 0;
  for (int y = 20; y < 24; ++y)
    for (int x = 50; x < 58; ++x)
      original.setParticle(x, y, metal);
  original.getParticleRef(50, 20).velocityY = 0.08f;
  original.getParticleRef(51, 21).age = 87;
  original.getParticleRef(51, 21).color = sf::Color(101, 72, 183);
  original.changeTemperature(51, 21, .37f);
  for (int n = 0; n < 20; ++n)
    original.update(World::fixedTimeStep());
  original.update(World::fixedTimeStep() * .5f);
  const auto snapshot = original.captureSnapshot();
  const auto path = testTempFile("matterbloom-continuous-v10.mbw");
  assert(original.save(path));
  World loaded(64, 64);
  assert(loaded.load(path));
  samePose(original, loaded);
  assert(loaded.getSimulationSteps() == original.getSimulationSteps());
  assert(loaded.captureSnapshot().pendingSimulationSeconds == snapshot.pendingSimulationSeconds);
  int aged = 0;
  for (const auto &p : loaded.captureSnapshot().grid)
    if (p.matId == metal && p.age == 87) {
      ++aged;
      assert(p.color.r == 101 && p.color.g == 72 && p.color.b == 183);
    }
  assert(aged == 1 && count(loaded, metal) == 32);
  for (int n = 0; n < 20; ++n) {
    original.update(World::fixedTimeStep());
    loaded.update(World::fixedTimeStep());
  }
  samePose(original, loaded);
  original.restoreSnapshot(snapshot);
  loaded.restoreSnapshot(snapshot);
  samePose(original, loaded);
  auto bad = snapshot;
  bad.rigidBodies[0].cells[1].gridIndex = bad.rigidBodies[0].cells[0].gridIndex;
  loaded.restoreSnapshot(bad);
  samePose(original, loaded);
  const int erased = snapshot.rigidBodies[0].cells[0].gridIndex;
  original.setParticle(erased % 128, erased / 128, 0);
  assert(original.save(path));
  assert(loaded.load(path));
  assert(count(loaded, metal) == 31);
  for (int n = 0; n < 12; ++n)
    loaded.update(World::fixedTimeStep());
  assert(count(loaded, metal) == 31);
  std::ifstream input(path, std::ios::binary);
  std::vector<char> bytes((std::istreambuf_iterator<char>(input)), {});
  input.close();
  const auto corrupt = testTempFile("matterbloom-continuous-truncated.mbw");
  std::ofstream broken(corrupt, std::ios::binary);
  broken.write(bytes.data(), static_cast<std::streamsize>(bytes.size() - 1));
  broken.close();
  const auto oldTime = loaded.elapsedTime;
  const auto oldSteps = loaded.getSimulationSteps();
  assert(!loaded.load(corrupt));
  assert(loaded.elapsedTime == oldTime && loaded.getSimulationSteps() == oldSteps &&
         count(loaded, metal) == 31);

  World legacy(64, 64);
  legacy.setParticle(10, 10, metal);
  legacy.getParticleRef(10, 10).velocityX = 2.0f;
  assert(legacy.save(path));
  std::ifstream legacyInput(path, std::ios::binary);
  bytes.assign(std::istreambuf_iterator<char>(legacyInput), {});
  legacyInput.close();
  const std::size_t v9size = 84 + 58 * 64 * 64 + 8 * ((64 + 15) / 16) + 8;
  assert(bytes.size() > v9size);
  bytes.resize(v9size);
  const std::string signature = "MBWORLD9";
  std::copy(signature.begin(), signature.end(), bytes.begin());
  std::ofstream older(path, std::ios::binary);
  older.write(bytes.data(), bytes.size());
  older.close();
  assert(loaded.load(path));
  assert(loaded.getParticle(10, 10).matId == metal);
  assert(loaded.getParticle(10, 10).velocityX == 1.0f);
  std::filesystem::remove(path);
  std::filesystem::remove(corrupt);
  std::cout << "Continuous body saves, fields, edit-before-save, undo, v9 migration and invalid "
               "input passed\n";
  return 0;
}
