#include "LiquidSolver.h"
#include "LiquidMixture.h"
#include "MaterialDB.h"
#include "WindField.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr int width = 96, height = 96;

void require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}

struct Writer {
  std::ofstream *output = nullptr;
  std::uint64_t hash = 14695981039346656037ull;
  void bytes(std::uint64_t value, int count) {
    for (int byte = 0; byte < count; ++byte) {
      const auto valueByte = static_cast<unsigned char>(value >> (byte * 8));
      hash ^= valueByte;
      hash *= 1099511628211ull;
      if (output)
        output->put(static_cast<char>(valueByte));
    }
  }
  void integer(std::uint32_t value) { bytes(value, 4); }
  void size(std::uint64_t value) { bytes(value, 8); }
  void real(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    integer(bits);
  }
  void real(double value) {
    std::uint64_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    bytes(bits, 8);
  }
  void particle(const Particle &value) {
    integer(value.matId);
    integer(value.color.r);
    integer(value.color.g);
    integer(value.color.b);
    integer(value.color.a);
    integer(value.updated_this_frame);
    real(value.lifetime_counter);
    integer(value.age);
    integer(value.burnResidue);
    real(value.volume);
    real(value.brineFraction);
    integer(value.secondaryMatId);
    real(value.secondaryFraction);
    integer(value.species);
    real(value.velocityX);
    real(value.velocityY);
    real(value.subcellX);
    real(value.subcellY);
    real(value.damage);
    real(value.electricCharge);
    integer(value.anchored);
    integer(value.assemblyId);
    integer(value.partId);
    integer(value.tissue);
  }
};

struct Totals {
  double volume = 0, charge = 0, dose = 0, salt = 0;
  std::array<double, 256> phase{};
};

struct Scene {
  const MaterialDB &db = MaterialDB::getInstance();
  LiquidMixture mixture{db};
  std::vector<Particle> grid{width * height};
  std::array<std::vector<float>, 4> fields;
  LiquidSolver solver;
  WindField wind;
  int fresh = db.getId("FreshConcrete");
  std::array<int, 2> traces{{7 * width + 7, 7 * width + 87}};
  std::array<float, 2> traceVolumes{{1e-40f, 1e-34f}};

