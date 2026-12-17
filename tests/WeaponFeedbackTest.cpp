#include "World.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  World world(64, 96);
  world.createLaboratory(719);
  const auto &system = world.getProjectileSystem();
  assert(system.feedbackSerial() == 0);
  assert(!world.fireWeapon(15, 30, std::numeric_limits<float>::max(),
                           std::numeric_limits<float>::max(), ProjectileSystem::Weapon::Rifle));
  assert(system.feedbackSerial() == 0);
  const auto before = world.captureSnapshot();
  assert(world.fireWeapon(15, 30, 3, 4, ProjectileSystem::Weapon::Rifle));
  assert(system.feedbackSerial() == 1);
  const auto shot = system.feedbackEvents()[0];
  assert(shot.kind == ProjectileSystem::FeedbackEvent::Kind::Shot);
  assert(shot.weapon == ProjectileSystem::Weapon::Rifle && shot.x == 15 && shot.y == 30);
  assert(std::abs(shot.dx - .6f) < 1e-6f && std::abs(shot.dy - .8f) < 1e-6f);
  assert(shot.energy > 0 && std::isfinite(shot.time));
  assert(!world.fireWeapon(15, 30, 1, 0, ProjectileSystem::Weapon::Rifle) &&
         system.feedbackSerial() == 1);
  const auto after = world.captureSnapshot();
  for (std::size_t i = 0; i < before.grid.size(); ++i)
    assert(before.grid[i].matId == after.grid[i].matId &&
           before.grid[i].volume == after.grid[i].volume);
  for (int step = 0; step < 12; ++step)
    world.update(World::fixedTimeStep());
  bool impact = false;
  for (const auto &event : system.feedbackEvents())
    if (event.serial > 1) {
      assert(event.kind == ProjectileSystem::FeedbackEvent::Kind::Impact && event.energy > 0 &&
             event.materialId > 0);
      impact = true;
    }
  assert(impact);
  World empty(64, 96);
  empty.clear();
  ProjectileSystem repeated;
  for (int shotIndex = 0; shotIndex < 80; ++shotIndex) {
    assert(repeated.fire(empty, 20, 20, 1, 0, ProjectileSystem::Weapon::Pistol));
    for (int tick = 0; tick < 3; ++tick)
      repeated.step(empty, .1f);
  }
  assert(repeated.feedbackSerial() == 80 && repeated.ammo(ProjectileSystem::Weapon::Pistol) == 40);
  std::size_t count = 0;
  std::uint64_t minimum = 80;
  for (const auto &event : repeated.feedbackEvents())
    if (event.serial) {
      ++count;
      minimum = std::min(minimum, event.serial);
    }
  assert(count == ProjectileSystem::feedbackCapacity && minimum == 17);
  const auto saved = repeated.state();
  const auto generation = repeated.feedbackGeneration();
  assert(repeated.restore(saved) && repeated.feedbackSerial() == 0 &&
         repeated.feedbackGeneration() != generation);
  for (const auto &event : repeated.feedbackEvents())
    assert(event.serial == 0);
  assert(repeated.fire(empty, 20, 20, 1, 0, ProjectileSystem::Weapon::Pistol) &&
         repeated.feedbackSerial() == 1);
  repeated.reset();
  assert(repeated.feedbackSerial() == 0 && repeated.ammo(ProjectileSystem::Weapon::Pistol) == 120);
  std::cout << "Weapon feedback is causal, finite, bounded, normalized and reset independently of "
               "saved physics\n";
}
