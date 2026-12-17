#pragma once
#include "World.h"
#include "SandboxObjects.h"
#include "ConstructionTools.h"
#include <cmath>
#include <filesystem>
#include <ostream>

inline bool validateSandbox(World &world, const std::filesystem::path &savePath,
                            std::ostream &report) {
  auto &db = MaterialDB::getInstance();
  world.resize(128, 96);
  world.createLaboratory(617);
  const int metal = db.getId("Metal"), wood = db.getId("Wood"), stone = db.getId("Stone");
  if (!metal || !wood || !stone)
    return false;
  for (int y = 31; y < 35; ++y)
    for (int x = 18; x < 64; ++x) {
      world.setParticle(x, y, metal);
      world.getParticleRef(x, y).anchored = true;
    }
  Construction::Stamp stamp;
  stamp.width = 20;
  stamp.height = 4;
  for (int y = 0; y < 4; ++y)
    for (int x = 0; x < 20; ++x) {
      Construction::Cell cell;
      cell.x = x;
      cell.y = y;
      cell.particle.matId = wood;
      cell.particle.color = db.getMaterial(wood).baseColor;
      stamp.cells.push_back(cell);
    }
  bool passed = Construction::pasteAtomic(world, stamp, {52, 58});
  for (int y = 54; y < 66; ++y)
    for (int x = 24; x < 29; ++x) {
      world.setParticle(x, y, stone);
      world.getParticleRef(x, y).anchored = true;
    }
  passed = passed && world.connect(RigidBodySystem::ConnectionType::Hinge, 53, 59, 26, 59, 1e8f);
  report << "initial paste/link=" << passed
         << " joints=" << world.getRigidBodies().connections().size()
         << " bodies=" << world.getRigidBodies().bodyCount() << '\n';
  const double supplied = world.electrify(20, 32, 2, 1200);
  double initialQ = 0;
  for (const auto &p : world.getParticles())
    initialQ += p.electricCharge;
  world.wind = 3;
  for (int i = 0; i < 90; ++i)
    world.update(World::fixedTimeStep());
  double charge = 0;
  for (const auto &p : world.getParticles())
    charge += p.electricCharge;
  const double transmitted = world.getElectricity().potential(world.getParticle(40, 32));
  passed = passed && supplied > 0 && initialQ > 0 && charge > 0 && charge <= initialQ * 1.00001 &&
           transmitted > 1;
  passed = passed && world.getRigidBodies().connections().size() == 1 &&
           world.getWindField().sample(90, 20).x > 0;
  const auto snapshot = world.captureSnapshot();
  passed = passed && world.save(savePath);
  World loaded(64, 64);
  passed = passed && loaded.load(savePath);
  double loadedCharge = 0;
  for (const auto &p : loaded.getParticles())
    loadedCharge += p.electricCharge;
  passed = passed && loadedCharge == charge && loaded.getRigidBodies().connections().size() == 1;
  passed = passed &&
           loaded.getWindField().velocities().size() == world.getWindField().velocities().size();
  world.discharge(40, 32, 40);
  world.disconnectAt(53, 59, 50);
  world.restoreSnapshot(snapshot);
  double restored = 0;
  for (const auto &p : world.getParticles())
    restored += p.electricCharge;
  passed = passed && restored == charge && world.getRigidBodies().connections().size() == 1;
  report << "Sandbox integration passed=" << passed << " suppliedJ=" << supplied
         << " Qinitial=" << initialQ << " Qremaining=" << charge
         << " contactPotentialV=" << transmitted
         << " joints=" << world.getRigidBodies().connections().size() << '\n';
  return passed;
}
