#include "RigidBodySystem.h"
#include "MaterialDB.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <set>

namespace {
struct Board {
  int w, h;
  std::vector<Particle> cells;
  std::array<std::vector<float>, 8> fields;
  RigidBodySystem rigid;
  Board(int width, int height) : w(width), h(height), cells(width * height) {
    for (auto &field : fields)
      field.resize(cells.size());
  }
  void set(int x, int y, int material, bool anchored = false) {
    auto &cell = cells[y * w + x];
    cell = Particle{};
    cell.matId = material;
    cell.anchored = anchored;
    cell.color = MaterialDB::getInstance().getMaterial(material).baseColor;
  }
  void tick(int steps, float gravity = 1) {
    RigidBodySystem::Grid grid{w,
                               h,
                               cells,
                               {&fields[0], &fields[1]},
                               {&fields[2], &fields[3]},
                               {&fields[4], &fields[5]},
                               {&fields[6], &fields[7]}};
    for (int step = 0; step < steps; ++step)
      assert(rigid.step(grid, 1.f / 60, gravity));
  }
};

void impactsAndBoundedHistory() {
  auto &db = MaterialDB::getInstance();
  const int metal = db.getId("Metal"), wall = db.getId("Wall");
  Board board(256, 96);
  for (int x = 0; x < 256; ++x)
    board.set(x, 80, wall, true);
  board.tick(2);
  assert(board.rigid.eventSerial() == 0);
  for (int x = 4; x < 250; x += 3)
    board.set(x, 20, metal);
  board.tick(100);
  const auto first = board.rigid.eventSerial();
  assert(first >= RigidBodySystem::eventCapacity);
  board.set(5, 10, metal);
  board.tick(100);
  const auto latest = board.rigid.eventSerial();
  assert(latest > first);
  std::set<std::uint64_t> serials;
  for (const auto &event : board.rigid.physicalEvents()) {
    assert(event.serial > latest - RigidBodySystem::eventCapacity && event.serial <= latest);
    assert(event.kind == RigidBodySystem::PhysicalEvent::Kind::Impact);
    assert(event.materialId == metal && event.energy > 0 && event.speed >= 1);
    assert(std::isfinite(event.x) && std::isfinite(event.y) && std::isfinite(event.energy));
    assert(serials.insert(event.serial).second);
  }
  assert(serials.size() == RigidBodySystem::eventCapacity);
  board.tick(30);
  assert(board.rigid.eventSerial() == latest);
  board.rigid.reset();
  assert(board.rigid.eventSerial() == 0);
  for (const auto &event : board.rigid.physicalEvents())
    assert(event.serial == 0);
}

void splashFromContact() {
  auto &db = MaterialDB::getInstance();
  const int metal = db.getId("Metal"), water = db.getId("Water");
  Board board(64, 64);
  for (int y = 32; y < 60; ++y)
    for (int x = 8; x < 56; ++x)
      board.set(x, y, water);
  for (int y = 27; y < 30; ++y)
    for (int x = 28; x < 31; ++x) {
      board.set(x, y, metal);
      board.cells[y * 64 + x].velocityY = .5f;
    }
  board.tick(12, 0);
  bool found = false;
  for (const auto &event : board.rigid.physicalEvents())
    if (event.serial && event.kind == RigidBodySystem::PhysicalEvent::Kind::Splash) {
      found = true;
      assert(event.materialId == water && event.energy > 0 && event.speed > .35f);
      assert(event.y > 29 && event.y < 40);
    }
  assert(found);
  double volume = 0;
  for (const auto &cell : board.cells)
    if (cell.matId == water)
      volume += cell.volume;
  assert(volume == 48 * 28);
}
}

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  impactsAndBoundedHistory();
  splashFromContact();
  std::cout << "Physical impact/splash events are finite, bounded, resettable and preserve fluid "
               "volume\n";
}
