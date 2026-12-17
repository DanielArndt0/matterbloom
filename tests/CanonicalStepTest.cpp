#include "CanonicalStepValidation.h"
#include "TempPaths.h"
#include <iostream>

int main() {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  CanonicalStepValidation::run(std::cout);
  World world(96, 96);
  CanonicalStepValidation::arrange(world);
  auto snapshot = world.captureSnapshot();
  snapshot.pendingSimulationSeconds = 1. / 60. - 5e-10;
  world.restoreSnapshot(snapshot);
  const auto path = testTempFile("matterbloom-canonical-step.mbw");
  CanonicalStepValidation::require(world.save(path), "save failed");
  world.advanceFixedStep();
  CanonicalStepValidation::require(world.getSimulationSteps() == snapshot.simulationSteps + 1,
                                   "single step exceeded one tick");
  CanonicalStepValidation::require(world.captureSnapshot().pendingSimulationSeconds ==
                                       snapshot.pendingSimulationSeconds,
                                   "single step consumed legacy fraction");
  const auto digest = CanonicalStepValidation::stateDigest(world);
  CanonicalStepValidation::require(world.load(path), "load failed");
  world.advanceFixedStep();
  CanonicalStepValidation::require(CanonicalStepValidation::stateDigest(world) == digest,
                                   "save/load changed single step");
  world.restoreSnapshot(snapshot);
  world.advanceFixedStep();
  CanonicalStepValidation::require(CanonicalStepValidation::stateDigest(world) == digest,
                                   "undo changed single step");
  std::filesystem::remove(path);
  std::cout << "Single step preserves near-full remainder, save/load and undo\n";
}
