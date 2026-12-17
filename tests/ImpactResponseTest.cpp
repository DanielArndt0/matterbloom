#include "SandboxObjects.h"
#include "MaterialDB.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <map>

namespace {
struct Fixture {
  int w = 128, h = 160;
  std::vector<Particle> cells = std::vector<Particle>(w * h);
  std::array<std::vector<float>, 8> fields;
  RigidBodySystem rigid;
  Fixture() {
    for (auto &f : fields)
      f.resize(w * h);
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
  void rect(int x, int y, int width, int height, int material, bool anchored = false) {
    for (int yy = y; yy < y + height; ++yy)
      for (int xx = x; xx < x + width; ++xx) {
        auto &p = cells[yy * w + xx];
        p = {};
        p.matId = material;
        p.anchored = anchored;
        p.color = MaterialDB::getInstance().getMaterial(material).baseColor;
      }
  }
  void step(int n, float gravity = 0) {
    auto g = grid();
    for (int i = 0; i < n; ++i)
      assert(rigid.step(g, 1.f / 60, gravity));
  }
  int moving() const {
    int n = 0;
    for (std::size_t i = 0; i < rigid.bodyCount(); ++i)
      n += !rigid.body(i).anchored;
    return n;
  }
  std::map<int, double> volumes() const {
    std::map<int, double> v;
    for (const auto &p : cells)
      if (p.matId)
        v[p.matId] += p.volume;
    return v;
  }
};

void localizedContact() {
  auto &db = MaterialDB::getInstance();
  const int glass = db.getId("Glass");
  Fixture f;
  f.rect(40, 40, 8, 24, glass);
  f.rect(0, 76, 128, 4, db.getId("Wall"), true);
  for (int y = 40; y < 64; ++y)
    for (int x = 40; x < 48; ++x) {
      auto &p = f.cells[y * f.w + x];
      p.velocityY = 12 / (60 * .08f);
      p.age = 1000 + y - 40;
    }
  const auto before = f.volumes();
  for (int i = 0; i < 15 && !f.rigid.eventSerial(); ++i)
    f.step(1);
  assert(f.rigid.eventSerial() > 0);
  int damaged = 0;
  for (const auto &p : f.cells)
    if (p.matId == glass) {
      if (p.damage > 0) {
        ++damaged;
        assert(p.age >= 1015);
      }
      if (p.age < 1008)
        assert(p.damage == 0);
    }
  assert(damaged > 0 && damaged < 8 * 12);
  assert(f.volumes() == before);
  std::cout << "Localized impact damaged cells=" << damaged << '\n';
}

void hammerAgainstBottleNeck() {
  auto &db = MaterialDB::getInstance();
  const int glass = db.getId("Glass");
  Fixture f;
  const auto hammer = SandboxObjects::makeStamp(SandboxObjects::Kind::Hammer);
  const auto bottle = SandboxObjects::makeStamp(SandboxObjects::Kind::Bottle);
  for (const auto &cell : hammer.cells) {
    auto p = cell.particle;
    p.assemblyId = 1;
    p.velocityX = 12 / (60 * .08f);
    f.cells[(60 + cell.y) * f.w + 40 + cell.x] = p;
  }
  for (const auto &cell : bottle.cells) {
    auto p = cell.particle;
    p.assemblyId = 2;
    p.age = cell.y;
    f.cells[(60 + cell.y) * f.w + 72 + cell.x] = p;
  }
  const auto before = f.volumes();
  for (int i = 0; i < 20 && !f.rigid.eventSerial(); ++i)
    f.step(1);
  assert(f.rigid.eventSerial() > 0);
  assert(f.volumes() == before);
  int neckDamage = 0, remoteIntact = 0;
  for (const auto &p : f.cells)
    if (p.matId == glass) {
      if (p.damage > 0) {
        assert(p.age < 12);
        ++neckDamage;
      }
      if (p.age >= 12) {
        assert(p.damage == 0);
        ++remoteIntact;
      }
    }
  assert(neckDamage > 0 && remoteIntact > 0);
  f.step(1);
  assert(f.volumes() == before);
  int glassBodies = 0, largestGlassBody = 0, maxRemoteInOneBody = 0;
  for (std::size_t i = 0; i < f.rigid.bodyCount(); ++i) {
    const auto &b = f.rigid.body(i);
    const int glassCells = static_cast<int>(std::count_if(
        b.cells.begin(), b.cells.end(), [&](const auto &c) { return c.particle.matId == glass; }));
    if (glassCells) {
      ++glassBodies;
      largestGlassBody = std::max(largestGlassBody, glassCells);
    }
    const int remoteCells =
        static_cast<int>(std::count_if(b.cells.begin(), b.cells.end(), [&](const auto &c) {
          return c.particle.matId == glass && c.particle.age >= 12;
        }));
    maxRemoteInOneBody = std::max(maxRemoteInOneBody, remoteCells);
  }
  assert(glassBodies > 1 && largestGlassBody >= remoteIntact);
  assert(maxRemoteInOneBody == remoteIntact);
  std::cout << "Native hammer/neck damaged=" << neckDamage << " remote intact=" << remoteIntact
            << " remote same body=" << maxRemoteInOneBody << " glass bodies=" << glassBodies
            << '\n';
}

void materialContrast() {
  auto &db = MaterialDB::getInstance();
  auto collide = [&](int material) {
    Fixture f;
    f.rect(48, 60, 8, 6, material);
    f.rect(0, 76, 128, 4, db.getId("Wall"), true);
    for (auto &p : f.cells)
      if (p.matId == material)
        p.velocityY = 12 / (60 * .08f);
    const auto before = f.volumes();
    f.step(12);
    assert(f.volumes() == before);
    return f.moving();
  };
  const int glass = collide(db.getId("Glass")), metal = collide(db.getId("Metal"));
  std::cout << "Material contrast glass=" << glass << " metal=" << metal << '\n';
  assert(glass > 1 && metal == 1);
}

void composedImpact() {
  auto &db = MaterialDB::getInstance();
  Fixture f;
  f.rect(0, 120, 128, 8, db.getId("Wall"), true);
  const auto stamp = SandboxObjects::makeStamp(SandboxObjects::Kind::Hammer);
  for (const auto &c : stamp.cells) {
    auto p = c.particle;
    p.velocityY = 12 / (60 * .08f);
    f.cells[(70 + c.y) * f.w + 48 + c.x] = p;
  }
  const auto before = f.volumes();
  assert(before.count(db.getId("Wood")) && before.count(db.getId("Metal")));
  f.step(60);
  assert(f.volumes() == before);
  assert(f.moving() > 1);
  for (std::size_t i = 0; i < f.rigid.bodyCount(); ++i) {
    const auto &b = f.rigid.body(i);
    if (b.anchored)
      continue;
    assert(std::isfinite(b.x) && std::isfinite(b.y) && std::isfinite(b.vx) && std::isfinite(b.vy) &&
           std::isfinite(b.omega));
    assert(std::hypot(b.vx, b.vy) < 1000 && std::abs(b.omega) < 1000);
    for (const auto &c : b.cells) {
      assert(c.particle.assemblyId == 1 && c.particle.partId == 1 && c.particle.tissue == 0);
      assert(c.particle.matId == db.getId("Wood") || c.particle.matId == db.getId("Metal"));
    }
  }
  std::cout << "Composite impact preserves material volumes, fragments=" << f.moving() << '\n';
}

std::array<double, 4> conserved(const RigidBodySystem &rigid) {
  std::array<double, 4> values{};
  auto &db = MaterialDB::getInstance();
  for (std::size_t i = 0; i < rigid.bodyCount(); ++i) {
    const auto &b = rigid.body(i);
    if (b.anchored)
      continue;
    const double c = std::cos(b.angle), s = std::sin(b.angle);
    double totalMass = 0, cx = 0, cy = 0;
    for (const auto &p : b.cells) {
      const double mass = db.getMaterial(p.particle.matId).density * p.particle.volume;
      totalMass += mass;
      cx += mass * p.localX;
      cy += mass * p.localY;
    }
    cx /= totalMass;
    cy /= totalMass;
    const double centerX = cx * c - cy * s, centerY = cx * s + cy * c;
    for (const auto &p : b.cells) {
      const double mass = db.getMaterial(p.particle.matId).density * p.particle.volume;
      const double rx = p.localX * c - p.localY * s, ry = p.localX * s + p.localY * c;
      const double x = b.x + rx, y = b.y + ry, vx = b.vx - b.omega * (ry - centerY),
                   vy = b.vy + b.omega * (rx - centerX);
      values[0] += mass * vx;
      values[1] += mass * vy;
      values[2] += mass * (x * vy - y * vx) + mass * b.omega / 6.;
      values[3] += .5 * mass * (vx * vx + vy * vy) + mass * b.omega * b.omega / 12.;
    }
  }
  return values;
}

void fragmentMomentum() {
  Fixture f;
  const auto stamp = SandboxObjects::makeStamp(SandboxObjects::Kind::Hammer);
  for (const auto &c : stamp.cells)
    f.cells[(30 + c.y) * f.w + 40 + c.x] = c.particle;
  auto g = f.grid();
  f.rigid.synchronize(g);
  auto state = f.rigid.exportState();
  assert(state.size() == 1);
  state[0].vx = 3;
  state[0].vy = -2;
  state[0].omega = .7f;
  f.rigid.restoreState(state, g);
  const auto before = conserved(f.rigid);
  const auto volume = f.volumes();
  for (auto &p : f.cells)
    if (p.matId)
      p.damage = 8;
  f.rigid.synchronize(g);
  assert(f.moving() == int(stamp.cells.size()));
  assert(f.volumes() == volume);
  const auto after = conserved(f.rigid);
  for (std::size_t i = 0; i < before.size(); ++i)
    assert(std::abs(before[i] - after[i]) < 1e-4 * std::max(1., std::abs(before[i])));
  f.step(2);
  assert(f.volumes() == volume);
  std::cout << "Composite fragment linear/angular momentum and kinetic energy preserved\n";
}

void symmetricBond() {
  auto &db = MaterialDB::getInstance();
  auto &wood = const_cast<MaterialDef &>(db.getMaterial(db.getId("Wood")));
  auto &metal = const_cast<MaterialDef &>(db.getMaterial(db.getId("Metal")));
  const float wc = wood.cohesion, wr = wood.pressureResistance, mc = metal.cohesion,
              mr = metal.pressureResistance;
  wood.cohesion = wood.pressureResistance = 0;
  metal.cohesion = metal.pressureResistance = 1;
  auto sample = [&](bool mirror) {
    Fixture f;
    for (int x = 40; x < 42; ++x) {
      auto &p = f.cells[40 * f.w + x];
      p.matId = ((x == 40) != mirror) ? wood.id : metal.id;
      p.assemblyId = 1;
      p.partId = 1;
      p.damage = .5f;
    }
    auto g = f.grid();
    f.rigid.synchronize(g);
    return f.moving();
  };
  const int forward = sample(false), reverse = sample(true);
  wood.cohesion = wc;
  wood.pressureResistance = wr;
  metal.cohesion = mc;
  metal.pressureResistance = mr;
  std::cout << "Mixed bond forward=" << forward << " reverse=" << reverse << std::endl;
  assert(forward == reverse && forward == 2);
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  localizedContact();
  hammerAgainstBottleNeck();
  materialContrast();
  composedImpact();
  fragmentMomentum();
  symmetricBond();
  std::cout << "Impact localization, material contrast, composite conservation and symmetric bonds "
               "passed\n";
}
