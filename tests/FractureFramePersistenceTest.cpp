#include "World.h"
#include "ConstructionTools.h"
#include "TempPaths.h"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>

namespace {
using Groups = std::vector<std::vector<int>>;
float strength() {
  const auto &m = MaterialDB::getInstance().getMaterial("Metal");
  return std::max(.24f, .32f + m.pressureResistance * .72f + m.cohesion * .58f);
}
void seed(World &world) {
  world.createLaboratory(719);
  const int metal = MaterialDB::getInstance().getId("Metal");
  for (int y = 0; y < 6; ++y)
    for (int x = 0; x < 8; ++x) {
      world.setParticle(40 + x, 40 + y, metal);
      auto &p = world.getParticleRef(40 + x, 40 + y);
      p.assemblyId = 1;
      p.partId = 1;
      p.age = 1 + y * 8 + x;
      p.damage = .39f * strength();
    }
  const auto state = world.captureSnapshot();
  int count = 0;
  for (const auto &body : state.rigidBodies)
    if (!body.anchored) {
      assert(body.cells.size() == 48);
      ++count;
    }
  assert(count == 1);
}
void damage(World &world, float ratio) {
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      if (world.getParticle(x, y).assemblyId)
        world.getParticleRef(x, y).damage = ratio * strength();
    }
}
Groups groups(const World &world, std::uint32_t assembly) {
  const auto state = world.captureSnapshot();
  Groups result;
  int total = 0;
  for (const auto &body : state.rigidBodies) {
    std::vector<int> ids;
    for (const auto &c : body.cells)
      if (c.particle.assemblyId == assembly) {
        assert(c.particle.age >= 1 && c.particle.age <= 48);
        ids.push_back(c.particle.age);
      }
    if (ids.empty())
      continue;
    assert(ids.size() == body.cells.size());
    total += static_cast<int>(ids.size());
    std::sort(ids.begin(), ids.end());
    result.push_back(ids);
  }
  assert(total == 48);
  std::sort(result.begin(), result.end());
  return result;
}
std::uint32_t pasteCopy(World &world, bool rotate, int left, int top) {
  auto stamp = Construction::copyRegion(world, {40, 40}, {47, 45});
  assert(stamp.cells.size() == 48 && !stamp.bodies.empty());
  if (rotate)
    Construction::rotateClockwise(stamp);
  assert(Construction::pasteAtomic(world, stamp, {left, top}));
  const auto first = stamp.cells.front();
  const auto id = world.getParticle(left + first.x, top + first.y).assemblyId;
  assert(id && id != 1);
  return id;
}
void fullCopiesKeepFrame() {
  for (bool rotate : {false, true}) {
    World world(128, 128);
    seed(world);
    const auto copy = pasteCopy(world, rotate, 70, 60);
    damage(world, .65f);
    const auto original = groups(world, 1), copied = groups(world, copy);
    std::cout << "Complete copy rotated=" << rotate << " original=" << original.size()
              << " copy=" << copied.size() << std::endl;
    assert(original.size() > 1 && original.size() < 48);
    assert(original == copied);
  }
}
void saveLoadAndUndoKeepFrame() {
  World world(128, 128);
  seed(world);
  const auto undo = world.captureSnapshot();
  const auto path = testTempFile("matterbloom-fracture-frame-save15.mbw");
  assert(world.save(path));
  {
    std::ifstream file(path, std::ios::binary);
    char magic[8]{};
    file.read(magic, 8);
    assert(std::string(magic, 8) == "MBWRLD15");
  }
  World loaded(64, 64);
  assert(loaded.load(path));
  const auto clone = pasteCopy(loaded, true, 70, 60);
  damage(world, .65f);
  damage(loaded, .65f);
  const auto reference = groups(world, 1);
  assert(reference == groups(loaded, 1));
  assert(reference == groups(loaded, clone));
  world.restoreSnapshot(undo);
  assert(groups(world, 1).size() == 1);
  damage(world, .65f);
  assert(reference == groups(world, 1));
  assert(world.save(path));
  World fragmented(64, 64);
  assert(fragmented.load(path));
  const auto translated = pasteCopy(fragmented, true, 70, 60);
  damage(world, .75f);
  damage(fragmented, .75f);
  const auto later = groups(world, 1);
  assert(later == groups(fragmented, 1));
  assert(later == groups(fragmented, translated));
  std::filesystem::remove(path);
  std::cout << "Save15, load, undo and copied fragments preserve material partitions\n";
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  fullCopiesKeepFrame();
  saveLoadAndUndoKeepFrame();
  std::cout << "Fracture material frame survives complete copies, rotations and persistence\n";
}