  explicit Scene(int scenario) {
    const int water = db.getId("Water"), salt = db.getId("Saltwater");
    const int oil = db.getId("Oil"), wall = db.getId("Wall");
    require(water > 0 && salt > 0 && oil > 0 && wall > 0 && fresh > 0,
            "Liquid parallel fixture materials missing");
    for (auto &field : fields)
      field.resize(grid.size());
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        const int index = y * width + x;
        fields[0][index] = .1f + .002f * ((x * 3 + y * 7) % 71);
        fields[1][index] = .2f + .003f * ((x * 7 + y * 11) % 61);
        fields[2][index] = .3f + .004f * ((x * 13 + y) % 51);
        fields[3][index] = .05f + .001f * ((x + y * 3) % 41);
      }
    auto solid = [&](int x, int y) {
      auto &particle = grid[y * width + x];
      particle.matId = wall;
      particle.color = db.getMaterial(wall).baseColor;
      particle.anchored = true;
    };
    for (int y = 20; y <= 86; ++y) {
      solid(4, y);
      solid(91, y);
    }
    for (int x = 4; x <= 91; ++x)
      solid(x, 86);
    for (int y = 28; y < 73; ++y)
      for (int x = 10; x < 86; ++x) {
        auto &particle = grid[y * width + x];
        const int alternative = scenario == 1 ? salt : scenario == 2 ? oil : fresh;
        particle.matId = scenario >= 1 && scenario <= 3 && x >= 48 ? alternative : water;
        particle.color = db.getMaterial(particle.matId).baseColor;
        particle.volume = 1;
        particle.lifetime_counter = particle.matId == fresh ? .1f + .002f * ((x + y) % 37) : -1;
        particle.velocityX = .012f * ((x * 3 + y) % 7 - 3);
        particle.velocityY = .01f * ((x + y * 3) % 5 - 2);
        particle.electricCharge = .00001f * (1 + ((x * 7 + y * 3) % 11));
        particle.age = (x + y) % 17;
        particle.damage = .001f * ((x + y) % 5);
        if (scenario >= 2 && scenario <= 3 && x >= 46 && x < 50) {
          const float dose = .1f + .002f * ((x + y) % 37);
          mixture.setComponents(particle, water, .75f, alternative, .25f);
          particle.lifetime_counter = scenario == 3 ? dose : -1;
        }
      }
    for (std::size_t lane = 0; lane < traces.size(); ++lane) {
      const int index = traces[lane];
      for (int offset : {-width, -1, 1, width})
        solid((index + offset) % width, (index + offset) / width);
      auto &particle = grid[index];
      particle.matId = water;
      particle.color = db.getMaterial(water).baseColor;
      particle.volume = traceVolumes[lane];
      particle.lifetime_counter = -1;
    }
    if (scenario == 4) {
      wind.step(width, height, grid, fields[0], 3.f, 1.f / 60, 0);
      require(wind.stats().maxSpeed > .05f, "Wind fixture did not activate liquid drag");
    }
  }

  Totals totals() const {
    Totals result;
    for (const auto &particle : grid) {
      if (particle.matId <= 0 || db.getMaterial(particle.matId).state != MatterState::Liquid)
        continue;
      result.volume += particle.volume;
      result.charge += particle.electricCharge;
      for (const auto &component : mixture.components(particle))
        if (component.material > 0) {
          result.phase[mixture.phase(component.material)] += component.volume;
          if (mixture.aqueous.contains(component.material))
            result.salt += double(component.volume) * mixture.aqueousFraction(particle);
          if (component.material == fresh)
            result.dose += double(component.volume) * std::max(0.f, particle.lifetime_counter);
        }
    }
    return result;
  }

  void validate(const Totals &before) const {
    const auto after = totals();
    const auto close = [](double a, double b) {
      return std::abs(a - b) <= std::max(1e-10, std::abs(b) * 3e-5);
    };
    require(close(after.volume, before.volume), "Parallel liquid volume drift");
    require(close(after.charge, before.charge), "Parallel liquid charge drift");
    require(close(after.dose, before.dose), "Parallel liquid hydration dose drift");
    require(close(after.salt, before.salt), "Parallel liquid salt drift");
    for (std::size_t material = 0; material < before.phase.size(); ++material)
      require(close(after.phase[material], before.phase[material]), "Parallel liquid phase drift");
    for (std::size_t lane = 0; lane < traces.size(); ++lane)
      require(grid[traces[lane]].matId == db.getId("Water") &&
                  grid[traces[lane]].volume == traceVolumes[lane],
              "Isolated trace volume changed");
    for (std::size_t index = 0; index < grid.size(); ++index) {
      const auto &particle = grid[index];
      if (particle.matId > 0 && db.getMaterial(particle.matId).state == MatterState::Liquid) {
        require(std::isfinite(particle.volume) && particle.volume > 0 &&
                    particle.volume <= 1.00001f,
                "Invalid liquid volume after parallel transport");
        require(std::isfinite(particle.velocityX) && std::isfinite(particle.velocityY) &&
                    std::isfinite(particle.electricCharge),
                "Nonfinite parallel liquid state");
        require(index / width < 86, "Liquid crossed the tank floor");
      }
      for (const auto &field : fields)
        require(std::isfinite(field[index]) && field[index] >= 0 && field[index] <= .501f,
                "Parallel scalar transport exceeded initial bounds");
    }
    require(solver.stats().activeCells > 2048,
            "Liquid scene did not exercise parallel-sized passes");
  }

  void serialize(Writer &writer) const {
    writer.size(grid.size());
    for (std::size_t index = 0; index < grid.size(); ++index) {
      writer.particle(grid[index]);
      for (const auto &field : fields)
        writer.real(field[index]);
    }
    writer.size(solver.pressures().size());
    for (float value : solver.pressures())
      writer.real(value);
    writer.size(solver.changedCells().size());
    for (int index : solver.changedCells())
      writer.integer(index);
    const auto &stats = solver.stats();
    writer.size(stats.activeCells);
    writer.real(stats.totalVolume);
    writer.real(stats.transferredVolume);
    writer.real(stats.maxDivergence);
    writer.integer(stats.pressureIterations);
    writer.integer(stats.substeps);
    writer.size(stats.capacityVisits);
    writer.real(stats.maxVelocity);
  }
};
}

int main(int argc, char **argv) {
  try {
    auto &db = MaterialDB::getInstance();
    db.loadMaterials("");
    db.loadReactions("");
    std::ofstream output;
    if (argc > 1) {
      output.open(argv[1], std::ios::binary | std::ios::trunc);
      require(bool(output), "Could not open liquid parallel state output");
    }
    Writer exported;
    if (output.is_open())
      exported.output = &output;
    for (int scenario = 0; scenario < 5; ++scenario) {
      Scene scene(scenario);
      const auto before = scene.totals();
      exported.integer(scenario);
      for (int tick = 0; tick < 30; ++tick) {
        scene.solver.step(width, height, scene.grid, scene.fields[0], scene.fields[1],
                          scene.fields[2], scene.fields[3], .7f, 1.f / 60,
                          scenario == 4 ? &scene.wind : nullptr);
        scene.validate(before);
        Writer checkpoint;
        scene.serialize(checkpoint);
        exported.size(checkpoint.hash);
      }
      scene.serialize(exported);
    }
    if (output.is_open()) {
      output.flush();
      require(bool(output), "Could not write liquid parallel state");
    }
    std::cout << "Liquid parallel five scenes, 30 ticks, charge/dose/salt/volume and isolated "
                 "traces passed; hash="
              << exported.hash << '\n';
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
