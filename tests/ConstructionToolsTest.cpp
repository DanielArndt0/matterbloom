#include "ConstructionTools.h"
#include "World.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {
bool has(const std::vector<Construction::Point> &cells, int x, int y) {
  return std::any_of(cells.begin(), cells.end(), [&](auto p) { return p.x == x && p.y == y; });
}
void shapes() {
  using namespace Construction;
  const auto diagonal = shapeCells(Shape::Line, {4, 2}, {1, 5}, false);
  assert(diagonal.size() == 4 && has(diagonal, 4, 2) && has(diagonal, 1, 5));
  assert(has(diagonal, 3, 3) && has(diagonal, 2, 4));
  const auto outline = shapeCells(Shape::Rectangle, {9, 7}, {4, 3}, false);
  const auto filled = shapeCells(Shape::Rectangle, {4, 3}, {9, 7}, true);
  assert(outline.size() == 18 && filled.size() == 30);
  assert(!has(outline, 6, 5) && has(filled, 6, 5));
  const auto circle = shapeCells(Shape::Circle, {10, 10}, {16, 16}, true);
  const auto ring = shapeCells(Shape::Circle, {10, 10}, {16, 16}, false);
  assert(has(circle, 13, 13) && !has(ring, 13, 13));
  assert(has(ring, 13, 10) && has(ring, 16, 13) && !has(circle, 10, 10));
  assert(ring.size() < circle.size());
  for (int size = 1; size <= 3; ++size)
    assert(!shapeCells(Shape::Circle, {0, 0}, {size - 1, size - 1}, true).empty());
  assert(shapeCells(Shape::Line, {std::numeric_limits<int>::min(), 0},
                    {std::numeric_limits<int>::max(), 0}, true)
             .empty());
  assert(shapeCells(Shape::Rectangle, {0, 0}, {1024, 1}, true).empty());
}

void constructionAndClipboard() {
  using namespace Construction;
  auto &db = MaterialDB::getInstance();
  const int wall = db.getId("Wall"), water = db.getId("Water"), glass = db.getId("Glass");
  World world(64, 64);
  world.createLaboratory();
  world.setGravityScale(0);
  const auto outline = shapeCells(Shape::Rectangle, {10, 10}, {16, 16}, false);
  assert(paintAtomic(world, outline, wall, true));
  assert(world.getParticle(10, 10).anchored && world.getParticle(13, 13).matId == 0);
  assert(
      !paintAtomic(world, shapeCells(Shape::Line, {9, 10}, {17, 10}, false), glass, false, true));
  assert(world.getParticle(9, 10).matId == 0 && world.getParticle(17, 10).matId == 0);
  assert(!paintAtomic(world, {{19, 19}, {64, 19}}, glass));
  assert(world.getParticle(19, 19).matId == 0);
  assert(paintAtomic(world, {{20, 20}, {20, 20}}, water));
  auto state = world.captureSnapshot();
  const int i = world.getIndex(20, 20);
  auto &p = state.grid[i];
  p.volume = .375f;
  p.velocityX = .25f;
  p.velocityY = -.125f;
  p.subcellX = .2f;
  p.subcellY = -.1f;
  p.brineFraction = .35f;
  p.damage = .12f;
  p.age = 17;
  p.secondaryMatId = db.getId("Oil");
  p.secondaryFraction = .25f;
  state.temperature[i] = .37f;
  state.humidity[i] = .23f;
  state.nutrients[i] = .62f;
  state.soilWater[i] = .17f;
  world.restoreSnapshot(state);
  const auto before = world.captureSnapshot();
  auto stamp = copyRegion(world, {20, 20}, {22, 21});
  assert(stamp.width == 3 && stamp.height == 2 && stamp.cells.size() == 1);
  assert(stamp.cells[0].particle.volume == .375f && stamp.cells[0].temperature == .37f);
  assert(world.getParticle(20, 20).volume == before.grid[i].volume);
  rotateClockwise(stamp);
  assert(stamp.width == 2 && stamp.height == 3 && stamp.cells[0].x == 1 && stamp.cells[0].y == 0);
  const auto &rotated = stamp.cells[0].particle;
  assert(rotated.velocityX == .125f && rotated.velocityY == .25f);
  assert(rotated.subcellX == .1f && rotated.subcellY == .2f);
  assert(canPaste(world, stamp, {30, 30}));
  assert(pasteAtomic(world, stamp, {30, 30}));
  const auto pasted = world.getParticle(31, 30);
  assert(pasted.matId == water && pasted.volume == .375f && pasted.brineFraction == .35f);
  assert(pasted.secondaryMatId == db.getId("Oil") && pasted.secondaryFraction == .25f);
  assert(pasted.velocityX == .125f && pasted.velocityY == .25f && pasted.age == 17 &&
         pasted.damage == .12f);
  const auto after = world.captureSnapshot();
  const int target = world.getIndex(31, 30);
  assert(after.temperature[target] == .37f && after.humidity[target] == .23f &&
         after.nutrients[target] == .62f && after.soilWater[target] == .17f);
  assert(!pasteAtomic(world, stamp, {30, 30}));
  assert(!pasteAtomic(world, stamp, {63, 30}));
  assert(!canPaste(world, stamp, {-1, 30}));
  assert(!pasteAtomic(world, stamp, {9, 10}, true));
  assert(world.getParticle(31, 30).volume == .375f && world.getParticle(63, 30).matId == wall);
  auto anchored = copyRegion(world, {10, 10}, {10, 10});
  assert(pasteAtomic(world, anchored, {40, 40}));
  assert(world.getParticle(40, 40).anchored);
  auto malformed = stamp;
  malformed.cells.push_back(malformed.cells.front());
  assert(!canPaste(world, malformed, {35, 35}));
  malformed = stamp;
  malformed.cells.front().temperature = std::numeric_limits<float>::quiet_NaN();
  assert(!canPaste(world, malformed, {35, 35}));
  auto cold = stamp;
  cold.cells.front().temperature = -.6f;
  assert(canPaste(world, cold, {35, 35}) && pasteAtomic(world, cold, {35, 35}));
  assert(world.getTemperature(36, 35) == -.6f);
  malformed = stamp;
  malformed.cells.front().particle.secondaryFraction = .75f;
  assert(!canPaste(world, malformed, {45, 35}));
  for (int n = 0; n < 3; ++n)
    rotateClockwise(stamp);
  assert(stamp.width == 3 && stamp.height == 2 && stamp.cells[0].x == 0 && stamp.cells[0].y == 0);
  assert(stamp.cells[0].particle.velocityX == .25f && stamp.cells[0].particle.velocityY == -.125f);
}

