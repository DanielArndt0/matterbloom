#pragma once
#include "ConstructionTools.h"

namespace SandboxObjects {
enum class Kind {
  Beam,
  Plate,
  Block,
  Weight,
  Gate,
  Valve,
  Crate,
  Chair,
  Table,
  Barrel,
  Bottle,
  Vase,
  BrickWall,
  Hammer,
  Anvil,
  Pipe,
  Ramp,
  Wheel,
  GlassPanel,
  Pistol,
  Rifle,
  Shotgun,
  Human
};
struct Definition {
  Kind kind;
  const char *label;
  const char *material;
  int width, height;
  bool weapon = false;
};
int count();
const Definition &definition(Kind kind);
bool isWeapon(Kind kind);
bool hasPixelPrefab(Kind kind);
const char *composition(Kind kind);
Construction::Stamp makeStamp(Kind kind, int material = 0, int width = 0, int height = 0);
std::vector<Construction::Point> cut(Construction::Point a, Construction::Point b,
                                     int thickness = 1);
std::vector<Construction::Point> drill(Construction::Point center, int radius);
}
