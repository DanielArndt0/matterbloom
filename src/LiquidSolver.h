#pragma once

#include "Particle.h"
#include "PressureSolver.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

class WindField;

class LiquidSolver {
public:
  static constexpr int maximumSubsteps = 256;
  struct Stats {
    std::size_t activeCells = 0;
    double totalVolume = 0;
    double transferredVolume = 0;
    float maxDivergence = 0;
    int pressureIterations = 0;
    int substeps = 0;
    double preparationMs = 0, pressureMs = 0, advectionMs = 0, capacityMs = 0;
    double gpuPressureMs = 0, gpuPackingMs = 0, gpuUploadMs = 0, gpuComputeWaitMs = 0,
           gpuReadbackMs = 0;
    std::size_t capacityVisits = 0;
    float maxVelocity = 0;
  };

  void step(int width, int height, std::vector<Particle> &grid, std::vector<float> &temperature,
            std::vector<float> &humidity, std::vector<float> &nutrients,
            std::vector<float> &soilWater, float gravityScale, float dt = 1.0f / 60.0f,
            const WindField *wind = nullptr);
  void reset();
  void setPressureBackend(std::shared_ptr<PressureSolver::Backend> backend) {
    pressureSolver_.setBackend(std::move(backend));
  }
  const PressureSolver::ComputeStats &computeStats() const {
    return pressureSolver_.computeStats();
  }
  const Stats &stats() const { return stats_; }
  const std::vector<float> &pressures() const { return pressure_; }
  const std::vector<int> &changedCells() const { return changed_; }

private:
  Stats stats_;
  using PressureRow = PressureSolver::Row;
  std::vector<PressureRow> pressureRows_;
  PressureSolver pressureSolver_;
  int width_ = 0, height_ = 0;
  struct TransportCell {
    std::array<float, 4> fields{};
    float x = 0, y = 0, brine = 0, density = 1;
  };
  struct PhaseTransport {
    int phase = 0, second = 0;
    float fraction = 0;
  };
  std::vector<TransportCell> source_, advected_;
  std::vector<PhaseTransport> sourcePhase_, advectedPhase_;
  std::vector<float> pressure_, diagonal_, residual_;
  std::vector<float> velocityX_, velocityY_, fluxX_, fluxY_;
  std::vector<float> coefficientX_, coefficientY_;
  std::vector<double> volume_;
  std::vector<double> sourceCharge_, advectedCharge_, sourceHydration_, advectedHydration_;
  std::vector<std::array<int, 2>> phaseReservation_;
  std::vector<float> mixtureDensity_, mixtureViscosity_;
  std::vector<int> active_, queue_, reserved_, changed_, liquidCells_, domain_;
  std::vector<unsigned char> queued_, changedMark_, validFaces_;
  std::vector<std::int16_t> cellType_;
  std::vector<std::uint64_t> domainBits_;
};
