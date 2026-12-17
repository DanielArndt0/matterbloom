#include "MaterialImpact.h"
#include "../src/MaterialDB.h"
#include <algorithm>
#include <utility>

MaterialDB::MaterialDB() {
  fallbackMaterial.id = 0;
  fallbackMaterial.name = "Empty";
  fallbackMaterial.state = MatterState::Special;
  fallbackMaterial.baseColor = sf::Color::Black;
  fallbackMaterial.density = 0;
  for (int i = 0; i < MAX_MATERIALS; ++i) {
    materialsArr[i] = fallbackMaterial;
    for (int j = 0; j < MAX_MATERIALS; ++j)
      hasReactionArr[i][j] = false;
  }
  nameToId["Empty"] = 0;
}

void MaterialDB::loadMaterials(const std::string &) {
  nameToId.clear();
  nameToId["Empty"] = 0;
  maxMaterialId = 0;
  for (int i = 0; i < MAX_MATERIALS; ++i) {
    materialsArr[i] = fallbackMaterial;
    transitionsArr[i].clear();
    std::fill(std::begin(hasReactionArr[i]), std::end(hasReactionArr[i]), false);
  }
  struct Entry {
    int id;
    const char *name;
    MatterState state;
    float density;
  };
  const Entry entries[] = {{1, "Sand", MatterState::Granular, 1.5f},
                           {2, "Water", MatterState::Liquid, 1.0f},
                           {3, "Wall", MatterState::Solid, 1.0f},
                           {4, "Wood", MatterState::Solid, 1.0f},
                           {5, "Fire", MatterState::Plasma, -1.0f},
                           {6, "Smoke", MatterState::Gas, -0.5f},
                           {7, "Oil", MatterState::Liquid, 0.8f},
                           {8, "Acid", MatterState::Liquid, 1.1f},
                           {9, "Stone", MatterState::Solid, 2.5f},

                           {11, "Soil", MatterState::Granular, 1.4f},
                           {12, "Gravel", MatterState::Granular, 2.0f},
                           {13, "Silt", MatterState::Granular, 1.1f},
                           {14, "Salt", MatterState::Granular, 1.3f},
                           {15, "Ash", MatterState::Granular, 0.5f},
                           {16, "Charcoal", MatterState::Granular, 1.2f},

                           {19, "Compost", MatterState::Granular, 1.2f},
                           {20, "Clay", MatterState::Solid, 2.0f},
                           {21, "Brick", MatterState::Solid, 2.5f},
                           {22, "Glass", MatterState::Solid, 2.2f},
                           {23, "Metal", MatterState::Solid, 5.0f},
                           {24, "Rust", MatterState::Solid, 4.5f},
                           {25, "Rubber", MatterState::Solid, 1.2f},

                           {29, "Ice", MatterState::Solid, 0.9f},
                           {30, "Mud", MatterState::Liquid, 1.6f},
                           {31, "Saltwater", MatterState::Liquid, 1.1f},
                           {32, "Fuel", MatterState::Liquid, 0.7f},
                           {33, "Resin", MatterState::Liquid, 1.2f},
                           {34, "Alkali", MatterState::Liquid, 1.0f},
                           {35, "Lava", MatterState::Liquid, 3.0f},
                           {40, "Steam", MatterState::Gas, -0.8f},
                           {41, "ToxicGas", MatterState::Gas, -0.4f},

                           {43, "Basalt", MatterState::Solid, 3.0f},
                           {44, "Obsidian", MatterState::Solid, 2.4f},
                           {45, "MoltenMetal", MatterState::Liquid, 5.1f},
                           {46, "Hydrogen", MatterState::Gas, -0.95f},
                           {47, "CarbonDioxide", MatterState::Gas, -0.15f},
                           {48, "MoltenGlass", MatterState::Liquid, 2.2f},

                           {52, "Sandstone", MatterState::Solid, 2.1f},
                           {53, "Limestone", MatterState::Solid, 2.5f},
                           {54, "Granite", MatterState::Solid, 2.7f},
                           {55, "Shale", MatterState::Solid, 2.4f},
                           {56, "IronOre", MatterState::Solid, 4.0f},
                           {57, "CopperOre", MatterState::Solid, 3.6f},
                           {58, "Coal", MatterState::Solid, 1.5f},
                           {59, "Quartz", MatterState::Solid, 2.6f},

                           {67, "FracturedRock", MatterState::Granular, 2.4f},
                           {68, "Peat", MatterState::Granular, 0.8f},
                           {69, "Concrete", MatterState::Solid, 2.5f},
                           {70, "ReinforcedConcrete", MatterState::Solid, 3.1f},
                           {71, "Cement", MatterState::Granular, 1.45f},
                           {72, "FreshConcrete", MatterState::Liquid, 2.5f},
                           {73, "GreenConcrete", MatterState::Solid, 2.5f},
                           {74, "Flesh", MatterState::Solid, 1.05f},
                           {75, "Bone", MatterState::Solid, 1.85f},
                           {76, "Blood", MatterState::Liquid, 1.06f}};
  for (const auto &entry : entries) {
    auto &m = materialsArr[entry.id];
    m.id = entry.id;
    m.name = entry.name;
    if (m.name == "Metal")
      m.electricalConductivity = 1000000.0f;
    if (m.name == "MoltenMetal")
      m.electricalConductivity = 500000.0f;
    if (m.name == "Water")
      m.electricalConductivity = 0.005f;
    if (m.name == "Saltwater")
      m.electricalConductivity = 5.0f;
    if (m.name == "Acid")
      m.electricalConductivity = 3.0f;
    if (m.name == "Alkali")
      m.electricalConductivity = 2.0f;
    if (m.name == "Mud")
      m.electricalConductivity = 0.02f;
    if (m.name == "Lava")
      m.electricalConductivity = 0.1f;
    if (m.name == "MoltenGlass")
      m.electricalConductivity = 0.005f;
    if (m.name == "Rust")
      m.electricalConductivity = 0.001f;
    if (m.name == "ReinforcedConcrete")
      m.electricalConductivity = 0.05f;
    if (m.name == "Concrete")
      m.electricalConductivity = 1e-05f;
    if (m.name == "IronOre")
      m.electricalConductivity = 0.1f;
    if (m.name == "CopperOre")
      m.electricalConductivity = 0.5f;
    if (m.name == "Charcoal")
      m.electricalConductivity = 0.001f;
    if (m.name == "Coal")
      m.electricalConductivity = 0.0001f;
    if (m.name == "Ice")
      m.electricalConductivity = 1e-06f;

    m.state = entry.state;
    m.density = entry.density;
    m.gasDensityRatio = std::max(0.05f, 1.0f + entry.density);
    if (m.name == "CarbonDioxide")
      m.gasDensityRatio = 1.52f;
    if (m.name == "Hydrogen")
      m.gasDensityRatio = 0.07f;
    m.baseColor = sf::Color(80, 150, 100);
    if (m.name == "Sand")
      m.baseColor = sf::Color(219, 195, 114);
    else if (m.name == "Soil")
      m.baseColor = sf::Color(90, 60, 40);
    else if (m.name == "Stone")
      m.baseColor = sf::Color(123, 139, 149);
    else if (m.name == "Water")
      m.baseColor = sf::Color(58, 143, 203);
    else if (m.name == "Wood")
      m.baseColor = sf::Color(125, 87, 53);
    else if (m.name == "Lava")
      m.baseColor = sf::Color(242, 91, 29);
    else if (m.name == "Fire")
      m.baseColor = sf::Color(255, 139, 39);
    else if (m.name == "Ice")
      m.baseColor = sf::Color(178, 219, 241);
    m.dispersionRate = 2;
    nameToId[m.name] = m.id;
    maxMaterialId = std::max(maxMaterialId, m.id);
  }
  materialsArr[5].lifetime = 40;
  materialsArr[6].lifetime = 100;
  materialsArr[40].lifetime = 200;
  materialsArr[35].initialTemperature = 1.0f;
  materialsArr[5].initialTemperature = 1.0f;
  materialsArr[29].initialTemperature = -0.70f;
  materialsArr[40].initialTemperature = 0.72f;
  materialsArr[45].initialTemperature = 0.95f;
  materialsArr[48].initialTemperature = 0.91f;
  materialsArr[2].heatCapacity = 3.8f;
  materialsArr[2].thermalConductivity = 0.36f;
  for (int id : {69, 72, 73}) {
    materialsArr[id].heatCapacity = 1.9f;
    materialsArr[id].thermalConductivity = .35f;
  }
  materialsArr[71].baseColor = sf::Color(153, 149, 132);
  materialsArr[72].baseColor = sf::Color(126, 139, 139);
  materialsArr[73].baseColor = sf::Color(144, 155, 154);
  materialsArr[72].viscosity = .89f;
  materialsArr[72].electricalConductivity = .03f;
  materialsArr[73].electricalConductivity = .005f;
  for (int id : {74, 75, 76})
    materialsArr[id].initialTemperature = .121125f;
  materialsArr[74].baseColor = sf::Color(195, 151, 135);
  materialsArr[74].friction = .72f;
  materialsArr[74].cohesion = .58f;
  materialsArr[74].pressureResistance = .16f;
  materialsArr[74].porosity = .02f;
  materialsArr[74].permeability = .001f;
  materialsArr[74].heatCapacity = 3.5f;
  materialsArr[74].thermalConductivity = .28f;
  materialsArr[74].electricalConductivity = .3f;
  materialsArr[74].electricalLeakage = .025f;
  materialsArr[75].baseColor = sf::Color(225, 218, 190);
  materialsArr[75].friction = .58f;
  materialsArr[75].cohesion = .72f;
  materialsArr[75].pressureResistance = .38f;
  materialsArr[75].heatCapacity = 1.3f;
  materialsArr[75].thermalConductivity = .12f;
  materialsArr[75].electricalConductivity = .03f;
  materialsArr[75].electricalLeakage = .015f;
  materialsArr[76].baseColor = sf::Color(132, 29, 40);
  materialsArr[76].viscosity = .22f;
  materialsArr[76].dispersionRate = 3;
  materialsArr[76].surfaceTension = .32f;
  materialsArr[76].turbulence = .12f;
  materialsArr[76].compressibility = .018f;
  materialsArr[76].pressureResponse = 1.05f;
  materialsArr[76].heatCapacity = 3.6f;
  materialsArr[76].thermalConductivity = .3f;
  materialsArr[76].electricalConductivity = .7f;
  materialsArr[76].electricalLeakage = .025f;
  for (int id : {1, 11, 12, 13, 19, 20, 52, 55, 68}) {
    materialsArr[id].porosity = id == 11 ? 0.45f : id == 68 ? 0.68f : 0.22f;
    materialsArr[id].permeability = id == 20 ? 0.08f : id == 11 ? 0.55f : 0.37f;
  }
  materialsArr[4].flammability = true;
  materialsArr[4].ignitionTemperature = 0.55f;
  materialsArr[4].ignitionProbability = 0.08f;
  transitionsArr[2] = {{0.57f, 1.0f, 40, 0.018f, -0.12f}, {-1.0f, -0.46f, 29, 0.12f, 0.04f}};
  transitionsArr[29] = {{-0.15f, 1.0f, 2, 0.16f, -0.06f}};
  transitionsArr[40] = {{-1.0f, 0.21f, 2, 0.055f, 0.06f}};
  transitionsArr[35] = {{-1.0f, 0.47f, 43, 0.035f, 0.0f}};
  transitionsArr[23] = {{0.87f, 1.0f, 45, 0.07f, 0.0f}};
  transitionsArr[1] = {{0.82f, 1.0f, 48, 0.025f, 0.0f}};
  transitionsArr[22] = {{0.91f, 1.0f, 48, 0.012f, 0.0f}};
  transitionsArr[45] = {{-1.0f, 0.63f, 23, 0.13f, 0.0f}};
  transitionsArr[48] = {{-1.0f, 0.57f, 22, 0.15f, 0.0f}};
  for (int id = 0; id < MAX_MATERIALS; ++id) {
    auto &m = materialsArr[id];
    m.impactYieldSpeed = MaterialImpact::defaultYieldSpeed(m);
    m.impactToughness = MaterialImpact::defaultToughness(m);
    m.hasTransitions = !transitionsArr[id].empty();
  }
}
void MaterialDB::loadReactions(const std::string &) {
  for (auto &row : hasReactionArr)
    std::fill(std::begin(row), std::end(row), false);
  auto add = [&](ReactionDef reaction) {
    reactionsArr[reaction.reagent1][reaction.reagent2] = reaction;
    hasReactionArr[reaction.reagent1][reaction.reagent2] = true;
    std::swap(reaction.reagent1, reaction.reagent2);
    std::swap(reaction.product1, reaction.product2);
    reactionsArr[reaction.reagent1][reaction.reagent2] = reaction;
    hasReactionArr[reaction.reagent1][reaction.reagent2] = true;
  };
  add({2, 35, 40, 44, 1.0f});
  add({14, 2, 0, 31, 1.0f});
  add({35, 1, 35, 48, 1.0f});
  add({5, 20, 5, 21, 1.0f, 0.35f});
  add({8, 23, 46, 24, 1.0f});
  add({5, 46, 5, 5, 1.0f, -1.0f, 1.0f, 0.0f, 1.0f, 0.18f});
}
const MaterialDef &MaterialDB::getMaterial(int id) const {
  return id >= 0 && id < MAX_MATERIALS ? materialsArr[id] : fallbackMaterial;
}
const MaterialDef &MaterialDB::getMaterial(const std::string &name) const {
  return getMaterial(getId(name));
}
int MaterialDB::getId(const std::string &name) const {
  const auto it = nameToId.find(name);
  return it == nameToId.end() ? 0 : it->second;
}
size_t MaterialDB::getMaterialCount() const { return nameToId.size(); }
const ReactionDef *MaterialDB::getReaction(int a, int b) const {
  if (a < 0 || a >= MAX_MATERIALS || b < 0 || b >= MAX_MATERIALS)
    return nullptr;
  return hasReactionArr[a][b] ? &reactionsArr[a][b] : nullptr;
}
const std::vector<TransitionDef> &MaterialDB::getTransitions(int materialId) const {
  static const std::vector<TransitionDef> empty;
  return materialId >= 0 && materialId < MAX_MATERIALS ? transitionsArr[materialId] : empty;
}
