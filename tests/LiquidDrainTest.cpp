#include "World.h"
#include "PhysicsObservations.h"
#include <cassert>
#include <cstdlib>
#include <iostream>

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  for (int hz : {30, 60, 120}) {
    std::srand(719);
    World world(96, 96);
    world.createLaboratory(719);
    const int wall = db.getId("Wall"), water = db.getId("Water");
    for (int x = 8; x <= 86; ++x) {
      world.setParticle(x, 65, wall);
      world.getParticleRef(x, 65).anchored = true;
    }
    for (int y = 30; y < 65; ++y) {
      for (int x : {8, 86}) {
        world.setParticle(x, y, wall);
        world.getParticleRef(x, y).anchored = true;
      }
      world.setParticle(48, y, wall);
      world.getParticleRef(48, y).anchored = true;
    }
    for (int x = 14; x < 48; ++x)
      world.setParticle(x, 64, water);
    for (int y = 60; y < 65; ++y)
      world.setParticle(48, y, 0);
    const double initial =
        physics_test::liquidVolume(world, water) + physics_test::vaporVolume(world);
    for (int tick = 0; tick < hz * 4; ++tick)
      world.update(1.0f / hz);
    int count = 0, downstream = 0;
    for (int y = 0; y < 96; ++y)
      for (int x = 0; x < 96; ++x)
        if (world.getParticle(x, y).matId == water) {
          ++count;
          downstream += x > 48;
          assert(y < 65);
        }
    std::cout << "drain hz=" << hz << " water=" << count << " downstream=" << downstream
              << " volume=" << physics_test::liquidVolume(world, water, 49) << std::endl;
    const double remaining =
        physics_test::liquidVolume(world, water) + physics_test::vaporVolume(world);
    assert(std::abs(remaining - initial) < 0.001);
    assert(physics_test::liquidVolume(world, water, 49) >= 8.0);
  }
  for (const char *name : {"Water", "Gravel"})
    for (float velocity : {0.0f, 2.0f}) {
      World world(96, 96);
      world.createLaboratory(719);
      for (const auto &offset : {std::pair<int, int>{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) {
        world.setParticle(40 + offset.first, 40 + offset.second, db.getId("Wall"));
        world.getParticleRef(40 + offset.first, 40 + offset.second).anchored = true;
      }
      const int material = db.getId(name);
      world.setParticle(40, 40, material);
      world.getParticleRef(40, 40).velocityX = velocity;
      world.getParticleRef(40, 40).velocityY = velocity;
      for (int tick = 0; tick < 60; ++tick)
        world.update(World::fixedTimeStep());
      assert(world.getParticle(40, 40).matId == material);
    }
  std::cout << "Liquid drainage and closed corners preserve matter\n";
}
