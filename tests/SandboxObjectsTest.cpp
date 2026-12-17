#include "SandboxObjects.h"
#include "RigidBodySystem.h"
#include "MaterialDB.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {
struct Board {
  int w = 128, h = 160;
  std::vector<Particle> cells = std::vector<Particle>(w * h);
  std::array<std::vector<float>, 8> fields;
  RigidBodySystem rigid;
  Board() {
    for (auto &field : fields)
      field.resize(cells.size());
    for (int y = 30; y < 40; ++y)
      for (int x = 48; x < 52; ++x) {
        cells[y * w + x].matId = MaterialDB::getInstance().getId("Metal");
        cells[y * w + x].color =
            MaterialDB::getInstance().getMaterial(cells[y * w + x].matId).baseColor;
      }
  }
  RigidBodySystem::Grid grid() {
    return {w,
            h,
            cells,
            {&fields[0], &fields[1]},
            {&fields[2], &fields[3]},
            {&fields[4], &fields[5]},
            {&fields[6], &fields[7]}};
  }
  void tick(int n, float gravity = 1) {
    auto g = grid();
    for (int i = 0; i < n; ++i)
      assert(rigid.step(g, 1.f / 60, gravity));
  }
  double volume() const {
    double v = 0;
    for (const auto &p : cells)
      if (p.matId)
        v += p.volume;
    return v;
  }
  bool link(RigidBodySystem::ConnectionType type, float strength = 1e8f) {
    auto g = grid();
    return rigid.connect(g, type, 49, 20, 49, 34, strength, 3, .8f, strength);
  }
};
using Type = RigidBodySystem::ConnectionType;
void hingeAndWeld() {
  Board hinge;
  assert(hinge.link(Type::Hinge));
  auto g = hinge.grid();
  assert(hinge.rigid.applyImpulse(g, 49, 34, 300, 0));
  hinge.tick(30);
  assert(hinge.rigid.connections().size() == 1);
  const auto &hv = hinge.rigid.connectionViews().front();
  assert(std::hypot(hv.ax - hv.bx, hv.ay - hv.by) < .3f);
  assert(std::abs(hinge.rigid.body(0).angle) > .01f);
  assert(hinge.volume() == 40);
  Board weld;
  assert(weld.link(Type::Weld));
  const auto initial = weld.rigid.body(0);
  auto wg = weld.grid();
  assert(weld.rigid.applyImpulse(wg, 49, 34, 300, 0));
  weld.tick(60);
  assert(weld.rigid.connections().size() == 1);
  assert(std::abs(weld.rigid.body(0).angle - initial.angle) < .005f);
  assert(std::hypot(weld.rigid.body(0).x - initial.x, weld.rigid.body(0).y - initial.y) < .2f);
}
void springAndRope() {
  Board spring;
  assert(spring.link(Type::Spring));
  spring.tick(90);
  const auto &s = spring.rigid.connectionViews().front();
  assert(std::hypot(s.bx - s.ax, s.by - s.ay) > s.state.length + .05f);
  assert(std::hypot(s.bx - s.ax, s.by - s.ay) < s.state.length + 2);
  assert(s.force > 100);
  Board rope;
  assert(rope.link(Type::Rope));
  rope.tick(90);
  const auto &r = rope.rigid.connectionViews().front();
  assert(std::hypot(r.bx - r.ax, r.by - r.ay) < r.state.length + .3f);
  assert(rope.volume() == 40);
}
void breakResetAndRestore() {
  Board board;
  assert(board.link(Type::Rope, 1));
  board.tick(3);
  assert(board.rigid.connections().empty());
  assert(board.rigid.stats().brokenConnections == 1);
  assert(board.volume() == 40);
  Board saved;
  assert(saved.link(Type::Weld));
  saved.tick(5);
  const auto bodies = saved.rigid.exportState();
  const auto links = saved.rigid.connections();
  auto g = saved.grid();
  saved.rigid.restoreState(bodies, g);
  assert(saved.rigid.connections().empty());
  saved.rigid.restoreConnections(links);
  saved.tick(5);
  assert(saved.rigid.connections().size() == 1);
  assert(saved.rigid.connections()[0].id == links[0].id);
  assert(saved.rigid.disconnectAt(49, 20, 1) == 1);
  assert(saved.rigid.connections().empty());
  saved.rigid.reset();
  assert(saved.rigid.connections().empty());
  assert(saved.rigid.connectionViews().empty());
}
void geometryAndInvalidation() {
  auto &db = MaterialDB::getInstance();
  assert(SandboxObjects::count() >= 23);
  for (int object = 0; object < SandboxObjects::count(); ++object) {
    const auto kind = static_cast<SandboxObjects::Kind>(object);
    if (kind == SandboxObjects::Kind::Human)
      continue;
    const auto &info = SandboxObjects::definition(kind);
    assert(info.label && info.material && info.width > 0 && info.height > 0);
    auto stamp = SandboxObjects::makeStamp(kind, db.getId("Wood"), 12, 8);
    assert(!stamp.empty());
    assert(stamp.width == info.width && stamp.height == info.height);
    const auto natural = SandboxObjects::makeStamp(kind);
    assert(!natural.empty());
    std::vector<unsigned char> occupied(natural.width * natural.height, 0);
    for (const auto &cell : natural.cells) {
      assert(!cell.particle.anchored && cell.particle.volume == 1);
      assert(cell.temperature >= -1 && cell.temperature <= 1);
      occupied[cell.y * natural.width + cell.x] = 1;
    }
    std::vector<int> queue{natural.cells.front().y * natural.width + natural.cells.front().x};
    occupied[queue[0]] = 0;
    for (std::size_t head = 0; head < queue.size(); ++head) {
      const int index = queue[head], x = index % natural.width, y = index / natural.width;
      const int neighbors[] = {x ? index - 1 : -1, x + 1 < natural.width ? index + 1 : -1,
                               y ? index - natural.width : -1,
                               y + 1 < natural.height ? index + natural.width : -1};
      for (int neighbor : neighbors)
        if (neighbor >= 0 && occupied[neighbor]) {
          occupied[neighbor] = 0;
          queue.push_back(neighbor);
        }
    }
    if (queue.size() != natural.cells.size())
      std::cerr << "Disconnected object " << info.label << '\n';
    assert(queue.size() == natural.cells.size());
    const auto size = stamp.cells.size();
    Construction::rotateClockwise(stamp);
    assert(stamp.cells.size() == size);
  }
  assert(SandboxObjects::makeStamp(SandboxObjects::Kind::Block, db.getId("Water")).empty());
  assert(!SandboxObjects::cut({0, 0}, {10, 0}, 3).empty());
  assert(!SandboxObjects::drill({5, 5}, 3).empty());
  Board board;
  assert(board.link(Type::Hinge));
  for (int y = 30; y < 40; ++y)
    for (int x = 48; x < 52; ++x) {
      board.cells[y * board.w + x] = {};
      board.rigid.invalidate(y * board.w + x);
    }
  board.tick(1);
  assert(board.rigid.connections().empty());
  assert(board.rigid.connectionViews().empty());
  auto g = board.grid();
  assert(!board.rigid.connect(g, Type::Spring, 1, 1, 2, 2));
  assert(!board.rigid.connect(g, Type::Hinge, std::numeric_limits<float>::infinity(), 0, 2, 2));
}
void chargedBodyMovesWithPayload() {
  Board board;
  auto g = board.grid();
  board.rigid.synchronize(g);
  double charge = 0;
  for (int y = 30; y < 40; ++y)
    for (int x = 48; x < 52; ++x) {
      const float q = (x - 47) * .001f;
      board.cells[y * board.w + x].electricCharge = q;
      charge += q;
    }
  const auto previous = board.rigid.body(0);
  board.rigid.synchronize(g);
  assert(board.rigid.body(0).vx == previous.vx && board.rigid.body(0).vy == previous.vy);
  assert(board.rigid.applyImpulse(g, 49, 34, 600, 200));
  board.tick(30, 0);
  double stored = 0, published = 0;
  for (const auto &cell : board.rigid.body(0).cells)
    stored += cell.particle.electricCharge;
  for (const auto &p : board.cells)
    published += p.electricCharge;
  assert(std::abs(stored - charge) < 1e-8 && std::abs(published - charge) < 1e-8);
  assert(board.rigid.body(0).x > previous.x + 1);
  assert(board.volume() == 40);
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  geometryAndInvalidation();
  hingeAndWeld();
  springAndRope();
  breakResetAndRestore();
  chargedBodyMovesWithPayload();
  std::cout
      << "Sandbox joints preserve matter, constrain motion, break by SI load and restore safely\n";
}
