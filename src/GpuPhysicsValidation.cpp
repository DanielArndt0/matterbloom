#include "GpuPhysicsValidation.h"
#include "GpuPressureSolver.h"
#include "World.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <stdexcept>

namespace {
void require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
void configure(World &world) {
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  world.rainEnabled = false;
  world.wind = 0;
  world.setGravityScale(.7f);
}
struct Observation {
  double water = 0, totalWater = 0, downstream = 0, centerX = 0, centerY = 0;
};
Observation observe(const World &world, bool checkFloor = false) {
  const auto &db = MaterialDB::getInstance();
  const int water = db.getId("Water"), steam = db.getId("Steam"), ice = db.getId("Ice");
  Observation result;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      const auto particle = world.getParticle(x, y);
      if (!particle.matId)
        continue;
      require(std::isfinite(particle.volume) && particle.volume > 0 && particle.volume <= 1.00001f,
              "Invalid integrated particle volume");
      require(std::isfinite(particle.velocityX) && std::isfinite(particle.velocityY),
              "Invalid integrated particle velocity");
      if (particle.matId == water) {
        if (checkFloor)
          require(y < world.getHeight() / 2 + 24, "Water escaped through the tank floor");
        result.water += particle.volume;
        result.centerX += x * particle.volume;
        result.centerY += y * particle.volume;
        if (x > world.getWidth() / 2)
          result.downstream += particle.volume;
      }
      if (particle.matId == water || particle.matId == steam || particle.matId == ice)
        result.totalWater += particle.volume;
    }
  const auto state = world.captureSnapshot();
  for (float amount : state.atmosphericVapor)
    result.totalWater += amount;
  for (float amount : state.atmosphericCloud)
    result.totalWater += amount;
  if (result.water > 0) {
    result.centerX /= result.water;
    result.centerY /= result.water;
  }
  require(world.getRigidBodies().stats().rejectedSteps == 0,
          "Rigid coupling rejected an integrated step");
  return result;
}
void renderRoundtrip(World &world, sf::RenderWindow &window, const char *capturePath) {
  const auto before = world.captureSnapshot();
  require(window.setActive(true), "Could not activate SFML window");
  window.clear(sf::Color(12, 15, 19));
  world.render(window);
  sf::Texture capture;
  require(capture.create(window.getSize().x, window.getSize().y),
          "Could not allocate GPU validation capture");
  capture.update(window);
  const auto image = capture.copyToImage();
  require(image.saveToFile(capturePath), "Could not save GPU validation capture");
  std::size_t visible = 0;
  for (unsigned y = 0; y < image.getSize().y; ++y)
    for (unsigned x = 0; x < image.getSize().x; ++x)
      visible += image.getPixel(x, y) != sf::Color(12, 15, 19);
  require(visible > 100, "GPU physics/render roundtrip produced an empty image");
  window.display();
  require(window.setActive(true), "Could not restore SFML window");
  const auto after = world.captureSnapshot();
  require(before.simulationSteps == after.simulationSteps &&
              before.elapsedTime == after.elapsedTime,
          "Rendering changed physical time");
  require(before.temperature == after.temperature && before.humidity == after.humidity &&
              before.nutrients == after.nutrients && before.soilWater == after.soilWater,
          "Rendering changed scalar fields");
  for (std::size_t i = 0; i < before.grid.size(); ++i) {
    const auto &a = before.grid[i], &b = after.grid[i];
    require(a.matId == b.matId && a.volume == b.volume && a.velocityX == b.velocityX &&
                a.velocityY == b.velocityY,
            "Rendering changed integrated material state");
  }
}
}

