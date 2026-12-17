#include "World.h"
#include "Units.h"
#include <cassert>
#include <cmath>
#include <iostream>

namespace {
struct Board {
  World::Snapshot snapshot;
  RigidBodySystem rigid;
  std::array<std::vector<float>, 8> fields;
  RigidBodySystem::HumanControl control;
  double consumed = 0, estimatedWork = 0, estimateExcess = 0;
  explicit Board(int top = 72) {
    World original(128, 128);
    original.createLaboratory(721);
    assert(original.spawnHuman(64, top));
    snapshot = original.captureSnapshot();
    for (auto &field : fields)
      field.assign(snapshot.grid.size(), .06f);

    auto view = grid();
    rigid.restoreState(snapshot.rigidBodies, view);
    rigid.restoreConnections(snapshot.connections);
    control.assemblyId = 1;
    control.strength.fill(1);
    control.vitality = 1;
    control.energyJ = 3000000;
  }
  RigidBodySystem::Grid grid() {
    return {128,
            128,
            snapshot.grid,
            {&fields[0], &fields[1]},
            {&fields[2], &fields[3]},
            {&fields[4], &fields[5]},
            {&fields[6], &fields[7]}};
  }
  void tick(int count, bool active = true, float gravity = 1) {
    for (int i = 0; i < count; ++i) {
      rigid.setHumanControls(active ? std::vector<RigidBodySystem::HumanControl>{control}
                                    : std::vector<RigidBodySystem::HumanControl>{});
      auto view = grid();
      assert(rigid.step(view, 1.f / 60, gravity));
      for (const auto &work : rigid.humanWork()) {
        assert(work.positiveWorkJ <= control.energyJ + 1e-5);
        assert(work.positiveWorkJ >= 0 && work.dissipatedJ >= 0);
        assert(std::isfinite(work.motorWorkEstimateJ) &&
               std::isfinite(work.motorBoundErrorEstimateJ));
        assert(work.motorBoundErrorEstimateJ >= 0);
        estimatedWork += work.motorWorkEstimateJ;
        estimateExcess += work.motorBoundErrorEstimateJ;
        control.energyJ = std::max(0., control.energyJ - work.positiveWorkJ);
        consumed += work.positiveWorkJ;
      }
      control.phase += 1.f / 60;
    }
  }
  const RigidBodySystem::BodyState &part(int id) const {
    for (std::size_t b = 0; b < rigid.bodyCount(); ++b) {
      const auto &body = rigid.body(b);
      if (!body.cells.empty() && body.cells.front().particle.partId == id)
        return body;
    }
    assert(false);
    return rigid.body(0);
  }
  double angularMomentum() const {
    double total = 0;
    for (std::size_t b = 0; b < rigid.bodyCount(); ++b) {
      const auto &r = rigid.body(b);
      if (r.anchored)
        continue;
      for (const auto &c : r.cells) {
        const double m = MaterialDB::getInstance().getMaterial(c.particle.matId).density * 1000. *
                         c.particle.volume * Units::CellMeters * Units::CellMeters;
        const double x = r.x + std::cos(r.angle) * c.localX - std::sin(r.angle) * c.localY,
                     y = r.y + std::sin(r.angle) * c.localX + std::cos(r.angle) * c.localY;
        const double vx = r.vx - r.omega * (y - r.y), vy = r.vy + r.omega * (x - r.x);
        total += m * ((x - 64) * vy - (y - 60) * vx) * Units::CellMeters * Units::CellMeters;
        total += m * Units::CellMeters * Units::CellMeters / 6 * r.omega;
      }
    }
    return total;
  }
};
void stance() {
  Board active;
  active.tick(60);
  auto agrid = active.grid();
  assert(active.rigid.applyImpulse(agrid, int(std::round(active.part(2).x)),
                                   int(std::round(active.part(2).y)), 10, 0));
  active.tick(180);
  std::cout << "active angle=" << active.part(2).angle << " y=" << active.part(2).y
            << " input=" << active.consumed << " estimate=" << active.estimatedWork
            << " excessEstimate=" << active.estimateExcess << std::endl;
  assert(active.rigid.connections().size() == 12);
  assert(std::abs(active.part(2).angle) < .35f && active.part(2).y < 98);
  assert(active.rigid.humanWork().front().supported && active.consumed > 0);
  auto state = active.rigid.exportState();
  auto connections = active.rigid.connections();
  active.rigid = RigidBodySystem();
  auto restored = active.grid();
  active.rigid.restoreState(state, restored);
  active.rigid.restoreConnections(connections);
  active.tick(240);
  assert(active.rigid.connections().size() == 12);
  assert(std::abs(active.part(2).angle) < .35f && active.part(2).y < 98);
  active.control.strength[7] = active.control.strength[9] = 0;
  active.control.vitality = 0;
  active.tick(240);
  assert(active.part(2).y > 100 && !active.rigid.humanWork().front().supported);
}
void energyAndAir() {
  Board air(20), passive(20);
  air.tick(10);
  passive.tick(10, false);
  assert(!air.rigid.humanWork().front().supported && air.consumed == 0);
  assert(air.part(2).y > 34 && air.part(2).y < 40);
  assert(std::abs(air.part(2).y - passive.part(2).y) < 1e-5);
  assert(std::abs(air.angularMomentum() - passive.angularMomentum()) < 1e-6);
  for (std::size_t b = 0; b < air.rigid.bodyCount(); ++b)
    if (!air.rigid.body(b).cells.empty() && air.rigid.body(b).cells.front().particle.assemblyId)
      assert(!air.rigid.body(b).anchored);
  Board empty;
  empty.control.energyJ = 0;
  empty.tick(60);
  auto egrid = empty.grid();
  assert(empty.rigid.applyImpulse(egrid, int(std::round(empty.part(2).x)),
                                  int(std::round(empty.part(2).y)), 10, 0));
  empty.tick(180);
  assert(empty.consumed == 0 && empty.part(2).y > 100);
  Board limited;
  limited.control.energyJ = 5;
  limited.tick(240);
  assert(limited.consumed <= 5.000001 && limited.control.energyJ >= 0);
}
}
int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  stance();
  energyAndAir();
}
