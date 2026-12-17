#include "World.h"
#include "TempPaths.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  World original(128, 128);
  original.createLaboratory(621);
  assert(original.spawnHuman(64, 15));
  assert(original.fireWeapon(12, 85, 1, 0, ProjectileSystem::Weapon::Pistol));
  original.electrify(64, 30, 8, 100);
  auto injured = original.captureSnapshot();
  assert(injured.humans.size() == 1);
  injured.humans[0].blood = .63f;
  injured.humans[0].pain = .42f;
  injured.humans[0].oxygen = .74f;
  injured.humans[0].shock = .19f;
  injured.humans[0].chemicalEnergyJ = 12345;
  injured.humans[0].excitationEnergyJ = 321;
  original.restoreSnapshot(injured);
  const auto snapshot = original.captureSnapshot();
  assert(!snapshot.connections.empty() && !snapshot.projectiles.projectiles.empty());
  int tagged = 0, bones = 0;
  for (const auto &p : snapshot.grid) {
    tagged += p.assemblyId > 0;
    bones += p.tissue == 2;
  }
  assert(tagged > 100 && bones > 0);
  const auto path = testTempFile("objects-v15.mbw"), badPath = testTempFile("objects-invalid.mbw");
  const auto legacyPath = testTempFile("objects-v14.mbw");
  assert(original.save(path));
  World loaded(64, 64);
  assert(loaded.load(path));
  const auto state = loaded.captureSnapshot();
  assert(state.grid.size() == snapshot.grid.size() &&
         state.connections.size() == snapshot.connections.size());
  assert(state.projectiles.ammunition == snapshot.projectiles.ammunition &&
         state.projectiles.cooldown == snapshot.projectiles.cooldown);
  assert(state.projectiles.projectiles.size() == snapshot.projectiles.projectiles.size());
  assert(state.humans.size() == 1);
  const auto &human = state.humans.front();
  assert(human.blood == .63f && human.pain == .42f && human.oxygen == .74f && human.shock == .19f);
  assert(human.chemicalEnergyJ == 12345 && human.excitationEnergyJ == 321);
  assert(loaded.getAnatomy().view(human.assemblyId)->state.blood == .63f);
  assert(loaded.getSimulationSteps() == original.getSimulationSteps());
  assert(human.initialPartVolume == snapshot.humans[0].initialPartVolume);
  auto badHuman = state;
  badHuman.humans[0].blood = std::numeric_limits<float>::quiet_NaN();
  loaded.restoreSnapshot(badHuman);
  assert(loaded.captureSnapshot().humans[0].blood == .63f);
  auto stamp = Construction::copyRegion(loaded, {40, 5}, {85, 70});
  assert(stamp.humans.size() == 1);
  World clone(128, 128);
  clone.createLaboratory(622);
  assert(Construction::pasteAtomic(clone, stamp, {40, 5}));
  assert(clone.captureSnapshot().humans[0].blood == .63f);
  assert(clone.captureSnapshot().humans[0].chemicalEnergyJ == 12345);
  stamp.humans[0].oxygen = std::numeric_limits<float>::infinity();
  const auto cloneBefore = clone.captureSnapshot();
  assert(!Construction::pasteAtomic(clone, stamp, {40, 5}, true));
  assert(clone.captureSnapshot().humans[0].blood == cloneBefore.humans[0].blood);
  for (std::size_t i = 0; i < state.grid.size(); ++i) {
    const auto &a = snapshot.grid[i];
    const auto &b = state.grid[i];
    assert(a.assemblyId == b.assemblyId && a.partId == b.partId && a.tissue == b.tissue &&
           a.electricCharge == b.electricCharge);
  }
  for (std::size_t i = 0; i < state.connections.size(); ++i) {
    const auto &a = snapshot.connections[i];
    const auto &b = state.connections[i];
    assert(a.limitEnabled == b.limitEnabled && a.lowerAngle == b.lowerAngle &&
           a.upperAngle == b.upperAngle);
  }
  auto invalid = snapshot;
  for (auto &p : invalid.grid)
    if (p.assemblyId) {
      p.tissue = 4;
      break;
    }
  loaded.restoreSnapshot(invalid);
  assert(loaded.captureSnapshot().projectiles.ammunition == snapshot.projectiles.ammunition);
  std::ifstream input(path, std::ios::binary);
  std::vector<char> bytes{std::istreambuf_iterator<char>(input), {}};
  input.close();
  assert(std::string(bytes.data(), 8) == "MBWRLD15");
  auto legacy = bytes;
  legacy[7] = '4';
  legacy.resize(legacy.size() - sizeof(std::uint32_t) - 104);
  {
    std::ofstream output(legacyPath, std::ios::binary);
    output.write(legacy.data(), legacy.size());
  }
  World old(64, 64);
  assert(old.load(legacyPath));
  assert(old.captureSnapshot().humans.size() == 1);
  old.update(World::fixedTimeStep());
  assert(old.captureSnapshot().humans.size() == 1);
  bytes.pop_back();
  {
    std::ofstream output(badPath, std::ios::binary);
    output.write(bytes.data(), bytes.size());
  }
  assert(!loaded.load(badPath));
  loaded.restoreSnapshot(snapshot);
  assert(loaded.getProjectileSystem().ammo(ProjectileSystem::Weapon::Pistol) == 119);
  loaded.update(World::fixedTimeStep());
  assert(loaded.getSimulationSteps() == 1);
  std::filesystem::remove(path);
  std::filesystem::remove(badPath);
  std::filesystem::remove(legacyPath);
  std::cout << "Objects, anatomy, angular limits, charge, ammunition and projectiles persist "
               "atomically\n";
}
