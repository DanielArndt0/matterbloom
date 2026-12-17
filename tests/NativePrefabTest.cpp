#include "World.h"
#include "SandboxObjects.h"
#include "TempPaths.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <set>
#include <vector>

namespace {
using Kind = SandboxObjects::Kind;
bool sameColor(const sf::Color &a, const sf::Color &b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}
std::vector<unsigned char> mask(const Construction::Stamp &stamp) {
  std::vector<unsigned char> result(stamp.width * stamp.height);
  for (const auto &cell : stamp.cells) {
    assert(cell.x >= 0 && cell.x < stamp.width && cell.y >= 0 && cell.y < stamp.height);
    assert(!result[cell.y * stamp.width + cell.x]);
    result[cell.y * stamp.width + cell.x] = 1;
  }
  return result;
}
std::vector<int> flood(const std::vector<unsigned char> &occupied, int width, int height, int start,
                       bool solid) {
  std::vector<int> result;
  if (bool(occupied[start]) != solid)
    return result;
  std::vector<unsigned char> seen(occupied.size());
  seen[start] = 1;
  result.push_back(start);
  for (std::size_t i = 0; i < result.size(); ++i) {
    const int index = result[i], x = index % width, y = index / width;
    const int neighbors[] = {x ? index - 1 : -1, x + 1 < width ? index + 1 : -1,
                             y ? index - width : -1, y + 1 < height ? index + width : -1};
    for (const int next : neighbors)
      if (next >= 0 && !seen[next] && bool(occupied[next]) == solid) {
        seen[next] = 1;
        result.push_back(next);
      }
  }
  return result;
}
void nativeGeometry() {
  for (int i = 0; i < SandboxObjects::count(); ++i) {
    const Kind kind = static_cast<Kind>(i);
    if (kind == Kind::Human)
      continue;
    const auto &info = SandboxObjects::definition(kind);
    const auto native = SandboxObjects::makeStamp(kind);
    for (const auto dimensions : {std::pair<int, int>{64, 2}, {-100, 100000}, {0, 0}}) {
      const auto changed = SandboxObjects::makeStamp(kind, 0, dimensions.first, dimensions.second);
      assert(changed.width == info.width && changed.height == info.height);
      assert(changed.cells.size() == native.cells.size());
      for (std::size_t c = 0; c < native.cells.size(); ++c) {
        const auto &a = native.cells[c];
        const auto &b = changed.cells[c];
        assert(a.x == b.x && a.y == b.y && a.particle.matId == b.particle.matId);
        assert(sameColor(a.particle.color, b.particle.color));
      }
    }
  }
  for (const Kind kind : {Kind::Bottle, Kind::Vase, Kind::Hammer, Kind::Table}) {
    const auto stamp = SandboxObjects::makeStamp(kind);
    assert(!stamp.empty());
    const auto occupied = mask(stamp);
    assert(flood(occupied, stamp.width, stamp.height,
                 stamp.cells.front().y * stamp.width + stamp.cells.front().x, true)
               .size() == stamp.cells.size());
    std::set<int> materials;
    std::set<unsigned> colors;
    for (const auto &cell : stamp.cells) {
      const auto &p = cell.particle;
      assert(p.assemblyId == 1 && p.partId == 1 && p.tissue == 0);
      assert(!p.anchored && p.volume == 1);
      materials.insert(p.matId);
      colors.insert((unsigned(p.color.r) << 16) | (unsigned(p.color.g) << 8) | p.color.b);
    }
    assert(colors.size() >= 3);
    const auto &db = MaterialDB::getInstance();
    if (kind == Kind::Hammer || kind == Kind::Table)
      assert(materials == std::set<int>({db.getId("Wood"), db.getId("Metal")}));
    else {
      assert(materials == std::set<int>({db.getId("Glass")}));
      const int middle = stamp.width / 2;
      const auto interior = flood(occupied, stamp.width, stamp.height, middle, false);
      assert(std::find(interior.begin(), interior.end(),
                       (stamp.height / 2) * stamp.width + middle) != interior.end());
      assert(occupied[(stamp.height - 1) * stamp.width + middle]);
      for (const int index : interior)
        assert(index % stamp.width > 0 && index % stamp.width < stamp.width - 1 &&
               index / stamp.width < stamp.height - 1);
    }
  }
}
void zeroGravityComposition() {
  const auto stamp = SandboxObjects::makeStamp(Kind::Hammer);
  const int width = 96, height = 96;
  std::vector<Particle> cells(width * height);
  std::array<std::vector<float>, 8> fields;
  for (auto &field : fields)
    field.resize(cells.size());
  for (const auto &cell : stamp.cells)
    cells[(cell.y + 20) * width + cell.x + 20] = cell.particle;
  RigidBodySystem rigid;
  RigidBodySystem::Grid grid{width,
                             height,
                             cells,
                             {&fields[0], &fields[1]},
                             {&fields[2], &fields[3]},
                             {&fields[4], &fields[5]},
                             {&fields[6], &fields[7]}};
  rigid.synchronize(grid);
  assert(rigid.bodyCount() == 1);
  const auto initial = rigid.body(0);
  for (int i = 0; i < 120; ++i)
    assert(rigid.step(grid, 1.f / 60, 0));
  assert(rigid.bodyCount() == 1);
  const auto body = rigid.body(0);
  assert(body.cells.size() == stamp.cells.size());
  assert(std::hypot(body.x - initial.x, body.y - initial.y) < .01f);
  assert(std::abs(body.vx) < .01f && std::abs(body.vy) < .01f && std::abs(body.omega) < .01f);
}
void composedInstances() {
  World world(128, 128);
  world.createLaboratory(7104);
  world.setGravityScale(0);
  const auto hammer = SandboxObjects::makeStamp(Kind::Hammer);
  assert(Construction::pasteAtomic(world, hammer, {20, 20}));
  assert(Construction::pasteAtomic(world, hammer, {29, 20}));
  const auto a = world.getParticle(23, 30).assemblyId, b = world.getParticle(32, 30).assemblyId;
  assert(a && b && a != b);
  world.update(World::fixedTimeStep());
  assert(world.getRigidBodies().bodyCount() == 3);
  assert(world.captureSnapshot().humans.empty());
  for (std::size_t i = 0; i < world.getRigidBodies().bodyCount(); ++i) {
    const auto body = world.getRigidBodies().body(i);
    if (body.anchored) {
      assert(body.cells.front().particle.assemblyId == 0);
      continue;
    }
    assert(std::isfinite(body.x) && std::isfinite(body.y) && std::isfinite(body.vx) &&
           std::isfinite(body.vy));
    assert(body.cells.size() == hammer.cells.size());
    std::set<int> materials;
    for (const auto &cell : body.cells)
      materials.insert(cell.particle.matId);
    assert(materials.size() == 2);
  }
  auto copied = Construction::copyRegion(world, {20, 20}, {28, 43});
  assert(copied.cells.size() == hammer.cells.size() && copied.bodies.size() == 1 &&
         copied.humans.empty());
  const auto originalCopy = copied;
  for (int i = 0; i < 4; ++i)
    Construction::rotateClockwise(copied);
  assert(copied.width == originalCopy.width && copied.height == originalCopy.height);
  for (std::size_t i = 0; i < copied.cells.size(); ++i) {
    assert(copied.cells[i].x == originalCopy.cells[i].x &&
           copied.cells[i].y == originalCopy.cells[i].y);
    assert(sameColor(copied.cells[i].particle.color, originalCopy.cells[i].particle.color));
  }
  Construction::rotateClockwise(copied);
  assert(Construction::pasteAtomic(world, copied, {60, 20}));
  assert(world.getParticle(60 + copied.cells.front().x, 20 + copied.cells.front().y).assemblyId !=
         a);
  world.update(World::fixedTimeStep());
  assert(world.getRigidBodies().bodyCount() == 4);
  const auto path = testTempFile("matterbloom-native-prefabs-v15.mbw");
  const auto before = world.captureSnapshot();
  assert(world.save(path));
  World loaded(64, 64);
  assert(loaded.load(path));
  const auto after = loaded.captureSnapshot();
  assert(after.humans.empty());
  assert(after.grid.size() == before.grid.size() &&
         after.rigidBodies.size() == before.rigidBodies.size());
  for (std::size_t i = 0; i < before.grid.size(); ++i) {
    const auto &p = before.grid[i];
    const auto &q = after.grid[i];
    assert(p.matId == q.matId && sameColor(p.color, q.color) && p.assemblyId == q.assemblyId &&
           p.partId == q.partId && p.tissue == q.tissue);
  }
  std::filesystem::remove(path);
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  nativeGeometry();
  zeroGravityComposition();
  composedInstances();
  std::cout
      << "Native prefab scale, openings, composition, isolation, rotation and persistence passed\n";
}
