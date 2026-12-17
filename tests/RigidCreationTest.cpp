#include "RigidBodySystem.h"
#include "MaterialDB.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <map>
#include <vector>

namespace {
struct Board {
  int w = 192, h = 160;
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
  void lattice(int side, bool composite) {
    auto &db = MaterialDB::getInstance();
    int age = 1;
    for (int y = 0; y < side; ++y)
      for (int x = 0; x < side; ++x)
        if (x % 2 == 0 || y % 2 == 0) {
          const int index = (40 + y) * w + 16 + x;
          auto &p = cells[index];
          p.matId = db.getId(composite && x < side / 3 ? "Wood" : "Metal");
          p.color = db.getMaterial(p.matId).baseColor;
          p.assemblyId = 1;
          p.partId = 1;
          p.age = age++;
          p.electricCharge = p.age * .000001f;
          for (int f = 0; f < 8; ++f)
            fields[f][index] = .05f + (p.age % 17) * .01f + f * .005f;
        }
  }
};
struct Payload {
  int material;
  float volume, charge;
  sf::Color color;
  std::array<float, 8> fields;
};
using Payloads = std::map<int, Payload>;
Payloads payloads(const Board &b) {
  Payloads result;
  for (std::size_t i = 0; i < b.cells.size(); ++i)
    if (b.cells[i].assemblyId == 1) {
      const auto &p = b.cells[i];
      Payload item{p.matId, p.volume, p.electricCharge, p.color, {}};
      for (int f = 0; f < 8; ++f)
        item.fields[f] = b.fields[f][i];
      assert(result.emplace(p.age, item).second);
    }
  return result;
}
void samePayload(const Payloads &a, const Payloads &b) {
  assert(a.size() == b.size());
  for (const auto &entry : a) {
    const auto found = b.find(entry.first);
    assert(found != b.end());
    const auto &x = entry.second;
    const auto &y = found->second;
    assert(x.material == y.material && x.volume == y.volume && x.charge == y.charge);
    assert(x.color.r == y.color.r && x.color.g == y.color.g && x.color.b == y.color.b &&
           x.color.a == y.color.a);
    assert(x.fields == y.fields);
  }
}
std::array<double, 4> massProperties(const RigidBodySystem::BodyState &b) {
  auto &db = MaterialDB::getInstance();
  double mass = 0, cx = 0, cy = 0, inertia = 0;
  for (const auto &c : b.cells) {
    const double m =
        db.getMaterial(c.particle.matId).density * 1000 * .08 * .08 * c.particle.volume;
    mass += m;
    cx += m * c.localX;
    cy += m * c.localY;
  }
  cx /= mass;
  cy /= mass;
  for (const auto &c : b.cells) {
    const double m =
        db.getMaterial(c.particle.matId).density * 1000 * .08 * .08 * c.particle.volume;
    const double x = c.localX - cx, y = c.localY - cy;
    inertia += m * (x * x + y * y + c.particle.volume / 6.) * .08 * .08;
  }
  return {mass, cx, cy, inertia};
}
void compositeMassAndInitialVelocity() {
  Board source;
  source.lattice(32, true);
  auto g = source.grid();
  source.rigid.synchronize(g);
  const auto before = payloads(source);
  auto state = source.rigid.exportState();
  assert(state.size() == 1);
  state[0].vx = 4.25f;
  state[0].vy = -1.5f;
  state[0].omega = .4f;
  auto sample = [&](float dx, float dy) {
    Board b;
    auto copy = state;
    for (auto &body : copy) {
      body.x += dx;
      body.y += dy;
      for (auto &c : body.cells) {
        c.localX -= dx;
        c.localY -= dy;
        const auto index = c.gridIndex;
        b.cells[index] = c.particle;
        for (int f = 0; f < 8; ++f)
          b.fields[f][index] = source.fields[f][index];
      }
    }
    auto local = b.grid();
    b.rigid.restoreState(copy, local);
    const auto initial = b.rigid.body(0);
    assert(initial.vx == 4.25f && initial.vy == -1.5f && initial.omega == .4f);
    samePayload(before, payloads(b));
    const auto props = massProperties(initial);
    const float jx = static_cast<float>(props[0] * .08 * 1.75),
                jy = static_cast<float>(-props[0] * .08 * .5);
    const double rx = (16 - initial.x - props[1]) * .08, ry = (40 - initial.y - props[2]) * .08;
    const double expectedOmega = initial.omega + (rx * jy - ry * jx) / props[3];
    assert(b.rigid.applyImpulse(local, 16, 40, jx, jy));
    const auto changed = b.rigid.body(0);
    assert(std::abs(changed.vx - (initial.vx + jx / props[0] / .08)) < 1e-5);
    assert(std::abs(changed.vy - (initial.vy + jy / props[0] / .08)) < 1e-5);
    assert(std::abs(changed.omega - expectedOmega) < 1e-5);
    for (int i = 0; i < 6; ++i)
      assert(b.rigid.step(local, 1.f / 60, 0));
    assert(b.rigid.bodyCount() == 1 && b.rigid.stats().dynamicShapes > 100);
    samePayload(before, payloads(b));
    return changed;
  };
  const auto centered = sample(0, 0), shifted = sample(37, -12);
  assert(std::abs(centered.vx - shifted.vx) < 1e-5f && std::abs(centered.vy - shifted.vy) < 1e-5f);
  assert(std::abs(centered.omega - shifted.omega) < 1e-5f);
  std::cout << "Multifixture composite mass, COM impulse, initial velocity and origin invariance "
               "passed\n";
}
struct MaterialScope {
  MaterialDef &target;
  MaterialDef original;
  explicit MaterialScope(MaterialDef &m) : target(m), original(m) {}
  ~MaterialScope() { target = original; }
};
void highSpeedThinWall() {
  auto &db = MaterialDB::getInstance();
  auto &metal = const_cast<MaterialDef &>(db.getMaterial("Metal"));
  MaterialScope restore(metal);
  metal.impactYieldSpeed = 1000;
  Board b;
  b.lattice(32, false);
  const auto before = payloads(b);
  const int wall = db.getId("Wall");
  for (int y = 0; y < b.h; ++y) {
    auto &p = b.cells[y * b.w + 96];
    p.matId = wall;
    p.anchored = true;
  }
  auto g = b.grid();
  b.rigid.synchronize(g);
  auto states = b.rigid.exportState();
  bool prepared = false;
  for (auto &body : states)
    if (!body.anchored) {
      body.vx = 400 / .08f;
      body.vy = 0;
      body.omega = 2;
      prepared = true;
    }
  assert(prepared);
  b.rigid.restoreState(states, g);
  bool contacted = false;
  for (int tick = 0; tick < 12; ++tick) {
    assert(b.rigid.step(g, 1.f / 60, 0));
    samePayload(before, payloads(b));
    for (int y = 0; y < b.h; ++y)
      for (int x = 0; x < b.w; ++x)
        if (b.cells[y * b.w + x].assemblyId == 1)
          assert(x < 96);
    for (int y = 0; y < b.h; ++y)
      assert(b.cells[y * b.w + 96].matId == wall && b.cells[y * b.w + 96].anchored);
    contacted = contacted || b.rigid.eventSerial() > 0;
  }
  assert(contacted);
  int moving = 0;
  for (std::size_t i = 0; i < b.rigid.bodyCount(); ++i)
    if (!b.rigid.body(i).anchored)
      ++moving;
  assert(moving == 1 && b.rigid.stats().dynamicShapes > 100);
  std::cout
      << "Multifixture CCD stops 400m/s rotating body at one-cell wall and conserves payload\n";
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  compositeMassAndInitialVelocity();
  highSpeedThinWall();
  std::cout << "Rigid fixture creation preserves physical mass, motion, CCD and fields\n";
}
