#include "MaterialDB.h"
#include <cassert>
#include <iostream>

int main(int argc, char **argv) {
  auto &db = MaterialDB::getInstance();
  const char *materials = argc > 1 ? argv[1] : "materials.json";
  const char *reactions = argc > 2 ? argv[2] : "reactions.json";
  db.loadMaterials(materials);
  db.loadReactions(reactions);
  constexpr const char *removed[] = {
      "Roots",       "Web",       "Fabric",       "SporeCloud", "Mycelium", "Shrub",
      "PineNeedles", "ShrubSeed", "MangroveSeed", "PineSeed",   "Life",     "Algae",
      "Flower",      "Grass",     "Moss",         "Plant",      "Seed",     "Mushroom"};
  for (const char *name : removed)
    assert(db.getId(name) == 0);
  for (const char *name : {"Sand", "Water", "Saltwater", "Wood", "Metal", "Glass", "Granite",
                           "Lava", "Ice", "Oil", "Fire", "Hydrogen", "Acid"})
    assert(db.getId(name) > 0);
  assert(db.getId("Water") == 2 && db.getId("Saltwater") == 31);
  const auto &flesh = db.getMaterial("Flesh");
  const auto &bone = db.getMaterial("Bone");
  const auto &blood = db.getMaterial("Blood");
  assert(flesh.id == 74 && bone.id == 75 && blood.id == 76);
  assert(flesh.state == MatterState::Solid && bone.state == MatterState::Solid &&
         blood.state == MatterState::Liquid);
  assert(bone.density > flesh.density && bone.pressureResistance > flesh.pressureResistance);
  assert(blood.electricalConductivity > flesh.electricalConductivity &&
         flesh.electricalConductivity > bone.electricalConductivity);
  assert(blood.viscosity > db.getMaterial("Water").viscosity);
  for (int id : {10, 17, 18, 26, 27, 28, 42, 49, 50, 51, 60, 61, 62, 63, 64, 65, 66}) {
    assert(db.getMaterial(id).id == 0);
    assert(db.getTransitions(id).empty());
  }
  int valid = 0;
  for (int a = 0; a < 256; ++a) {
    if (db.getMaterial(a).id)
      ++valid;
    for (const auto &transition : db.getTransitions(a))
      assert(transition.product == 0 ||
             db.getMaterial(transition.product).id == transition.product);
    for (int b = 0; b < 256; ++b) {
      const auto *reaction = db.getReaction(a, b);
      if (!reaction)
        continue;
      assert(reaction->reagent1 == a && reaction->reagent2 == b);
      for (int id :
           {reaction->reagent1, reaction->reagent2, reaction->product1, reaction->product2})
        assert(id == 0 || db.getMaterial(id).id == id);
    }
  }
  assert(valid == 55 && db.getMaterialCount() == 56);
  assert(db.getReaction(db.getId("Water"), db.getId("Lava")));
  assert(db.getReaction(db.getId("Salt"), db.getId("Water")));
  db.loadMaterials(materials);
  assert(!db.getReaction(db.getId("Water"), db.getId("Lava")));
  db.loadReactions(reactions);
  assert(db.getMaterialCount() == 56 && db.getReaction(db.getId("Water"), db.getId("Lava")));
  std::cout << "Laboratory catalog: 55 materials, retired IDs empty, valid phase/reaction "
               "references and clean reload\n";
}
