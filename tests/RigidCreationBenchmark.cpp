#include "RigidBodySystem.h"
#include "MaterialDB.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <vector>
#include <stdexcept>

namespace {
using Clock = std::chrono::steady_clock;
void require(bool value) {
  if (!value)
    throw std::runtime_error("Rigid creation physical invariant failed");
}
void sample(int side, int iteration) {
  const int width = side + 16, height = side + 16;
  std::vector<Particle> grid(width * height);
  std::array<std::vector<float>, 8> fields;
  for (auto &f : fields)
    f.resize(grid.size());
  const auto &m = MaterialDB::getInstance().getMaterial("Metal");
  double volume = 0;
  for (int y = 0; y < side; ++y)
    for (int x = 0; x < side; ++x)
      if (x % 2 == 0 || y % 2 == 0) {
        auto &p = grid[(y + 8) * width + x + 8];
        p.matId = m.id;
        p.color = m.baseColor;
        p.volume = 1;
        ++volume;
      }
  RigidBodySystem rigid;
  RigidBodySystem::Grid g{width,
                          height,
                          grid,
                          {&fields[0], &fields[1]},
                          {&fields[2], &fields[3]},
                          {&fields[4], &fields[5]},
                          {&fields[6], &fields[7]}};
  const auto start = Clock::now();
  rigid.synchronize(g);
  const double sync = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
  const double creation = rigid.stats().createMs;
  require(rigid.bodyCount() == 1 && rigid.body(0).cells.size() == std::size_t(volume));
  const auto initial = rigid.body(0);
  double cx = 0, cy = 0;
  for (const auto &c : initial.cells) {
    cx += c.localX;
    cy += c.localY;
  }
  cx /= volume;
  cy /= volume;
  double inertia = 0;
  for (const auto &c : initial.cells) {
    const double x = c.localX - cx, y = c.localY - cy;
    inertia += x * x + y * y + 1. / 6;
  }
  const double mass = volume * m.density * 1000 * .08 * .08;
  const double physicalInertia = inertia * m.density * 1000 * .08 * .08 * .08 * .08;
  require(rigid.applyImpulse(g, 8, 8, float(mass), 0));
  const auto accelerated = rigid.body(0);
  const double expectedOmega = -(8 - initial.y - cy) * .08 * mass / physicalInertia;
  require(std::abs(accelerated.vx - 12.5) < 1e-4 &&
          std::abs(accelerated.omega - expectedOmega) < 1e-4);
  const auto stepping = Clock::now();
  require(rigid.step(g, 1.f / 60, 0));
  const double step = std::chrono::duration<double, std::milli>(Clock::now() - stepping).count();
  double after = 0;
  for (const auto &p : grid)
    if (p.matId == m.id)
      after += p.volume;
  require(after == volume && rigid.bodyCount() == 1);
  std::cout << side << ',' << iteration << ',' << volume << ',' << rigid.stats().dynamicShapes
            << ',' << sync << ',' << creation << ',' << step << ',' << rigid.body(0).x << ','
            << rigid.body(0).y << ',' << rigid.body(0).angle << '\n';
}
}
int main(int argc, char **argv) {
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  const int side = argc > 1 ? std::stoi(argv[1]) : 128, repeats = argc > 2 ? std::stoi(argv[2]) : 5;
  if (side < 16 || side > 256 || repeats < 1 || repeats > 20)
    return 2;
  std::cout << std::fixed << std::setprecision(6)
            << "side,iteration,volume,shapes,synchronize_ms,create_ms,step_ms,x,y,angle\n";
  for (int i = 0; i < repeats; ++i)
    sample(side, i);
}