void preserveExistingBody() {
  using namespace Construction;
  const int glass = MaterialDB::getInstance().getId("Glass");
  World world(64, 64);
  world.createLaboratory();
  world.setGravityScale(0);
  assert(paintAtomic(world, shapeCells(Shape::Rectangle, {30, 30}, {35, 33}, true), glass));
  world.update(World::fixedTimeStep());
  const auto before = world.captureSnapshot();
  assert(!before.rigidBodies.empty());
  assert(paintAtomic(world, shapeCells(Shape::Line, {10, 10}, {15, 12}, false), glass));
  const auto after = world.captureSnapshot();
  const auto id = before.rigidBodies.front().id;
  const auto body = std::find_if(after.rigidBodies.begin(), after.rigidBodies.end(),
                                 [&](const auto &b) { return b.id == id; });
  assert(body != after.rigidBodies.end());
  assert(body->angle == before.rigidBodies.front().angle &&
         body->cells.size() == before.rigidBodies.front().cells.size());
}
void linkedAssemblies() {
  using namespace Construction;
  const int metal = MaterialDB::getInstance().getId("Metal");
  World world(128, 128);
  world.createLaboratory();
  world.setGravityScale(0);
  assert(paintAtomic(world, shapeCells(Shape::Rectangle, {20, 22}, {23, 27}, true), metal));
  assert(paintAtomic(world, shapeCells(Shape::Rectangle, {34, 22}, {37, 27}, true), metal));
  assert(world.connect(RigidBodySystem::ConnectionType::Hinge, 22, 24, 35, 24, 1e8f));
  auto state = world.captureSnapshot();
  assert(state.connections.size() == 1);
  state.connections.front().limitEnabled = true;
  state.connections.front().lowerAngle = -.4f;
  state.connections.front().upperAngle = .7f;
  world.restoreSnapshot(state);
  auto stamp = copyRegion(world, {18, 20}, {40, 30});
  assert(stamp.bodies.size() == 2 && stamp.connections.size() == 1);
  assert(copyRegion(world, {18, 20}, {35, 30}).connections.empty());
  const auto oldLink = stamp.connections.front();
  rotateClockwise(stamp);
  assert(stamp.width == 11 && stamp.height == 23 &&
         stamp.connections.front().referenceAngle == oldLink.referenceAngle);
  assert(pasteAtomic(world, stamp, {70, 30}));
  auto result = world.captureSnapshot();
  assert(result.connections.size() == 2);
  const auto &copied = result.connections.back();
  assert(copied.id != oldLink.id && copied.bodyA != oldLink.bodyA && copied.bodyB != oldLink.bodyB);
  assert(copied.type == oldLink.type && copied.maxForce == oldLink.maxForce &&
         copied.maxTorque == oldLink.maxTorque);
  assert(copied.limitEnabled && copied.lowerAngle == -.4f && copied.upperAngle == .7f);
  for (int i = 0; i < 20; ++i)
    world.update(World::fixedTimeStep());
  assert(world.getRigidBodies().connections().size() == 2);
  for (const auto &link : world.getRigidBodies().connectionViews())
    assert(std::hypot(link.ax - link.bx, link.ay - link.by) < .05f);
  auto malformed = stamp;
  malformed.connections.front().bodyA = 999999;
  assert(!canPaste(world, malformed, {90, 30}));
  assert(!pasteAtomic(world, malformed, {90, 30}));
  malformed = stamp;
  malformed.bodies.front().cells.front().gridIndex = -1;
  assert(!canPaste(world, malformed, {90, 30}));
  world.restoreSnapshot(state);
  assert(world.getRigidBodies().connections().size() == 1);
  world.disconnectAt(22, 24, 2);
  assert(copyRegion(world, {18, 20}, {40, 30}).connections.empty());
}
void groundAnchorSelection() {
  using namespace Construction;
  const int metal = MaterialDB::getInstance().getId("Metal");
  World world(128, 128);
  world.createLaboratory();
  world.setGravityScale(0);
  assert(paintAtomic(world, shapeCells(Shape::Rectangle, {20, 20}, {23, 25}, true), metal));
  assert(world.connect(RigidBodySystem::ConnectionType::Hinge, 40, 22, 22, 22, 1e8f));
  assert(copyRegion(world, {18, 18}, {26, 28}).connections.empty());
  world.disconnectAt(40, 22, 1);
  assert(world.connect(RigidBodySystem::ConnectionType::Hinge, 22, 22, 40, 22, 1e8f));
  auto stamp = copyRegion(world, {18, 18}, {26, 28});
  assert(stamp.connections.size() == 1 && stamp.connections[0].bodyB == 0);
  const float reference = stamp.connections[0].referenceAngle;
  for (int i = 0; i < 4; ++i)
    rotateClockwise(stamp);
  assert(std::abs(stamp.connections[0].referenceAngle - reference) < 1e-5f);
  rotateClockwise(stamp);
  assert(pasteAtomic(world, stamp, {65, 40}));
  for (int i = 0; i < 20; ++i)
    world.update(World::fixedTimeStep());
  assert(world.getRigidBodies().connections().size() == 2);
  for (const auto &link : world.getRigidBodies().connectionViews())
    assert(std::hypot(link.ax - link.bx, link.ay - link.by) < .05f);
}

