#include "SandboxObjects.h"
#include "PrefabImpactValidation.h"
#include "MaterialDB.h"
#include "MaterialImpact.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <map>

namespace {
struct Fixture {
  int w = 128, h = 160, floor = 144;
  std::vector<Particle> particles = std::vector<Particle>(w * h);
  std::array<std::vector<float>, 8> fields;
  RigidBodySystem rigid;
  Fixture() {
    for (auto &f : fields)
      f.resize(w * h);
    auto &db = MaterialDB::getInstance();
    for (int y = floor; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        auto &p = particles[y * w + x];
        p.matId = db.getId("Wall");
        p.anchored = true;
      }
  }
  RigidBodySystem::Grid grid() {
    return {w,
            h,
            particles,
            {&fields[0], &fields[1]},
            {&fields[2], &fields[3]},
            {&fields[4], &fields[5]},
            {&fields[6], &fields[7]}};
  }
  void place(SandboxObjects::Kind kind, int gap) {
    const auto stamp = SandboxObjects::makeStamp(kind);
    for (const auto &c : stamp.cells)
      particles[(floor - gap - stamp.height + c.y) * w + 48 + c.x] = c.particle;
    auto g = grid();
    rigid.synchronize(g);
  }
  int bodies() const {
    int n = 0;
    for (std::size_t i = 0; i < rigid.bodyCount(); ++i)
      if (!rigid.body(i).anchored)
        ++n;
    return n;
  }
  double damage() const {
    double n = 0;
    for (const auto &p : particles)
      if (p.assemblyId)
        n += p.damage;
    return n;
  }
  void tick(int n) {
    auto g = grid();
    for (int i = 0; i < n; ++i)
      assert(rigid.step(g, 1.f / 60, 1));
  }
};
}
void uprightContents() {
  auto &db = MaterialDB::getInstance();
  World world(128, 160);
  assert(PrefabImpactValidation::arrange(world, SandboxObjects::Kind::Bottle, 0));
  const int water = db.getId("Water");
  for (int y = 143; y < 149; ++y)
    for (int x = 51; x <= 52; ++x)
      world.setParticle(x, y, water);
  for (int tick = 0; tick < 180; ++tick)
    world.update(World::fixedTimeStep());
  double volume = 0;
  for (int y = 0; y < 160; ++y)
    for (int x = 0; x < 128; ++x) {
      const auto p = world.getParticle(x, y);
      if (p.matId != water)
        continue;
      volume += p.volume;
      assert(x >= 49 && x <= 53 && y >= 139 && y <= 150);
    }
  const auto state = world.captureSnapshot();
  double vapor = 0;
  for (float v : state.atmosphericVapor)
    vapor += v;
  for (float v : state.atmosphericCloud)
    vapor += v;
  assert(std::abs(volume + vapor - 12) < 1e-4 && volume > 11);
  assert(PrefabImpactValidation::pieces(world) == 1 && PrefabImpactValidation::damage(world) == 0);
  std::cout << "Upright bottle holds liquid; water=" << volume << " vapor=" << vapor << '\n';
}
void worldCadence() {
  for (int scene = 0; scene < 3; ++scene) {
    World::Snapshot reference;
    for (int hz : {30, 60, 120}) {
      World world(128, 160);
      const auto kind = scene == 2 ? SandboxObjects::Kind::Table : SandboxObjects::Kind::Bottle;
      assert(PrefabImpactValidation::arrange(world, kind,
                                             scene == 1   ? 40
                                             : scene == 0 ? 4
                                                          : 0,
                                             scene == 2));
      const auto before = world.captureSnapshot();
      for (int i = 0; i < hz * 3; ++i)
        world.update(1.f / hz);
      const auto state = world.captureSnapshot();
      assert(world.getSimulationSteps() == 180);
      assert(PrefabImpactValidation::conserved(world, before));
      if (scene == 1)
        assert(PrefabImpactValidation::pieces(world) > 1);
      else
        assert(PrefabImpactValidation::pieces(world) == 1 &&
               PrefabImpactValidation::damage(world) == 0);
      if (scene == 2) {
        const int metal = MaterialDB::getInstance().getId("Metal");
        int count = 0;
        for (int i = 0; i < int(state.grid.size()); ++i)
          if (state.grid[i].matId == metal && !state.grid[i].assemblyId) {
            ++count;
            assert(i / world.getWidth() <= world.getHeight() - 8 - 18);
          }
        assert(count == 16);
      }
      if (hz == 30)
        reference = state;
      else {
        assert(state.grid.size() == reference.grid.size() &&
               state.rigidBodies.size() == reference.rigidBodies.size());
        for (std::size_t i = 0; i < state.grid.size(); ++i) {
          assert(state.grid[i].matId == reference.grid[i].matId);
          assert(std::abs(state.grid[i].damage - reference.grid[i].damage) < 1e-6f);
        }
        for (std::size_t i = 0; i < state.rigidBodies.size(); ++i) {
          assert(std::abs(state.rigidBodies[i].x - reference.rigidBodies[i].x) < 1e-5f);
          assert(std::abs(state.rigidBodies[i].y - reference.rigidBodies[i].y) < 1e-5f);
          assert(std::abs(state.rigidBodies[i].angle - reference.rigidBodies[i].angle) < 1e-5f);
        }
      }
    }
  }
  std::cout << "World weak/strong impact and loaded table agree at30/60/120Hz\n";
}
int main(int argc, char **) {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  for (const auto kind : {SandboxObjects::Kind::Bottle, SandboxObjects::Kind::Vase,
                          SandboxObjects::Kind::Hammer, SandboxObjects::Kind::Table})
    for (int gap : {0, 1, 2, 4, 40, 80}) {
      Fixture f;
      f.place(kind, gap);
      std::map<int, double> before;
      for (const auto &p : f.particles)
        if (p.matId)
          before[p.matId] += p.volume;
      f.tick(180);
      std::map<int, double> after;
      for (const auto &p : f.particles)
        if (p.matId)
          after[p.matId] += p.volume;
      assert(before == after);
      if (argc == 1) {
        if (gap <= 4)
          assert(f.bodies() == 1 && f.damage() == 0);
        if (gap >= 40 &&
            (kind == SandboxObjects::Kind::Bottle || kind == SandboxObjects::Kind::Vase))
          assert(f.bodies() > 1 && f.damage() > 0);
      }
      std::cout << SandboxObjects::definition(kind).label << ",gap=" << gap
                << ",bodies=" << f.bodies() << ",damage=" << f.damage() << '\n';
    }
  if (argc == 1) {
    for (const char *name : {"Glass", "Wood", "Metal", "Flesh", "Bone"}) {
      const auto &m = db.getMaterial(name);
      assert(m.impactToughness == MaterialImpact::defaultToughness(m));
      assert(m.impactYieldSpeed == MaterialImpact::defaultYieldSpeed(m));
    }
    worldCadence();
    uprightContents();
  }
}
