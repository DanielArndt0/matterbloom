#pragma once

#include "Particle.h"
#include "HumanState.h"
#include "RigidBodySystem.h"
#include <vector>

class World;

namespace Construction {
struct Point {
  int x = 0, y = 0;
};
enum class Shape { Line, Rectangle, Circle };
struct Cell {
  int x = 0, y = 0;
  Particle particle;
  float temperature = 0, humidity = 0, nutrients = 0, soilWater = 0;
};
struct Stamp {
  int width = 0, height = 0;
  std::vector<Cell> cells;
  std::vector<RigidBodySystem::BodyState> bodies;
  std::vector<RigidBodySystem::ConnectionState> connections;
  std::vector<HumanState> humans;
  bool empty() const { return cells.empty(); }
};

std::vector<Point> shapeCells(Shape shape, Point a, Point b, bool filled, int thickness = 1);
Stamp copyRegion(const World &world, Point a, Point b);
void rotateClockwise(Stamp &stamp);
bool canPaste(const World &world, const Stamp &stamp, Point origin, bool replaceUnanchored = false);
bool pasteAtomic(World &world, const Stamp &stamp, Point origin, bool replaceUnanchored = false);
bool paintAtomic(World &world, const std::vector<Point> &points, int material,
                 bool anchored = false, bool replaceUnanchored = false);
}