void independentAnatomyCopies() {
  using namespace Construction;
  auto &db = MaterialDB::getInstance();
  const int flesh = db.getId("Flesh"), bone = db.getId("Bone");
  assert(flesh && bone);
  World world(128, 128);
  world.createLaboratory();
  world.setGravityScale(0);
  for (int y = 60; y < 65; ++y)
    for (int x = 20; x < 25; ++x) {
      const bool core = x == 22;
      world.setParticle(x, y, core ? bone : flesh);
      auto &p = world.getParticleRef(x, y);
      p.assemblyId = 17;
      p.partId = 1;
      p.tissue = core ? 2 : 1;
      p.electricCharge = .002f;
    }
  auto stamp = copyRegion(world, {20, 60}, {24, 64});
  assert(stamp.bodies.size() == 1 && stamp.cells.size() == 25);
  assert(pasteAtomic(world, stamp, {25, 60}));
  assert(pasteAtomic(world, stamp, {30, 60}));
  const auto first = world.getParticle(25, 60), second = world.getParticle(30, 60);
  assert(first.assemblyId && second.assemblyId && first.assemblyId != 17 &&
         second.assemblyId != 17 && first.assemblyId != second.assemblyId);
  assert(first.partId == 1 && first.tissue == 1 && first.electricCharge == .002f);
  assert(world.getParticle(27, 60).matId == bone && world.getParticle(27, 60).tissue == 2);
  world.update(World::fixedTimeStep());
  const auto &bodies = world.getRigidBodies();
  const auto *original = bodies.bodyAt(world.getIndex(20, 60));
  const auto *a = bodies.bodyAt(world.getIndex(25, 60));
  const auto *b = bodies.bodyAt(world.getIndex(30, 60));
  assert(original && a && b && original->id != a->id && a->id != b->id && original->id != b->id);
  rotateClockwise(stamp);
  assert(pasteAtomic(world, stamp, {40, 60}));
  assert(world.getParticle(44, 62).matId == bone && world.getParticle(44, 62).tissue == 2);
}

}

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  shapes();
  constructionAndClipboard();
  preserveExistingBody();
  linkedAssemblies();
  groundAnchorSelection();
  independentAnatomyCopies();
  std::cout << "Construction geometry, atomic placement, clipboard payload, rotation, linked "
               "assemblies and independent anatomy copies passed\n";
}
