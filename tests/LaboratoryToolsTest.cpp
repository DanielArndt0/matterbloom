#include "World.h"
#include "Units.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {
void quiet(World &world) {
  world.createLaboratory();
  world.setGravityScale(0);
  world.wind = 0;
  world.automaticWeather = false;
  world.dayNightEnabled = false;
}
void cohereAndPlacement(int granite, int wall) {
  World world(128, 128);
  quiet(world);
  const int created = world.launchObject(32, 28, granite, 3, 1, 0, 20);
  assert(created == 29);
  for (int y = 25; y <= 31; ++y)
    for (int x = 29; x <= 35; ++x) {
      const auto p = world.getParticle(x, y);
      if (p.matId != granite)
        continue;
      assert(std::abs(Units::velocity(p.velocityX, Units::Speed::MetersPerSecond) - 15) < 1e-5);
      assert(p.velocityY == 0 && !p.anchored);
    }
  world.update(World::fixedTimeStep());
  int moving = 0;
  for (const auto &body : world.getRigidBodies().exportState())
    if (!body.anchored) {
      ++moving;
      assert(body.cells.size() == static_cast<std::size_t>(created));
      assert(body.vx > 0 && body.x > 32);
    }
  assert(moving == 1);
  World blocked(128, 128);
  quiet(blocked);
  blocked.setParticle(32, 28, wall);
  const auto before = blocked.captureSnapshot();
  assert(blocked.launchObject(32, 28, granite, 3, 1, 0, 20) == 0);
  const auto after = blocked.captureSnapshot();
  assert(before.grid.size() == after.grid.size());
  for (std::size_t i = 0; i < before.grid.size(); ++i) {
    assert(before.grid[i].matId == after.grid[i].matId);
    assert(before.grid[i].volume == after.grid[i].volume);
  }
  assert(blocked.launchObject(0, 0, granite, 3, 1, 0, 100) == 0);
  assert(blocked.launchObject(std::numeric_limits<float>::infinity(), 0, granite, 3, 1, 0, 100) ==
         0);
  assert(blocked.launchObject(30, 30, granite, 3, 0, 0, 100) == 0);
}
void forceAndAttraction(int granite) {
  World weak(128, 128), strong(128, 128);
  quiet(weak);
  quiet(strong);
  for (World *world : {&weak, &strong})
    for (int y = 40; y < 44; ++y)
      for (int x = 60; x < 64; ++x)
        world->setParticle(x, y, granite);
  weak.applyForce(40, 42, 40, 1, World::ForceMode::Attraction);
  strong.applyForce(40, 42, 40, 50, World::ForceMode::Attraction);
  const auto slow = weak.getParticle(60, 42), fast = strong.getParticle(60, 42);
  assert(slow.velocityX < 0 && fast.velocityX < slow.velocityX * 10);
  assert(slow.damage == 0 && fast.damage == 0);
  strong.update(World::fixedTimeStep());
  bool attracted = false;
  for (const auto &body : strong.getRigidBodies().exportState())
    if (!body.anchored) {
      attracted = true;
      assert(body.vx < 0);
    }
  assert(attracted);
  World fan(128, 128);
  quiet(fan);
  fan.setParticle(60, 42, granite);
  assert(fan.applyForce(40, 42, 40, 100, World::ForceMode::Fan, 1, 0, 0, true) > 0);
  assert(fan.wind == 0);
  const auto flow = fan.getWindField().sample(55, 42);
  assert(flow.x > 0);
  fan.update(World::fixedTimeStep());
  assert(fan.wind == 0 && fan.getParticle(60, 42).velocityX > 0);
}
void dragLifecycle(int granite) {
  World world(128, 128);
  quiet(world);
  for (int y = 40; y < 44; ++y)
    for (int x = 40; x < 44; ++x)
      world.setParticle(x, y, granite);
  assert(!world.beginDrag(20, 20, 20));
  assert(world.beginDrag(41, 41, 20));
  assert(world.isDragging());
  world.dragTo(60, 35, 20);
  for (int i = 0; i < 30; ++i)
    world.update(World::fixedTimeStep());
  bool moved = false;
  for (const auto &body : world.getRigidBodies().exportState())
    if (!body.anchored)
      moved = body.x > 45;
  assert(moved);
  world.endDrag();
  assert(!world.isDragging());
  world.clear();
  assert(!world.isDragging());
  assert(!world.beginDrag(std::numeric_limits<float>::quiet_NaN(), 20, 20));
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  const int granite = db.getId("Granite"), wall = db.getId("Wall");
  cohereAndPlacement(granite, wall);
  forceAndAttraction(granite);
  dragLifecycle(granite);
  std::cout << "Laboratory tools launch coherent objects, preserve obstacles, scale force and "
               "release dragged bodies\n";
}
