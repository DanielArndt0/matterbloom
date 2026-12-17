#include "LiquidSolver.h"
#include "MaterialDB.h"
#include "AqueousMixture.h"
#include "LiquidMixture.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <chrono>
#include <iostream>
#include <limits>
#include <utility>
#include <vector>

namespace {
struct Board {
  int w, h;
  std::vector<Particle> grid;
  std::vector<float> t, humidity, nutrients, soil;
  LiquidSolver solver;
  Board(int width, int height)
      : w(width), h(height), grid(w * h), t(w * h), humidity(w * h), nutrients(w * h), soil(w * h) {
  }
  void set(int x, int y, int id, float volume = 1) {
    auto &p = grid[y * w + x];
    p = Particle{};
    p.matId = id;
    p.volume = volume;
    p.color = MaterialDB::getInstance().getMaterial(id).baseColor;
  }
  void wall(int x, int y) {
    set(x, y, MaterialDB::getInstance().getId("Wall"));
    grid[y * w + x].anchored = true;
  }
  void tick(int n = 1, float gravity = 1) {
    for (int i = 0; i < n; ++i)
      solver.step(w, h, grid, t, humidity, nutrients, soil, gravity);
  }
  double volume(int id) const {
    const LiquidMixture mixture(MaterialDB::getInstance());
    double result = 0;
    for (const auto &p : grid)
      result += mixture.componentVolume(p, id);
    return result;
  }
  double heat(int id) const {
    const LiquidMixture mixture(MaterialDB::getInstance());
    double result = 0;
    for (std::size_t i = 0; i < grid.size(); ++i)
      result += mixture.componentVolume(grid[i], id) * t[i];
    return result;
  }
  double centerY(int id) const {
    double y = 0, v = 0;
    for (int i = 0; i < w * h; ++i)
      if (grid[i].matId == id) {
        y += (i / w) * grid[i].volume;
        v += grid[i].volume;
      }
    return y / v;
  }
  void bounds() const {
    for (const auto &p : grid)
      if (p.matId && MaterialDB::getInstance().getMaterial(p.matId).state == MatterState::Liquid)
        assert(p.volume > 0 && p.volume <= 1.00001f && std::isfinite(p.velocityX) &&
               std::isfinite(p.velocityY));
  }
};
void tank(Board &b) {
  for (int x = 4; x < b.w - 4; ++x)
    b.wall(x, b.h - 5);
  for (int y = 4; y < b.h - 5; ++y) {
    b.wall(4, y);
    b.wall(b.w - 5, y);
  }
}
void closedAndHeat(int water) {
  Board b(48, 48);
  tank(b);
  for (int y = 30; y < 43; ++y)
    for (int x = 5; x < 43; ++x) {
      b.set(x, y, water);
      b.t[y * b.w + x] = static_cast<float>(x) / 48;
    }
  const auto volume = b.volume(water), heat = b.heat(water);
  b.tick(120);
  b.bounds();
  std::cout << "closed volume=" << b.volume(water) << " heat=" << b.heat(water) << '\n';
  assert(std::abs(b.volume(water) - volume) < 0.005);
  assert(std::abs(b.heat(water) - heat) < 0.005);
  for (int x = 0; x < b.w; ++x)
    for (int y = 44; y < b.h; ++y)
      assert(b.grid[y * b.w + x].matId != water);
}
void orifice(int water) {
  Board b(64, 64);
  tank(b);
  for (int y = 6; y < 59; ++y)
    if (y < 54)
      b.wall(32, y);
  for (int y = 20; y < 59; ++y)
    for (int x = 5; x < 32; ++x)
      b.set(x, y, water);
  const auto volume = b.volume(water);
  b.tick(120);
  b.bounds();
  double downstream = 0;
  for (int y = 0; y < 64; ++y)
    for (int x = 33; x < 64; ++x)
      if (b.grid[y * 64 + x].matId == water)
        downstream += b.grid[y * 64 + x].volume;
  std::cout << "orifice volume=" << b.volume(water) << " downstream=" << downstream << '\n';
  assert(downstream > 50);
  assert(std::abs(b.volume(water) - volume) < 0.02);
  for (int y = 6; y < 54; ++y)
    assert(b.grid[y * 64 + 32].matId != water);
}
void freefallAndZero(int water) {
  Board fall(32, 64), zero(32, 64);
  for (int y = 8; y < 12; ++y)
    for (int x = 12; x < 16; ++x) {
      fall.set(x, y, water);
      zero.set(x, y, water);
    }
  const double initial = fall.centerY(water);
  fall.tick(30);
  zero.tick(30, 0);
  std::cout << "drop=" << fall.centerY(water) - initial << " zero=" << zero.centerY(water) - initial
            << '\n';
  assert(fall.centerY(water) > initial + 2);
  assert(std::abs(zero.centerY(water) - initial) < 1e-6);
  assert(std::abs(fall.volume(water) - 16) < 0.002);
}
void cornersAndGas(int water) {
  Board b(16, 16);
  b.set(8, 8, water, 0.8f);
  b.wall(7, 8);
  b.wall(9, 8);
  b.wall(8, 7);
  b.wall(8, 9);
  b.grid[8 * 16 + 8].velocityX = 2;
  b.grid[8 * 16 + 8].velocityY = 2;
  b.tick(30);
  assert(b.grid[8 * 16 + 8].matId == water);
  assert(std::abs(b.volume(water) - .8) < 1e-6);
  Board gas(16, 16);
  const int carbon = MaterialDB::getInstance().getId("CarbonDioxide");
  gas.set(8, 8, water);
  gas.set(8, 9, carbon);
  gas.wall(7, 8);
  gas.wall(9, 8);
  gas.wall(8, 7);
  gas.tick(30);
  assert(gas.grid[9 * 16 + 8].matId == carbon);
  assert(std::abs(gas.volume(water) - 1) < 1e-6);
}
void levels(int water) {
  Board b(48, 48);
  tank(b);
  for (int y = 5; y < 39; ++y)
    b.wall(24, y);
  for (int y = 18; y < 43; ++y)
    for (int x = 5; x < 24; ++x)
      b.set(x, y, water);
  const auto volume = b.volume(water);
  b.tick(600);
  b.bounds();
  double left = 0, right = 0;
  for (int y = 0; y < 48; ++y)
    for (int x = 0; x < 48; ++x)
      if (b.grid[y * 48 + x].matId == water)
        (x < 24 ? left : right) += b.grid[y * 48 + x].volume;
  std::cout << "levels left=" << left << " right=" << right << '\n';
  assert(std::abs(left / 19 - right / 18) < 1.0);
  assert(std::abs(b.volume(water) - volume) < 0.03);
}
void viscosity(int water) {
  auto &db = MaterialDB::getInstance();
  const int resin = db.getId("Resin");
  auto &waterDefinition = const_cast<MaterialDef &>(db.getMaterial(water));
  auto &resinDefinition = const_cast<MaterialDef &>(db.getMaterial(resin));
  const float oldWater = waterDefinition.viscosity, oldResin = resinDefinition.viscosity;
  waterDefinition.viscosity = .08f;
  resinDefinition.viscosity = .98f;
  Board flowing(80, 32), thick(80, 32);
  for (int y = 12; y < 16; ++y)
    for (int x = 12; x < 16; ++x) {
      flowing.set(x, y, water);
      thick.set(x, y, resin);
      flowing.grid[y * 80 + x].velocityX = thick.grid[y * 80 + x].velocityX = .6f;
    }
  flowing.tick(20, 0);
  thick.tick(20, 0);
  auto centerX = [](const Board &b, int id) {
    double sum = 0, volume = 0;
    for (int i = 0; i < b.w * b.h; ++i)
      if (b.grid[i].matId == id) {
        sum += (i % b.w) * b.grid[i].volume;
        volume += b.grid[i].volume;
      }
    return sum / volume;
  };
  const double waterX = centerX(flowing, water), resinX = centerX(thick, resin);
  std::cout << "viscosity waterX=" << waterX << " resinX=" << resinX << '\n';
  assert(waterX > resinX + 2);
  assert(std::abs(flowing.volume(water) - 16) < .001);
  assert(std::abs(thick.volume(resin) - 16) < .001);
  waterDefinition.viscosity = oldWater;
  resinDefinition.viscosity = oldResin;
}
void wave(int water) {
  Board b(64, 48);
  tank(b);
  for (int y = 30; y < 43; ++y)
    for (int x = 5; x < 59; ++x)
      b.set(x, y, water);
  b.tick(40);
  const double volume = b.volume(water);
  for (int x = 8; x < 14; ++x)
    b.grid[30 * 64 + x].velocityY = -.5f;
  b.tick(30);
  float response = 0;
  for (int y = 20; y < 43; ++y)
    for (int x = 40; x < 58; ++x)
      if (b.grid[y * 64 + x].matId == water)
        response = std::max(response, std::abs(b.grid[y * 64 + x].velocityX) +
                                          std::abs(b.grid[y * 64 + x].velocityY));
  std::cout << "wave far response=" << response << '\n';
  assert(response > 1e-4f);
  assert(std::abs(b.volume(water) - volume) < .01);
}
void domainReuse(int water) {
  Board reused(128, 96), fresh(128, 96);
  tank(reused);
  for (int y = 75; y < 91; ++y)
    for (int x = 5; x < 123; ++x)
      reused.set(x, y, water);
  reused.tick(20);
  std::fill(reused.grid.begin(), reused.grid.end(), Particle{});
  reused.tick();
  for (float pressure : reused.solver.pressures())
    assert(pressure == 0);
  for (int y = 8; y < 12; ++y)
    for (int x = 90; x < 94; ++x) {
      reused.set(x, y, water, .8f);
      fresh.set(x, y, water, .8f);
    }
  reused.tick(30);
  fresh.tick(30);
  auto compare = [](const Board &a, const Board &b) {
    for (std::size_t i = 0; i < a.grid.size(); ++i) {
      assert(a.grid[i].matId == b.grid[i].matId);
      if (a.grid[i].matId) {
        assert(std::abs(a.grid[i].volume - b.grid[i].volume) < 1e-6f);
        assert(std::abs(a.grid[i].velocityX - b.grid[i].velocityX) < 1e-6f);
        assert(std::abs(a.grid[i].velocityY - b.grid[i].velocityY) < 1e-6f);
      }
    }
  };
  compare(reused, fresh);
  Board resized(32, 32), reference(32, 32);
  resized.solver = std::move(reused.solver);
  for (int y = 8; y < 12; ++y)
    for (int x = 10; x < 14; ++x) {
      resized.set(x, y, water);
      reference.set(x, y, water);
    }
  resized.tick(30);
  reference.tick(30);
  compare(resized, reference);
  resized.solver.reset();
  const auto before = resized.grid;
  resized.tick();
  for (std::size_t i = 0; i < before.size(); ++i) {
    const auto &now = resized.grid[i];
    if (now.matId != before[i].matId ||
        (now.matId && std::abs(now.volume - before[i].volume) > 1e-7f)) {
      const auto &changed = resized.solver.changedCells();
      assert(std::find(changed.begin(), changed.end(), static_cast<int>(i)) != changed.end());
    }
  }
}
void movingHalo(int water) {
  Board b(96, 96);
  for (int y = 8; y < 24; ++y)
    for (int x = 20; x < 52; ++x) {
      b.set(x, y, water);
      b.grid[y * b.w + x].velocityX = .25f;
    }
  const double volume = b.volume(water), height = b.centerY(water);
  auto energy = [&]() {
    double result = 0;
    for (int i = 0; i < b.w * b.h; ++i)
      if (b.grid[i].matId == water) {
        const auto &p = b.grid[i];
        const double vx = p.velocityX * .08 * 60, vy = p.velocityY * .08 * 60;
        result += p.volume * (.5 * (vx * vx + vy * vy) + 9.81 * .7 * .08 * (b.h - i / b.w));
      }
    return result;
  };
  const double initialEnergy = energy();
  b.tick(60, .7f);
  b.bounds();
  assert(std::abs(b.volume(water) - volume) < .005);
  assert(b.centerY(water) > height + 20);
  assert(energy() <= initialEnergy + volume * 9.81 * .7 * .08 * 2);
}
void tinyMixtures(int water) {
  const float temperature = .31f, humidity = .27f, nutrients = .63f, soil = .19f;
  for (float volume : {std::numeric_limits<float>::denorm_min() * 8, 1e-38f, 1e-20f, .8f}) {
    for (bool moving : {false, true}) {
      Board b(48, 48);
      std::fill(b.t.begin(), b.t.end(), temperature);
      std::fill(b.humidity.begin(), b.humidity.end(), humidity);
      std::fill(b.nutrients.begin(), b.nutrients.end(), nutrients);
      std::fill(b.soil.begin(), b.soil.end(), soil);
      b.set(16, 16, water, volume);
      if (moving) {
        b.grid[16 * b.w + 16].velocityX = .35f;
        b.grid[16 * b.w + 16].velocityY = .21f;
      }
      for (int tick = 0; tick < 30; ++tick) {
        b.tick(1, 0);
        b.bounds();
        for (int i = 0; i < b.w * b.h; ++i)
          if (b.grid[i].matId == water) {
            assert(std::abs(b.t[i] - temperature) < 1e-6f);
            assert(std::abs(b.humidity[i] - humidity) < 1e-6f);
            assert(std::abs(b.nutrients[i] - nutrients) < 1e-6f);
            assert(std::abs(b.soil[i] - soil) < 1e-6f);
            assert(std::abs(b.grid[i].velocityX) <= .350001f);
            assert(std::abs(b.grid[i].velocityY) <= .210001f);
          }
      }
      assert(b.volume(water) > 0);
      if (!moving)
        assert(b.volume(water) == volume);
    }
  }
  std::cout << "Tiny liquid mixtures preserve constant fields without velocity spikes\n";
}
void translatingInterface(int water) {
  auto &definition = const_cast<MaterialDef &>(MaterialDB::getInstance().getMaterial(water));
  const float viscosity = definition.viscosity;
  definition.viscosity = 0;
  for (float vy : {0.f, .17f}) {
    Board b(96, 96);
    for (int y = 24; y < 36; ++y)
      for (int x = 24; x < 40; ++x) {
        b.set(x, y, water);
        auto &p = b.grid[y * b.w + x];
        p.velocityX = .25f;
        p.velocityY = vy;
        b.t[y * b.w + x] = .3f;
        b.humidity[y * b.w + x] = .2f;
        b.nutrients[y * b.w + x] = .7f;
        b.soil[y * b.w + x] = .1f;
      }
    b.tick(60, 0);
    b.bounds();
    double cx = 0, cy = 0, tail = 0, partial = 0, heat = 0;
    for (int i = 0; i < b.w * b.h; ++i)
      if (b.grid[i].matId == water) {
        const float v = b.grid[i].volume;
        cx += (i % b.w) * v;
        cy += (i / b.w) * v;
        if (v < .01f)
          tail += v;
        partial += v * (1 - v);
        heat += v * b.t[i];
        assert(std::abs(b.t[i] - .3f) < 1e-6f);
        assert(std::abs(b.humidity[i] - .2f) < 1e-6f);
        assert(std::abs(b.nutrients[i] - .7f) < 1e-6f);
        assert(std::abs(b.soil[i] - .1f) < 1e-6f);
      }
    const double volume = b.volume(water);
    cx /= volume;
    cy /= volume;
    std::cout << "translation vy=" << vy << " volume=" << volume << " center=" << cx << ',' << cy
              << " tail=" << tail << " mixed=" << partial << " heat=" << heat << '\n';
    assert(std::abs(volume - 192) < .001);
    assert(std::abs(heat - 57.6) < .001);
    assert(cx > 40 && cx < 49);
    assert(vy == 0 ? std::abs(cy - 29.5) < .01 : cy > 35 && cy < 42);
    assert(partial < volume * (vy == 0 ? .1 : .2));
    assert(tail < volume * (vy == 0 ? .001 : .003));
  }
  definition.viscosity = viscosity;
}
void immiscibleTraceFaces(int water) {
  auto &db = MaterialDB::getInstance();
  const LiquidMixture mixture(db);
  for (const char *name :
       {"Resin", "Mud", "Oil", "Fuel", "Acid", "Alkali", "Lava", "MoltenMetal", "MoltenGlass"}) {
    const int other = db.getId(name);
    for (bool vertical : {false, true})
      for (int direction : {-1, 1}) {
        Board b(24, 24);
        const int delta = (vertical ? b.w : 1) * direction, a = 12 * b.w + 12, trace = a + delta;
        b.set(a % b.w, a / b.w, water);
        b.grid[a].velocityX = vertical ? 0.f : .35f * direction;
        b.grid[a].velocityY = vertical ? .35f * direction : 0;
        b.set(trace % b.w, trace / b.w, other, 1e-8f);
        b.t[a] = b.t[trace] = .61f;
        b.tick(1, 0);
        b.bounds();
        assert(std::abs(b.volume(water) - 1) < 1e-6);
        assert(std::abs(b.volume(other) - 1e-8) < 1e-14);
        double mixed = 0;
        for (const auto &p : b.grid)
          if (mixture.mixed(p))
            mixed += p.volume;
        assert(mixed > 0);
        for (int i = 0; i < b.w * b.h; ++i)
          if (mixture.componentVolume(b.grid[i], other) > 0)
            assert(std::abs(i % b.w - trace % b.w) + std::abs(i / b.w - trace / b.w) <= 1);
      }
    Board channel(96, 24);
    for (int x = 4; x < 90; ++x) {
      channel.wall(x, 11);
      channel.wall(x, 13);
    }
    for (int x = 24; x < 36; ++x) {
      channel.set(x, 12, water);
      channel.grid[12 * 96 + x].velocityX = .35f;
    }
    channel.set(36, 12, other, .004f);
    channel.tick(45, 0);
    channel.bounds();
    double downstream = 0;
    for (int x = 37; x < 90; ++x)
      downstream += mixture.componentVolume(channel.grid[12 * 96 + x], water);
    std::cout << "multiphase trace " << name << " downstream=" << downstream
              << " trace=" << channel.volume(other) << '\n';
    assert(downstream > 4);
    assert(std::abs(channel.volume(water) - 12) < 1e-4);
    assert(std::abs(channel.volume(other) - .004f) < 1e-7);
    for (int x = 4; x < 90; ++x)
      for (int y : {11, 13})
        assert(channel.grid[y * 96 + x].matId == db.getId("Wall"));
  }
  Board mixed(24, 24);
  const int oil = db.getId("Oil"), resin = db.getId("Resin");
  mixed.set(11, 12, water);
  mixture.setComponents(mixed.grid[12 * 24 + 11], water, .6f, oil, .4f);
  mixed.grid[12 * 24 + 11].velocityX = .2f;
  mixed.tick(30, 0);
  mixed.bounds();
  assert(std::abs(mixed.volume(water) - .6) < 1e-6 && std::abs(mixed.volume(oil) - .4) < 1e-6);
  Board three(24, 24);
  three.set(11, 12, water, .3f);
  three.grid[12 * 24 + 11].velocityX = .2f;
  three.set(13, 12, oil, .3f);
  three.grid[12 * 24 + 13].velocityX = -.2f;
  three.set(12, 11, resin, .3f);
  three.grid[11 * 24 + 12].velocityY = .2f;
  three.tick(30, 0);
  three.bounds();
  assert(std::abs(three.volume(water) - .3) < 1e-6 && std::abs(three.volume(oil) - .3) < 1e-6 &&
         std::abs(three.volume(resin) - .3) < 1e-6);
  Board closed(16, 16);
  for (int y = 6; y <= 9; ++y)
    for (int x = 6; x <= 8; ++x)
      if (x != 7 || y == 6 || y == 9)
        closed.wall(x, y);
  closed.set(7, 7, water);
  closed.set(7, 8, oil);
  auto potential = [&]() {
    double result = 0;
    for (int i = 0; i < closed.w * closed.h; ++i)
      for (const auto &c : mixture.components(closed.grid[i]))
        if (c.material && db.getMaterial(c.material).state == MatterState::Liquid)
          result += c.volume * mixture.materialDensity(c.material, 0) * (closed.h - i / closed.w);
    return result;
  };
  const double initialPotential = potential();
  closed.tick(30);
  closed.bounds();
  assert(std::abs(closed.volume(water) - 1) < 1e-6 && std::abs(closed.volume(oil) - 1) < 1e-6);
  const double lowerWater = mixture.componentVolume(closed.grid[8 * 16 + 7], water);
  std::cout << "density separation lowerWater=" << lowerWater << " potential=" << potential()
            << " initial=" << initialPotential << '\n';
  assert(lowerWater > .7 && potential() < initialPotential);
  assert(closed.solver.pressures()[8 * 16 + 7] > closed.solver.pressures()[7 * 16 + 7]);
  Board saline(24, 24);
  saline.set(11, 12, water);
  mixture.setComponents(saline.grid[12 * 24 + 11], water, .6f, oil, .4f, .35f);
  saline.grid[12 * 24 + 11].velocityX = .2f;
  saline.tick(30, 0);
  saline.bounds();
  double salt = 0, aqueousVolume = 0;
  for (const auto &p : saline.grid)
    for (const auto &c : mixture.components(p))
      if (mixture.aqueous.contains(c.material)) {
        aqueousVolume += c.volume;
        salt += c.volume * mixture.aqueousFraction(p);
      }
  assert(std::abs(aqueousVolume - .6) < 1e-6 && std::abs(salt - .21) < 1e-6 &&
         std::abs(saline.volume(oil) - .4) < 1e-6);
}
void benchmark(int water) {
  for (const auto size : {std::pair<int, int>{512, 512}, {1024, 768}}) {
    Board b(size.first, size.second);
    tank(b);
    for (int y = b.h / 3; y < b.h / 2; ++y)
      for (int x = b.w / 4; x < 3 * b.w / 4; ++x)
        b.set(x, y, water);
    const double initial = b.volume(water);
    std::vector<double> timings;
    for (int tick = 0; tick < 90; ++tick) {
      const auto before = std::chrono::steady_clock::now();
      b.tick();
      const double ms =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before)
              .count();
      if (tick >= 30)
        timings.push_back(ms);
    }
    std::sort(timings.begin(), timings.end());
    std::cout << "liquid benchmark " << b.w << 'x' << b.h << " p50=" << timings[29]
              << " p95=" << timings[56] << " volumeDelta=" << b.volume(water) - initial
              << " active=" << b.solver.stats().activeCells << '\n';
  }
}
void profile(int water, int size) {
  Board b(size, size);
  tank(b);
  for (int y = b.h / 3; y < b.h / 2; ++y)
    for (int x = b.w / 4; x < 3 * b.w / 4; ++x)
      b.set(x, y, water);
  for (int tick = 0; tick < 210; ++tick) {
    b.tick(1, .7f);
    if (tick % 30 == 29) {
      const auto &s = b.solver.stats();
      std::cout << "profile tick=" << tick + 1 << " prep=" << s.preparationMs
                << " pressure=" << s.pressureMs << " advection=" << s.advectionMs
                << " capacity=" << s.capacityMs << " visits=" << s.capacityVisits
                << " substeps=" << s.substeps << " iterations=" << s.pressureIterations
                << " maxV=" << s.maxVelocity << '\n';
    }
  }
}
}
int main(int argc, char **argv) {
  std::cout << std::unitbuf;
  auto &db = MaterialDB::getInstance();
  db.loadMaterials("");
  db.loadReactions("");
  const int water = db.getId("Water");
  if (argc > 1 && std::string(argv[1]) == "--ghost-only") {
    immiscibleTraceFaces(water);
    return 0;
  }
  if (argc > 1 && std::string(argv[1]) == "--benchmark") {
    benchmark(water);
    return 0;
  }
  if (argc > 1 && std::string(argv[1]) == "--profile") {
    profile(water, argc > 2 ? std::stoi(argv[2]) : 512);
    return 0;
  }
  closedAndHeat(water);
  orifice(water);
  freefallAndZero(water);
  cornersAndGas(water);
  levels(water);
  viscosity(water);
  wave(water);
  domainReuse(water);
  movingHalo(water);
  tinyMixtures(water);
  translatingInterface(water);
  immiscibleTraceFaces(water);
  std::cout << "Liquid finite volumes, pressure, gravity, transport and barriers passed\n";
}