bool checkGpuWorldPhysics(sf::RenderWindow &window, std::string &report) {
  std::ostringstream output;
  try {
    require(window.setActive(true), "Could not activate GPU physics test context");
    auto backend = createGpuPressureBackend(0);
    require(backend->stats().supported,
            "GPU pressure is unsupported in the current window context");
    World cpu(96, 96), gpu(96, 96);
    cpu.createPhysicsExperiment(1, 719);
    gpu.createPhysicsExperiment(1, 719);
    configure(cpu);
    configure(gpu);
    gpu.setPressureBackend(backend);
    gpu.setGraphicsQuality(2);
    gpu.setScale(4, 4);
    gpu.setPosition(100, 100);
    const double initial = observe(cpu, true).totalWater;
    std::uint64_t renderedSolves = 0;
    for (int tick = 0; tick < 180; ++tick) {
      std::srand(719 + tick);
      cpu.update(World::fixedTimeStep());
      std::srand(719 + tick);
      gpu.update(World::fixedTimeStep());
      const auto cpuState = observe(cpu, true), gpuState = observe(gpu, true);
      require(std::abs(cpuState.totalWater - initial) < .02, "CPU reference water balance changed");
      require(std::abs(gpuState.totalWater - initial) < .02,
              "GPU integrated water balance changed");
      if (tick == 59 || tick == 119) {
        renderRoundtrip(gpu, window, "gpu-physics-orifice.png");
        renderedSolves = backend->stats().gpuSolves;
      }
    }
    const auto cpuState = observe(cpu, true), gpuState = observe(gpu, true);
    output << "GPU world orifice: cpu_downstream=" << cpuState.downstream
           << " gpu_downstream=" << gpuState.downstream << " cpu_center=" << cpuState.centerX << ','
           << cpuState.centerY << " gpu_center=" << gpuState.centerX << ',' << gpuState.centerY
           << " cpu_water=" << cpuState.totalWater << " gpu_water=" << gpuState.totalWater
           << " gpu_solves=" << backend->stats().gpuSolves
           << " failures=" << backend->stats().failures << '\n';
    require(cpu.getSimulationSteps() == 180 && gpu.getSimulationSteps() == 180,
            "Integrated physical steps differ");
    require(cpuState.downstream > 8 && gpuState.downstream > 8,
            "Water did not pass through the orifice");
    require(std::hypot(cpuState.centerX - gpuState.centerX, cpuState.centerY - gpuState.centerY) <
                2,
            "GPU/reference water center differs by more than two cells");
    require(backend->stats().gpuSolves > renderedSolves,
            "GPU solving did not resume after rendering");
    require(backend->stats().failures == 0,
            "GPU pressure fell back during the integrated orifice test");

    auto snapshot = gpu.captureSnapshot();
    const auto beforeRestore = backend->stats().gpuSolves;
    gpu.restoreSnapshot(snapshot);
    gpu.update(World::fixedTimeStep());
    require(backend->stats().gpuSolves > beforeRestore,
            "Snapshot restore lost GPU pressure backend");
    gpu.clear();
    gpu.update(World::fixedTimeStep());
    gpu.resize(128, 80);
    gpu.createPhysicsExperiment(1, 719);
    configure(gpu);
    const auto beforeResize = backend->stats().gpuSolves;
    const double resizedWater = observe(gpu).totalWater;
    for (int tick = 0; tick < 6; ++tick)
      gpu.update(World::fixedTimeStep());
    require(gpu.getWidth() == 128 && gpu.getHeight() == 80 && gpu.getSimulationSteps() == 6,
            "GPU world resize did not reset physical time");
    require(backend->stats().gpuSolves > beforeResize, "Resize lost GPU pressure backend");
    require(std::abs(observe(gpu).totalWater - resizedWater) < .02,
            "Resized GPU world changed water balance");
    require(backend->stats().failures == 0, "GPU pressure fell back after restore or resize");
    output << "GPU world restore/clear/resize and render interop passed\n";

    gpu.resize(96, 96);
    gpu.createLaboratory(731);
    configure(gpu);
    auto &db = MaterialDB::getInstance();
    const int wall = db.getId("Wall"), ice = db.getId("Ice"), lava = db.getId("Lava");
    for (int x = 8; x < 88; ++x) {
      gpu.setParticle(x, 75, wall);
      gpu.getParticleRef(x, 75).anchored = true;
    }
    for (int y = 60; y < 75; ++y)
      for (int x = 32; x < 56; ++x)
        gpu.setParticle(x, y, lava);
    for (int y = 48; y < 60; ++y)
      for (int x = 38; x < 50; ++x)
        gpu.setParticle(x, y, ice);
    const auto beforeThermal = backend->stats().gpuSolves;
    bool melted = false;
    for (int tick = 0; tick < 120; ++tick) {
      std::srand(731 + tick);
      gpu.update(World::fixedTimeStep());
      observe(gpu);
      for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 96; ++x) {
          const int material = gpu.getParticle(x, y).matId;
          melted |= material == db.getId("Water") || material == db.getId("Steam");
        }
    }
    output << "GPU ice/lava: melted=" << melted
           << " gpu_solves=" << backend->stats().gpuSolves - beforeThermal
           << " failures=" << backend->stats().failures << " steps=" << gpu.getSimulationSteps()
           << '\n';
    require(melted && gpu.getSimulationSteps() == 120,
            "GPU ice/lava fixture did not melt at normal physical time");
    require(backend->stats().gpuSolves > beforeThermal,
            "Thermal fixture did not execute GPU pressure");
    require(backend->stats().failures == 0, "GPU pressure fell back during ice/lava test");
    renderRoundtrip(gpu, window, "gpu-physics-thermal.png");
    report = output.str();
    return true;
  } catch (const std::exception &error) {
    output << "GPU world validation failed: " << error.what() << '\n';
    report = output.str();
    return false;
  }
}
