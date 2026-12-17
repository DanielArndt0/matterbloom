#include "RigidBodySystem.h"
#include "MaterialDB.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

namespace {
using Groups = std::vector<std::vector<int>>;
struct Board {
  int w = 128, h = 128;
  std::vector<Particle> cells = std::vector<Particle>(w * h);
  std::array<std::vector<float>, 8> fields;
  RigidBodySystem rigid;
  Board() {
    for (auto &f : fields)
      f.resize(cells.size());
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
  void rectangle(int x, int y, bool damaged = false) {
    const int metal = MaterialDB::getInstance().getId("Metal");
    for (int yy = 0; yy < 6; ++yy)
      for (int xx = 0; xx < 8; ++xx) {
        auto &p = cells[(y + yy) * w + x + xx];
        p.matId = metal;
        p.age = 1 + yy * 8 + xx;
        p.damage = damaged ? .65f * (.32f + .8f * .72f + .8f * .58f) : 0;
      }
    auto g = grid();
    rigid.synchronize(g);
  }
  Groups groups() const {
    Groups result;
    for (std::size_t i = 0; i < rigid.bodyCount(); ++i) {
      std::vector<int> ids;
      for (const auto &c : rigid.body(i).cells)
        ids.push_back(c.particle.age);
      std::sort(ids.begin(), ids.end());
      result.push_back(ids);
    }
    std::sort(result.begin(), result.end());
    return result;
  }
};
Groups relocated(int dx, int dy, int turns) {
  Board source;
  source.rectangle(40, 40);
  const auto original = source.rigid.exportState();
  assert(original.size() == 1);
  Board target;
  auto states = original;
  const float angle = turns * 1.5707963267948966f;
  for (auto &b : states) {
    b.x += dx;
    b.y += dy;
    b.angle = angle;
    for (auto &c : b.cells) {
      const int x = int(std::lround(b.x + c.localX * std::cos(angle) - c.localY * std::sin(angle)));
      const int y = int(std::lround(b.y + c.localX * std::sin(angle) + c.localY * std::cos(angle)));
      c.gridIndex = y * target.w + x;
      target.cells[c.gridIndex] = c.particle;
    }
  }
  auto g = target.grid();
  target.rigid.restoreState(states, g);
  for (auto &p : target.cells)
    if (p.matId)
      p.damage = .65f * (.32f + .8f * .72f + .8f * .58f);
  target.rigid.synchronize(g);
  return target.groups();
}
}
void originShiftKeepsInertia() {
  Board source;
  source.rectangle(40, 40);
  const auto state = source.rigid.exportState();
  auto sample = [&](float dx, float dy) {
    Board b;
    auto moved = state;
    for (auto &body : moved) {
      body.x += dx;
      body.y += dy;
      for (auto &cell : body.cells) {
        cell.localX -= dx;
        cell.localY -= dy;
        b.cells[cell.gridIndex] = cell.particle;
      }
    }
    auto g = b.grid();
    b.rigid.restoreState(moved, g);
    assert(b.rigid.applyImpulse(g, 40, 40, 100, 0));
    return b.rigid.body(0);
  };
  const auto a = sample(0, 0), b = sample(20, 10);
  std::cout << "Origin shift angular velocity=" << a.omega << " / " << b.omega << std::endl;
  assert(std::abs(a.omega - b.omega) < 1e-5f);
  assert(std::abs(a.vx - b.vx) < 1e-5f && std::abs(a.vy - b.vy) < 1e-5f);
}
void realRasterKeepsFrame() {
  const auto reference = relocated(0, 0, 0);
  for (int ticks : {30, 60}) {
    Board b;
    b.rectangle(40, 40);
    auto state = b.rigid.exportState();
    const float initialX = state.front().x;
    state.front().vx = 5;
    state.front().vy = 1;
    state.front().omega = .6f;
    auto g = b.grid();
    b.rigid.restoreState(state, g);
    for (int tick = 0; tick < ticks; ++tick)
      assert(b.rigid.step(g, 1.f / 60, 0));
    assert(b.rigid.bodyCount() == 1 && b.rigid.body(0).x > initialX + 1 &&
           std::abs(b.rigid.body(0).angle) > .1f);
    for (auto &p : b.cells)
      if (p.matId)
        p.damage = .65f * (.32f + .8f * .72f + .8f * .58f);
    b.rigid.synchronize(g);
    assert(b.groups() == reference);
  }
  std::cout << "Actual moving and rotating raster preserves material partitions\n";
}
void heterogeneousBirth() {
  Board b;
  const int metal = MaterialDB::getInstance().getId("Metal");
  std::array<double, 4> before{}, after{};
  for (int y = 0; y < 6; ++y)
    for (int x = 0; x < 8; ++x) {
      auto &p = b.cells[(40 + y) * b.w + 40 + x];
      p.matId = metal;
      p.age = 1 + y * 8 + x;
      const double vx = x < 3 ? 3 - .2 * (y - 2.5) : x > 4 ? -2 + .3 * (y - 2.5) : x == 3 ? 8 : -5;
      const double vy = x < 3 ? 1 + .2 * (x - 1) : x > 4 ? -.5 - .3 * (x - 6) : x == 3 ? 1 : -1;
      p.velocityX = static_cast<float>(vx / 60);
      p.velocityY = static_cast<float>(vy / 60);
      p.damage = x == 3 || x == 4 ? 8 : 0;
      const double px = p.velocityX * 60, py = p.velocityY * 60;
      before[0] += px;
      before[1] += py;
      before[2] += (40 + x) * py - (40 + y) * px;
      before[3] += .5 * (px * px + py * py);
    }
  auto g = b.grid();
  b.rigid.synchronize(g);
  assert(b.rigid.bodyCount() == 14);
  for (std::size_t i = 0; i < b.rigid.bodyCount(); ++i) {
    const auto &r = b.rigid.body(i);
    double cx = 0, cy = 0;
    for (const auto &c : r.cells) {
      cx += c.localX;
      cy += c.localY;
    }
    cx /= r.cells.size();
    cy /= r.cells.size();
    if (r.cells.size() == 18) {
      const bool left = (r.cells.front().particle.age - 1) % 8 < 3;
      assert(std::abs(r.vx - (left ? 3 : -2)) < 1e-5 && std::abs(r.vy - (left ? 1 : -.5)) < 1e-5);
    } else {
      assert(r.cells.size() == 1);
      const bool left = (r.cells.front().particle.age - 1) % 8 == 3;
      assert(std::abs(r.vx - (left ? 8 : -5)) < 1e-5 && std::abs(r.vy - (left ? 1 : -1)) < 1e-5);
    }
    for (const auto &c : r.cells) {
      const double x = r.x + c.localX, y = r.y + c.localY;
      const double vx = r.vx - r.omega * (c.localY - cy), vy = r.vy + r.omega * (c.localX - cx);
      after[0] += vx;
      after[1] += vy;
      after[2] += x * vy - y * vx + r.omega / 6.;
      after[3] += .5 * (vx * vx + vy * vy) + r.omega * r.omega / 12.;
    }
  }
  for (int i = 0; i < 3; ++i)
    assert(std::abs(before[i] - after[i]) < 1e-5 * std::max(1., std::abs(before[i])));
  assert(after[3] <= before[3] * (1 + 1e-6));
  std::cout << "Heterogeneous birth keeps component velocities and momentum; energy=" << before[3]
            << " -> " << after[3] << '\n';
}
int main(int argc, char **) {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  const auto reference = relocated(0, 0, 0);
  for (int dx : {0, 3, 17})
    for (int dy : {0, 7})
      for (int turn : {0, 1, 2, 3}) {
        const auto current = relocated(dx, dy, turn);
        std::cout << "pose=" << dx << ',' << dy << ',' << turn << " pieces=" << current.size()
                  << " equal=" << (current == reference) << std::endl;
        if (argc == 1)
          assert(current == reference);
      }
  originShiftKeepsInertia();
  realRasterKeepsFrame();
  heterogeneousBirth();
  Groups born;
  for (int dx : {0, 3, 17}) {
    Board b;
    b.rectangle(40 + dx, 40, true);
    if (dx == 0)
      born = b.groups();
    else if (argc == 1)
      assert(b.groups() == born);
  }
}
