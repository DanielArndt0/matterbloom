#include "CpuParallel.h"
#include "LiquidSolver.h"
#include "WindField.h"
#include "MaterialDB.h"
#include "Units.h"
#include "AqueousMixture.h"
#include "LiquidMixture.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <stdexcept>
#include <limits>
#include <type_traits>
#ifdef _MSC_VER
#include <intrin.h>
#endif

namespace {
struct LiquidMaterial {
  bool liquid = false;
  float density = 1000, viscosity = 0;
  float pressureCoefficient = 0, surfaceCoefficient = 0, damping = 1;
};
constexpr float tolerance = 1e-6f;
int firstBit(std::uint64_t bits) {
#ifdef _MSC_VER
  unsigned long index;
  _BitScanForward64(&index, bits);
  return static_cast<int>(index);
#else
  return __builtin_ctzll(bits);
#endif
}
}

void LiquidSolver::reset() {
  width_ = height_ = 0;
  stats_ = {};
  pressure_.clear();
  active_.clear();
  changed_.clear();
  liquidCells_.clear();
  domain_.clear();
  domainBits_.clear();
}

void LiquidSolver::step(int width, int height, std::vector<Particle> &grid,
                        std::vector<float> &temperature, std::vector<float> &humidity,
                        std::vector<float> &nutrients, std::vector<float> &soilWater,
                        float gravityScale, float dt, const WindField *wind) {
  if (width < 2 || height < 2 || !std::isfinite(dt) || dt <= 0 || !std::isfinite(gravityScale) ||
      gravityScale < 0)
    throw std::invalid_argument("Invalid liquid domain or timestep");
  const std::size_t count = static_cast<std::size_t>(width) * height;
  if (grid.size() != count || temperature.size() != count || humidity.size() != count ||
      nutrients.size() != count || soilWater.size() != count)
    throw std::invalid_argument("Liquid fields do not match the grid");
  if (width_ != width || height_ != height) {
    width_ = width;
    height_ = height;
    domain_.clear();
    liquidCells_.clear();
    changed_.clear();
    pressure_.assign(count, 0);
    for (auto *values : {&diagonal_, &residual_, &velocityX_, &velocityY_, &fluxX_, &fluxY_,
                         &coefficientX_, &coefficientY_})
      values->resize(count);
    volume_.resize(count);
    fluxX_.assign(count, 0);
    fluxY_.assign(count, 0);
    queued_.resize(count);
    changedMark_.assign(count, 0);
    reserved_.resize(count);
    domainBits_.assign((count + 63) / 64, 0);
    cellType_.resize(count);
    validFaces_.resize(count);
    for (int i = 0; i < static_cast<int>(count); ++i)
      validFaces_[i] = (i % width ? 1 : 0) | (i % width + 1 < width ? 2 : 0) |
                       (i >= width ? 4 : 0) | (i + width < static_cast<int>(count) ? 8 : 0);
  }
  std::array<LiquidMaterial, 256> materials{};
  const auto &db = MaterialDB::getInstance();
  const AqueousMixture aqueous(db);
  const LiquidMixture mixture(db);
  for (int id = 0; id < 256; ++id) {
    const auto &def = db.getMaterial(id);
    materials[id] = {def.state == MatterState::Liquid, std::max(0.05f, def.density) * 1000.0f,
                     1e-6f * std::pow(10.0f, 6.0f * std::clamp(def.viscosity, 0.0f, 1.0f))};
  }
  auto isLiquidParticle = [&](int i) {
    return grid[i].matId > 0 && grid[i].matId < 256 && materials[grid[i].matId].liquid &&
           !grid[i].anchored && grid[i].volume > 0;
  };
  auto liquid = [&](int i) { return cellType_[i] > 0; };
  stats_ = {};
  for (int i : changed_)
    changedMark_[i] = 0;
  changed_.clear();
  liquidCells_.clear();
  float maxVelocity = 0;
  bool aqueousTransport = false, hasFresh = false, hasBrine = false, hasImmiscible = false;
  int firstLiquid = 0;
  const int freshConcrete = db.getId("FreshConcrete");
  bool chargeTransport = false, hydrationTransport = false;
  for (int i = 0; i < static_cast<int>(count); ++i) {
    cellType_[i] = isLiquidParticle(i) ? static_cast<std::int16_t>(grid[i].matId)
                                       : static_cast<std::int16_t>(grid[i].matId ? -1 : 0);
    if (liquid(i)) {
      chargeTransport = chargeTransport || grid[i].electricCharge != 0;
      hydrationTransport =
          hydrationTransport || (freshConcrete > 0 && (grid[i].matId == freshConcrete ||
                                                       grid[i].secondaryMatId == freshConcrete));
      hasImmiscible = hasImmiscible || mixture.mixed(grid[i]);
      if (!firstLiquid)
        firstLiquid = grid[i].matId;
      else
        hasImmiscible = hasImmiscible || !aqueous.compatible(firstLiquid, grid[i].matId);
      if (aqueous.contains(grid[i].matId)) {
        const float f = aqueous.fraction(grid[i]);
        hasFresh = hasFresh || f < 1;
        hasBrine = hasBrine || f > 0;
        aqueousTransport = aqueousTransport || f != (grid[i].matId == aqueous.brine ? 1.f : 0.f);
      }
      liquidCells_.push_back(i);
      maxVelocity =
          std::max(maxVelocity, std::max(std::abs(grid[i].velocityX), std::abs(grid[i].velocityY)) *
                                    Units::CellMeters * Units::SimulationHz);
      if (!std::isfinite(grid[i].volume) || grid[i].volume > 1.00001f)
        throw std::runtime_error("Liquid volume must be finite and at most one cell");
    }
  }
  aqueousTransport = aqueousTransport || (hasFresh && hasBrine);
  if (liquidCells_.empty()) {
    for (int i : domain_) {
      pressure_[i] = 0;
      fluxX_[i] = fluxY_[i] = 0;
    }
    domain_.clear();
    return;
  }
  if (chargeTransport) {
    sourceCharge_.resize(count);
    advectedCharge_.resize(count);
  }
  if (hydrationTransport) {
    sourceHydration_.resize(count);
    advectedHydration_.resize(count);
  }
  if (source_.size() != count) {
    source_.resize(count);
    advected_.resize(count);
  }
  if (hasImmiscible && phaseReservation_.size() != count) {
    phaseReservation_.resize(count);
    mixtureDensity_.resize(count);
    mixtureViscosity_.resize(count);
    sourcePhase_.resize(count);
    advectedPhase_.resize(count);
  }
  const double required =
      std::ceil((maxVelocity + 9.81f * gravityScale * dt) * dt / (Units::CellMeters * .45f));
  if (!std::isfinite(required) || required > maximumSubsteps)
    throw std::runtime_error("Liquid CFL exceeds supported substeps");
  const int substeps = std::max(1, static_cast<int>(required));
  stats_.substeps = substeps;
  stats_.maxVelocity = maxVelocity;
  const float stepDt = dt / substeps;
  const float cell = Units::CellMeters;
  auto changed = [&](int i) {
    if (!changedMark_[i]) {
      changedMark_[i] = 1;
      changed_.push_back(i);
    }
  };

  for (int substep = 0; substep < substeps; ++substep) {
    const auto begin = std::chrono::steady_clock::now();
    for (auto &material : materials) {
      const float denominator = material.density * cell * cell;
      material.pressureCoefficient = stepDt / denominator;
      material.surfaceCoefficient = stepDt * 2.f / denominator;
      material.damping = 1.f + 4.f * material.viscosity * stepDt / (cell * cell);
    }

    for (int i : domain_) {
      if (!liquid(i))
        pressure_[i] = 0;
      fluxX_[i] = fluxY_[i] = 0;
    }
    domain_.clear();
    std::fill(domainBits_.begin(), domainBits_.end(), 0);
    auto include = [&](int i) { domainBits_[i >> 6] |= std::uint64_t{1} << (i & 63); };
    for (int i : liquidCells_) {
      include(i);
      if (validFaces_[i] & 1)
        include(i - 1);
      if (validFaces_[i] & 2)
        include(i + 1);
      if (validFaces_[i] & 4)
        include(i - width);
      if (validFaces_[i] & 8)
        include(i + width);
    }
    for (std::size_t word = 0; word < domainBits_.size(); ++word)
      for (auto bits = domainBits_[word]; bits; bits &= bits - 1)
        domain_.push_back(static_cast<int>(word * 64) + firstBit(bits));
    auto clearDomain = [&](auto &values) {
      for (int i : domain_)
        values[i] = 0;
    };
    if (hasImmiscible)
      for (int i : domain_)
        if (liquid(i)) {
          const auto &p = grid[i];
          const float f = mixture.secondary(p), salt = mixture.aqueousFraction(p);
          auto density = [&](int id) {
            return aqueous.contains(id)
                       ? aqueous.waterDensity + (aqueous.brineDensity - aqueous.waterDensity) * salt
                       : materials[id].density;
          };
          auto viscosity = [&](int id) {
            return aqueous.contains(id)
                       ? materials[aqueous.water].viscosity + (materials[aqueous.brine].viscosity -
                                                               materials[aqueous.water].viscosity) *
                                                                  salt
                       : materials[id].viscosity;
          };
          mixtureDensity_[i] =
              density(p.matId) * (1 - f) + (f > 0 ? density(p.secondaryMatId) * f : 0);
          mixtureViscosity_[i] =
              viscosity(p.matId) * (1 - f) + (f > 0 ? viscosity(p.secondaryMatId) * f : 0);
        }
    auto pressureCell = [&](int i) { return liquid(i) && grid[i].volume >= 0.5f; };
    active_.clear();
    std::size_t liquidCount = 0;
    for (int i : domain_) {
      if (liquid(i))
        ++liquidCount;
      if (pressureCell(i))
        active_.push_back(i);
      else
        pressure_[i] = 0;
    }
    stats_.activeCells = std::max(stats_.activeCells, liquidCount);
    if (!liquidCount)
      break;
    auto passable = [&](int a, int b) {
      const bool la = liquid(a), lb = liquid(b);
      if (!la && !lb)
        return false;
      if (la && lb)
        return hasImmiscible || cellType_[a] == cellType_[b] ||
               (aqueousTransport && aqueous.compatible(cellType_[a], cellType_[b]));
      return (la ? cellType_[b] : cellType_[a]) == 0;
    };
    auto coefficient = [&](int a, int b) {
      if (!passable(a, b) || (!pressureCell(a) && !pressureCell(b)))
        return 0.0f;
      if (hasImmiscible) {
        const float inverseA = 1 / mixtureDensity_[liquid(a) ? a : b],
                    inverseB = 1 / mixtureDensity_[liquid(b) ? b : a];
        return stepDt / (cell * cell) *
               (pressureCell(a) && pressureCell(b) ? .5f * (inverseA + inverseB)
                                                   : inverseA + inverseB);
      }
      if (aqueousTransport && ((liquid(a) && aqueous.contains(cellType_[a])) ||
                               (liquid(b) && aqueous.contains(cellType_[b])))) {
        const float inverseA = 1 / aqueous.density(grid[liquid(a) ? a : b]);
        const float inverseB = 1 / aqueous.density(grid[liquid(b) ? b : a]);
        return stepDt / (cell * cell) *
               (pressureCell(a) && pressureCell(b) ? .5f * (inverseA + inverseB)
                                                   : inverseA + inverseB);
      }
      const auto &material = materials[cellType_[liquid(a) ? a : b]];
      return pressureCell(a) && pressureCell(b) ? material.pressureCoefficient
                                                : material.surfaceCoefficient;
    };
    auto faceVelocity = [&](int a, int b, bool vertical) {
      if (!passable(a, b))
        return 0.0f;
      const double va = liquid(a) ? grid[a].volume : 0;
      const double vb = liquid(b) ? grid[b].volume : 0;
      const bool solution = aqueousTransport && aqueous.contains(cellType_[liquid(a) ? a : b]);
      const double ma = va * (hasImmiscible ? mixtureDensity_[liquid(a) ? a : b]
                              : solution    ? aqueous.density(grid[liquid(a) ? a : b])
                                            : 1.f);
      const double mb = vb * (hasImmiscible ? mixtureDensity_[liquid(b) ? b : a]
                              : solution    ? aqueous.density(grid[liquid(b) ? b : a])
                                            : 1.f);
      float speed = (ma * (vertical ? grid[a].velocityY : grid[a].velocityX) +
                     mb * (vertical ? grid[b].velocityY : grid[b].velocityX)) /
                    (ma + mb) * cell * Units::SimulationHz;
      if (wind && wind->stats().maxSpeed > .05f) {
        auto airDrag = [&](int i) {
          if (!liquid(i))
            return 0.f;
          const int x = i % width, y = i / width;
          const float rho = hasImmiscible ? mixtureDensity_[i]
                            : aqueous.contains(cellType_[i])
                                ? aqueous.density(grid[i])
                                : std::max(50.f, db.getMaterial(cellType_[i]).density * 1000.f);
          float change = 0;
          for (int direction = 0; direction < 4; ++direction) {
            const int nx = x + (direction == 0) - (direction == 1),
                      ny = y + (direction == 2) - (direction == 3);
            if (nx < 0 || ny < 0 || nx >= width || ny >= height)
              continue;
            const int neighbor = ny * width + nx;
            if (cellType_[neighbor] != 0)
              continue;
            const auto air = wind->sample(float(nx), float(ny));
            const float relative = (vertical ? air.y : air.x) - speed;
            const float drag = (vertical ? (direction >= 2) : (direction < 2)) ? 1.2f : .02f;
            const float response = -std::expm1(-.5f * 1.225f * drag * std::abs(relative) * stepDt /
                                               (rho * cell * std::max(.05f, grid[i].volume)));
            change += relative * response;
          }
          return change;
        };
        speed += .5f * (airDrag(a) + airDrag(b));
      }
      const float surfaceAcceleration = !vertical && va < 0.5f && vb < 0.5f
                                            ? static_cast<float>(9.81f * gravityScale * (va - vb))
                                            : 0.0f;
      float damping = materials[cellType_[liquid(a) ? a : b]].damping;
      if (hasImmiscible) {
        const float viscosity = static_cast<float>((va * mixtureViscosity_[liquid(a) ? a : b] +
                                                    vb * mixtureViscosity_[liquid(b) ? b : a]) /
                                                   (va + vb));
        damping = 1.f + 4.f * viscosity * stepDt / (cell * cell);
      } else if (solution) {
        const float fraction = static_cast<float>(
            (va * aqueous.fraction(grid[a]) + vb * aqueous.fraction(grid[b])) / (va + vb));
        const float viscosity =
            materials[aqueous.water].viscosity +
            fraction * (materials[aqueous.brine].viscosity - materials[aqueous.water].viscosity);
        damping = 1.f + 4.f * viscosity * stepDt / (cell * cell);
      }
      return (speed + (vertical ? 9.81f * gravityScale * stepDt : surfaceAcceleration * stepDt)) /
             damping;
    };
    clearDomain(velocityX_);
    clearDomain(velocityY_);
    clearDomain(coefficientX_);
    clearDomain(coefficientY_);
    cpuParallelFor(domain_.size(), [&](std::size_t first, std::size_t last) {
      for (std::size_t position = first; position < last; ++position) {
        const int i = domain_[position];
        if ((validFaces_[i] & 2)) {
          velocityX_[i] = faceVelocity(i, i + 1, false);
          coefficientX_[i] = coefficient(i, i + 1);
        }
        if ((validFaces_[i] & 8)) {
          velocityY_[i] = faceVelocity(i, i + width, true);
          coefficientY_[i] = coefficient(i, i + width);
        }
      }
    });
    const auto prepared = std::chrono::steady_clock::now();
    auto neighbors = [&](int i, auto &&visit) {
      if ((validFaces_[i] & 1))
        visit(i - 1);
      if ((validFaces_[i] & 2))
        visit(i + 1);
      if ((validFaces_[i] & 4))
        visit(i - width);
      if ((validFaces_[i] & 8))
        visit(i + width);
    };
    pressureRows_.clear();
    for (int i : active_) {
      diagonal_[i] = 0;
      PressureRow row{};
      row.index = i;
      neighbors(i, [&](int j) {
        const float weight = j == i - 1       ? coefficientX_[j]
                             : j == i + 1     ? coefficientX_[i]
                             : j == i - width ? coefficientY_[j]
                                              : coefficientY_[i];
        diagonal_[i] += weight;
        if (pressureCell(j)) {
          row.neighbor[row.count] = j;
          row.weight[row.count++] = weight;
        }
      });
      pressureRows_.push_back(row);
    }
    for (int i : active_)
      residual_[i] = -(velocityX_[i] - ((validFaces_[i] & 1) ? velocityX_[i - 1] : 0) +
                       velocityY_[i] - ((validFaces_[i] & 4) ? velocityY_[i - width] : 0)) /
                     cell;
    stats_.pressureIterations +=
        pressureSolver_.solve(width, pressureRows_, diagonal_, residual_, pressure_);
    const auto &compute = pressureSolver_.computeStats();
    stats_.gpuPressureMs += compute.totalMs;
    stats_.gpuPackingMs += compute.packingMs;
    stats_.gpuUploadMs += compute.uploadMs;
    stats_.gpuComputeWaitMs += compute.computeMs;
    stats_.gpuReadbackMs += compute.readbackMs;
    const auto pressured = std::chrono::steady_clock::now();
    clearDomain(reserved_);
    if (hasImmiscible)
      for (int i : domain_) {
        phaseReservation_[i] = {0, 0};
        if (liquid(i)) {
          phaseReservation_[i][0] = mixture.phase(grid[i].matId);
          if (mixture.mixed(grid[i]))
            phaseReservation_[i][1] = mixture.phase(grid[i].secondaryMatId);
        }
      }
    clearDomain(diagonal_);
    for (int i : domain_) {
      if ((validFaces_[i] & 2))
        velocityX_[i] -= coefficientX_[i] * cell * (pressure_[i + 1] - pressure_[i]);
      if ((validFaces_[i] & 8))
        velocityY_[i] -= coefficientY_[i] * cell * (pressure_[i + width] - pressure_[i]);
      auto propose = [&](int j, float speed, float &flux) {
        if (speed == 0)
          return;
        const int donor = speed > 0 ? i : j, receiver = speed > 0 ? j : i;
        if (!liquid(donor))
          return;
        const bool horizontal = j == i + 1;
        const int stride = horizontal ? 1 : width;
        const auto sample = [&](int offset, unsigned char face) {
          if (!(validFaces_[donor] & face))
            return grid[donor].volume;
          const auto &neighbor = grid[donor + offset];
          return ((hasImmiscible && neighbor.matId > 0 && materials[neighbor.matId].liquid) ||
                  neighbor.matId == grid[donor].matId ||
                  (aqueousTransport && aqueous.compatible(neighbor.matId, grid[donor].matId)))
                     ? neighbor.volume
                 : neighbor.matId == 0 ? 0.0f
                                       : grid[donor].volume;
        };
        const float amount = grid[donor].volume;
        const float left = amount - sample(-stride, horizontal ? 1 : 4);
        const float right = sample(stride, horizontal ? 2 : 8) - amount;
        float slope = 0;
        if ((left > 0 && right > 0) || (left < 0 && right < 0))
          slope = std::copysign(std::max(std::min(2 * std::abs(left), std::abs(right)),
                                         std::min(std::abs(left), 2 * std::abs(right))),
                                left);
        const float courant = speed * stepDt / cell;
        const float faceAmount = std::clamp(
            amount + std::copysign(0.5f, courant) * std::max(0.0f, 1 - std::abs(courant)) * slope,
            0.0f, 1.0f);
        flux = courant * faceAmount;
        diagonal_[donor] += std::abs(flux);
        if (grid[receiver].matId == 0 && !reserved_[receiver])
          reserved_[receiver] = grid[donor].matId;
      };
      if ((validFaces_[i] & 2))
        propose(i + 1, velocityX_[i], fluxX_[i]);
      if ((validFaces_[i] & 8))
        propose(i + width, velocityY_[i], fluxY_[i]);
    }
    for (int i : active_) {
      const float divergence =
          (velocityX_[i] - ((validFaces_[i] & 1) ? velocityX_[i - 1] : 0) + velocityY_[i] -
           ((validFaces_[i] & 4) ? velocityY_[i - width] : 0)) /
          cell;
      stats_.maxDivergence = std::max(stats_.maxDivergence, std::abs(divergence));
    }
    for (int i : domain_)
      volume_[i] = liquid(i) ? grid[i].volume : 0;
    auto budget = [&](int a, int b, float &flux) {
      if (flux == 0)
        return;
      const int donor = flux > 0 ? a : b, receiver = flux > 0 ? b : a;
      if (hasImmiscible) {
        auto tags = phaseReservation_[receiver];
        bool fits = true;
        for (const auto &component : mixture.components(grid[donor]))
          if (component.material && component.volume > 0) {
            const int id = mixture.phase(component.material);
            if (tags[0] == id || tags[1] == id)
              continue;
            if (!tags[0])
              tags[0] = id;
            else if (!tags[1])
              tags[1] = id;
            else
              fits = false;
          }
        if (!fits) {
          flux = 0;
          return;
        }
        phaseReservation_[receiver] = tags;
      } else if (grid[receiver].matId == 0 &&
                 !aqueous.compatible(reserved_[receiver], grid[donor].matId)) {
        flux = 0;
        return;
      }
      const float scale =
          diagonal_[donor] > grid[donor].volume ? grid[donor].volume / diagonal_[donor] : 1.0f;
      flux *= scale;
      volume_[a] -= flux;
      volume_[b] += flux;
    };
    for (int i : domain_) {
      if ((validFaces_[i] & 2))
        budget(i, i + 1, fluxX_[i]);
      if ((validFaces_[i] & 8))
        budget(i, i + width, fluxY_[i]);
    }
    queue_.clear();
    clearDomain(queued_);
    auto enqueue = [&](int i) {
      if (volume_[i] > 1.0f + tolerance && !queued_[i]) {
        queued_[i] = 1;
        queue_.push_back(i);
      }
    };
    for (int i : domain_)
      enqueue(i);
    const auto capacityBegin = std::chrono::steady_clock::now();

    for (std::size_t head = 0; head < queue_.size(); ++head) {
      ++stats_.capacityVisits;
      const int i = queue_[head];
      queued_[i] = 0;
      float incoming = 0;
      auto incomingFaces = [&](auto &&visit) {
        if ((validFaces_[i] & 1) && fluxX_[i - 1] > 0)
          visit(i - 1, fluxX_[i - 1], 1.0f);
        if ((validFaces_[i] & 2) && fluxX_[i] < 0)
          visit(i + 1, fluxX_[i], -1.0f);
        if ((validFaces_[i] & 4) && fluxY_[i - width] > 0)
          visit(i - width, fluxY_[i - width], 1.0f);
        if ((validFaces_[i] & 8) && fluxY_[i] < 0)
          visit(i + width, fluxY_[i], -1.0f);
      };
      incomingFaces([&](int, float flux, float) { incoming += std::abs(flux); });
      if (incoming <= 0)
        continue;
      const float scale =
          static_cast<float>(std::clamp(1.0 - (volume_[i] - 1.0) / incoming, 0.0, 1.0));
      incomingFaces([&](int donor, float &flux, float sign) {
        const float removed = std::abs(flux) * (1.0f - scale);
        flux -= removed * sign;
        volume_[i] -= removed;
        volume_[donor] += removed;
        enqueue(donor);
      });
    }
    const auto capacityEnd = std::chrono::steady_clock::now();
    auto advect = [&](auto chargeFlag, auto hydrationFlag, auto phaseFlag, auto saltFlag) {
      constexpr bool hasImmiscible = decltype(phaseFlag)::value;
      constexpr bool aqueousTransport = decltype(saltFlag)::value;
      constexpr bool chargeTransport = decltype(chargeFlag)::value;
      constexpr bool hydrationTransport = decltype(hydrationFlag)::value;

      cpuParallelFor(domain_.size(), [&](std::size_t first, std::size_t last) {
        for (std::size_t position = first; position < last; ++position) {
          const int i = domain_[position];
          if (!liquid(i) && !reserved_[i])
            continue;
          if (chargeTransport)
            sourceCharge_[i] = liquid(i) ? double(grid[i].electricCharge) / grid[i].volume : 0;
          if (hydrationTransport)
            sourceHydration_[i] = liquid(i) ? std::max(0.f, grid[i].lifetime_counter) *
                                                  mixture.componentVolume(grid[i], freshConcrete) /
                                                  grid[i].volume
                                            : 0;
          auto &source = source_[i];
          source.fields = {temperature[i], humidity[i], nutrients[i], soilWater[i]};
          source.brine = hasImmiscible      ? mixture.aqueousFraction(grid[i])
                         : aqueousTransport ? aqueous.fraction(grid[i])
                                            : 0.f;
          if (hasImmiscible)
            sourcePhase_[i] = {mixture.phase(grid[i].matId),
                               mixture.mixed(grid[i]) ? mixture.phase(grid[i].secondaryMatId) : 0,
                               mixture.secondary(grid[i])};
          source.density = hasImmiscible && liquid(i) ? mixtureDensity_[i]
                           : aqueousTransport && aqueous.contains(grid[i].matId)
                               ? aqueous.density(grid[i])
                               : 1.f;
          source.x = (velocityX_[i] + ((validFaces_[i] & 1) ? velocityX_[i - 1] : 0)) * .5f;
          source.y = (velocityY_[i] + ((validFaces_[i] & 4) ? velocityY_[i - width] : 0)) * .5f;
        }
      });
      cpuParallelFor(domain_.size(), [&](std::size_t first, std::size_t last) {
        for (std::size_t position = first; position < last; ++position) {
          const int i = domain_[position];
          if (!liquid(i) && !reserved_[i])
            continue;
          double outgoing = 0;
          if (validFaces_[i] & 1)
            outgoing += std::max(0.f, -fluxX_[i - 1]);
          if (validFaces_[i] & 2)
            outgoing += std::max(0.f, fluxX_[i]);
          if (validFaces_[i] & 4)
            outgoing += std::max(0.f, -fluxY_[i - width]);
          if (validFaces_[i] & 8)
            outgoing += std::max(0.f, fluxY_[i]);
          const double resident = liquid(i) ? std::max(0.0, grid[i].volume - outgoing) : 0;
          double transported = resident;
          double charge = chargeTransport ? resident * sourceCharge_[i] : 0;
          double hydration = hydrationTransport ? resident * sourceHydration_[i] : 0;
          double brine = resident * source_[i].brine;
          std::array<int, 2> phaseIds{};
          std::array<double, 2> phaseAmounts{};
          double aqueousVolume = 0;
          if (hasImmiscible)
            brine = 0;
          auto addPhases = [&](int donor, double amount) {
            const auto &source = source_[donor];
            const auto &phase = sourcePhase_[donor];
            auto add = [&](int id, double v) {
              if (id <= 0 || v <= 0)
                return;
              int lane = phaseIds[0] == id || phaseIds[0] == 0 ? 0 : 1;
              if (phaseIds[lane] != 0 && phaseIds[lane] != id)
                throw std::runtime_error("Liquid phase reservation invariant");
              phaseIds[lane] = id;
              phaseAmounts[lane] += v;
              if (aqueous.contains(id)) {
                brine += v * source.brine;
                aqueousVolume += v;
              }
            };
            add(phase.phase, amount * (1 - phase.fraction));
            add(phase.second, amount * phase.fraction);
          };
          if (hasImmiscible)
            addPhases(i, resident);
          std::array<double, 4> fields;
          for (int lane = 0; lane < 4; ++lane)
            fields[lane] = resident * source_[i].fields[lane];
          double transportedMass = resident * source_[i].density;
          double mx = liquid(i) ? transportedMass * source_[i].x : 0;
          double my = liquid(i) ? transportedMass * source_[i].y : 0;
          auto incoming = [&](int donor, float amount) {
            if (amount <= 0)
              return;
            transported += amount;
            if (chargeTransport)
              charge += amount * sourceCharge_[donor];
            if (hydrationTransport)
              hydration += amount * sourceHydration_[donor];
            if (hasImmiscible)
              addPhases(donor, amount);
            else
              brine += static_cast<double>(amount) * source_[donor].brine;
            for (int lane = 0; lane < 4; ++lane)
              fields[lane] += static_cast<double>(amount) * source_[donor].fields[lane];
            const double mass = static_cast<double>(amount) * source_[donor].density;
            transportedMass += mass;
            mx += mass * source_[donor].x;
            my += mass * source_[donor].y;
          };
          if (validFaces_[i] & 4)
            incoming(i - width, fluxY_[i - width]);
          if (validFaces_[i] & 1)
            incoming(i - 1, fluxX_[i - 1]);
          if (validFaces_[i] & 2)
            incoming(i + 1, -fluxX_[i]);
          if (validFaces_[i] & 8)
            incoming(i + width, -fluxY_[i]);
          if (chargeTransport)
            advectedCharge_[i] = charge;
          if (hydrationTransport)
            advectedHydration_[i] = hydration;
          auto &result = advected_[i];

          const double inverse = transported > 0 ? 1 / transported : 0;
          for (int lane = 0; lane < 4; ++lane)
            result.fields[lane] = static_cast<float>(fields[lane] * inverse);
          result.brine = static_cast<float>(
              hasImmiscible ? (aqueousVolume > 0 ? brine / aqueousVolume : 0) : brine * inverse);
          if (hasImmiscible) {
            if (phaseAmounts[1] > phaseAmounts[0]) {
              std::swap(phaseIds[0], phaseIds[1]);
              std::swap(phaseAmounts[0], phaseAmounts[1]);
            }
            advectedPhase_[i] = {phaseIds[0], phaseIds[1],
                                 static_cast<float>(phaseAmounts[1] * inverse)};
          }
          const double inverseMass = transportedMass > 0 ? 1 / transportedMass : 0;
          result.x = static_cast<float>(mx * inverseMass);
          result.y = static_cast<float>(my * inverseMass);
        }
      });
      for (int i : domain_) {
        if (!liquid(i) && !reserved_[i])
          continue;
        bool moving = ((validFaces_[i] & 1) && fluxX_[i - 1] < 0) ||
                      ((validFaces_[i] & 2) && fluxX_[i] > 0) ||
                      ((validFaces_[i] & 4) && fluxY_[i - width] < 0) ||
                      ((validFaces_[i] & 8) && fluxY_[i] > 0);
        auto incoming = [&](float amount) {
          if (amount > 0) {
            stats_.transferredVolume += amount;
            moving = true;
          }
        };
        if (validFaces_[i] & 4)
          incoming(fluxY_[i - width]);
        if (validFaces_[i] & 1)
          incoming(fluxX_[i - 1]);
        if (validFaces_[i] & 2)
          incoming(-fluxX_[i]);
        if (validFaces_[i] & 8)
          incoming(-fluxY_[i]);
        if (moving)
          changed(i);
      }
      liquidCells_.clear();
      for (int i : domain_) {
        if (!liquid(i) && !reserved_[i])
          continue;
        const float volume = static_cast<float>(std::max(0.0, volume_[i]));
        if (volume <= 0) {
          grid[i] = Particle{};
          cellType_[i] = 0;
          soilWater[i] = 0;
          continue;
        }
        if (volume > 1.00001f || !std::isfinite(volume))
          throw std::runtime_error("Liquid flux limiter failed capacity invariant");
        if (!liquid(i)) {
          Particle particle;
          particle.matId = reserved_[i];
          particle.color = db.getMaterial(particle.matId).baseColor;
          particle.lifetime_counter = -1;
          grid[i] = particle;
          cellType_[i] = static_cast<std::int16_t>(particle.matId);
        }
        auto &particle = grid[i];
        if (hasImmiscible) {
          const auto &result = advected_[i];
          const auto &phase = advectedPhase_[i];
          mixture.setComponents(particle, phase.phase, volume * (1 - phase.fraction), phase.second,
                                volume * phase.fraction, result.brine);
          cellType_[i] = static_cast<std::int16_t>(particle.matId);
        } else if (aqueousTransport && aqueous.contains(particle.matId)) {
          const float f = std::clamp(advected_[i].brine, 0.f, 1.f);
          particle.brineFraction = f;
          particle.matId = f >= .5f ? aqueous.brine : aqueous.water;
          cellType_[i] = static_cast<std::int16_t>(particle.matId);
          const auto a = db.getMaterial(aqueous.water).baseColor,
                     b = db.getMaterial(aqueous.brine).baseColor;
          auto blend = [&](int x, int y) {
            return static_cast<sf::Uint8>(std::lround(x + (y - x) * f));
          };
          particle.color = {blend(a.r, b.r), blend(a.g, b.g), blend(a.b, b.b)};
        }
        particle.volume = volume;
        if (chargeTransport)
          particle.electricCharge = static_cast<float>(advectedCharge_[i]);
        if (hydrationTransport) {
          const double freshVolume = mixture.componentVolume(particle, freshConcrete);
          particle.lifetime_counter =
              freshVolume > 0 ? static_cast<float>(advectedHydration_[i] / freshVolume) : -1.f;
        }
        particle.velocityX = advected_[i].x / (cell * Units::SimulationHz);
        particle.velocityY = advected_[i].y / (cell * Units::SimulationHz);
        particle.subcellX = particle.subcellY = 0;
        particle.updated_this_frame = true;
        liquidCells_.push_back(i);
        temperature[i] = advected_[i].fields[0];
        humidity[i] = advected_[i].fields[1];
        nutrients[i] = advected_[i].fields[2];
        soilWater[i] = advected_[i].fields[3];
      }
      if (hasImmiscible && gravityScale > 0)
        for (int top : domain_) {
          if (!(validFaces_[top] & 8) || !liquid(top) || !liquid(top + width))
            continue;
          const int bottom = top + width;
          const auto upper = mixture.components(grid[top]),
                     lower = mixture.components(grid[bottom]);
          int heavy = -1, light = -1;
          float heavyDensity = 0, lightDensity = std::numeric_limits<float>::max();
          for (int lane = 0; lane < 2; ++lane) {
            if (upper[lane].material && upper[lane].volume > 0) {
              const float rho =
                  mixture.materialDensity(upper[lane].material, mixture.aqueousFraction(grid[top]));
              if (rho > heavyDensity) {
                heavy = lane;
                heavyDensity = rho;
              }
            }
            if (lower[lane].material && lower[lane].volume > 0) {
              const float rho = mixture.materialDensity(lower[lane].material,
                                                        mixture.aqueousFraction(grid[bottom]));
              if (rho < lightDensity) {
                light = lane;
                lightDensity = rho;
              }
            }
          }
          if (heavy < 0 || light < 0 || heavyDensity <= lightDensity ||
              mixture.phase(upper[heavy].material) == mixture.phase(lower[light].material))
            continue;
          const float viscosity =
              .5f * (mixture.viscosity(grid[top]) + mixture.viscosity(grid[bottom]));
          const float speed =
              std::sqrt(9.81f * gravityScale * cell * (heavyDensity - lightDensity) /
                        (heavyDensity + lightDensity));
          const double amount = std::min(
              {static_cast<double>(upper[heavy].volume), static_cast<double>(lower[light].volume),
               static_cast<double>(speed * stepDt / cell /
                                   (1 + 4 * viscosity * stepDt / (cell * cell)))});
          if (amount <= 0)
            continue;
          auto swapped = [&](const Particle &original,
                             const std::array<LiquidMixture::Component, 2> &values, int outgoing,
                             int incoming, float incomingSalt, Particle &result) {
            std::array<int, 2> ids{};
            std::array<double, 2> amounts{};
            auto add = [&](int id, double v) {
              if (id <= 0 || v <= 0)
                return true;
              id = mixture.phase(id);
              for (int lane = 0; lane < 2; ++lane)
                if (ids[lane] == id || ids[lane] == 0) {
                  ids[lane] = id;
                  amounts[lane] += v;
                  return true;
                }
              return false;
            };
            double aqVolume = 0, saltVolume = 0;
            for (int lane = 0; lane < 2; ++lane) {
              const double v = std::max(0., values[lane].volume - (lane == outgoing ? amount : 0));
              if (!add(values[lane].material, v))
                return false;
              if (aqueous.contains(values[lane].material)) {
                aqVolume += v;
                saltVolume += v * mixture.aqueousFraction(original);
              }
            }
            if (!add(incoming, amount))
              return false;
            if (aqueous.contains(incoming)) {
              aqVolume += amount;
              saltVolume += amount * incomingSalt;
            }
            result = original;
            mixture.setComponents(result, ids[0], static_cast<float>(amounts[0]), ids[1],
                                  static_cast<float>(amounts[1]),
                                  static_cast<float>(aqVolume > 0 ? saltVolume / aqVolume : 0));
            result.volume = original.volume;
            return true;
          };
          Particle newUpper, newLower;
          if (!swapped(grid[top], upper, heavy, lower[light].material,
                       mixture.aqueousFraction(grid[bottom]), newUpper) ||
              !swapped(grid[bottom], lower, light, upper[heavy].material,
                       mixture.aqueousFraction(grid[top]), newLower))
            continue;
          const double massUpper = grid[top].volume * mixture.density(grid[top]),
                       massLower = grid[bottom].volume * mixture.density(grid[bottom]);
          const double newMassUpper = newUpper.volume * mixture.density(newUpper),
                       newMassLower = newLower.volume * mixture.density(newLower);
          for (bool vertical : {false, true}) {
            const float a = vertical ? grid[top].velocityY : grid[top].velocityX,
                        b = vertical ? grid[bottom].velocityY : grid[bottom].velocityX;
            const double exchanged = amount * (heavyDensity * a - lightDensity * b);
            const float va = static_cast<float>((massUpper * a - exchanged) / newMassUpper),
                        vb = static_cast<float>((massLower * b + exchanged) / newMassLower);
            if (vertical) {
              newUpper.velocityY = va;
              newLower.velocityY = vb;
            } else {
              newUpper.velocityX = va;
              newLower.velocityX = vb;
            }
          }
          for (auto *field : {&temperature, &humidity, &nutrients, &soilWater}) {
            const float a = (*field)[top], b = (*field)[bottom];
            (*field)[top] = static_cast<float>(((grid[top].volume - amount) * a + amount * b) /
                                               grid[top].volume);
            (*field)[bottom] = static_cast<float>(
                ((grid[bottom].volume - amount) * b + amount * a) / grid[bottom].volume);
          }
          if (chargeTransport) {
            const double exchange =
                amount * (double(grid[top].electricCharge) / grid[top].volume -
                          double(grid[bottom].electricCharge) / grid[bottom].volume);
            newUpper.electricCharge = static_cast<float>(grid[top].electricCharge - exchange);
            newLower.electricCharge = static_cast<float>(grid[bottom].electricCharge + exchange);
          }
          if (hydrationTransport) {
            const double doseUpper = mixture.componentVolume(grid[top], freshConcrete) *
                                     std::max(0.f, grid[top].lifetime_counter);
            const double doseLower = mixture.componentVolume(grid[bottom], freshConcrete) *
                                     std::max(0.f, grid[bottom].lifetime_counter);
            const double exchange = amount * ((upper[heavy].material == freshConcrete
                                                   ? std::max(0.f, grid[top].lifetime_counter)
                                                   : 0) -
                                              (lower[light].material == freshConcrete
                                                   ? std::max(0.f, grid[bottom].lifetime_counter)
                                                   : 0));
            const double newFreshUpper = mixture.componentVolume(newUpper, freshConcrete),
                         newFreshLower = mixture.componentVolume(newLower, freshConcrete);
            newUpper.lifetime_counter =
                newFreshUpper > 0
                    ? static_cast<float>(std::max(0., doseUpper - exchange) / newFreshUpper)
                    : -1.f;
            newLower.lifetime_counter =
                newFreshLower > 0
                    ? static_cast<float>(std::max(0., doseLower + exchange) / newFreshLower)
                    : -1.f;
          }
          grid[top] = newUpper;
          grid[bottom] = newLower;
          cellType_[top] = static_cast<std::int16_t>(newUpper.matId);
          cellType_[bottom] = static_cast<std::int16_t>(newLower.matId);
          changed(top);
          changed(bottom);
        }
    };
    auto chooseAdvection = [&](auto charge, auto hydration) {
      if (hasImmiscible)
        advect(charge, hydration, std::true_type{}, std::false_type{});
      else if (aqueousTransport)
        advect(charge, hydration, std::false_type{}, std::true_type{});
      else
        advect(charge, hydration, std::false_type{}, std::false_type{});
    };
    if (chargeTransport) {
      if (hydrationTransport)
        chooseAdvection(std::true_type{}, std::true_type{});
      else
        chooseAdvection(std::true_type{}, std::false_type{});
    } else {
      if (hydrationTransport)
        chooseAdvection(std::false_type{}, std::true_type{});
      else
        chooseAdvection(std::false_type{}, std::false_type{});
    }
    const auto end = std::chrono::steady_clock::now();
    auto ms = [](auto a, auto b) {
      return std::chrono::duration<double, std::milli>(b - a).count();
    };
    stats_.preparationMs += ms(begin, prepared);
    stats_.pressureMs += ms(prepared, pressured);
    stats_.capacityMs += ms(capacityBegin, capacityEnd);
    stats_.advectionMs += ms(pressured, end) - ms(capacityBegin, capacityEnd);
  }
  for (int i : liquidCells_)
    stats_.totalVolume += grid[i].volume;
}
