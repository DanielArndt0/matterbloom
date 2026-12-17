#include "WindField.h"
#include "MaterialDB.h"
#include "Units.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace {
constexpr float maximumSpeed = 200.f;
float bounded(float value) {
  return std::isfinite(value) ? std::clamp(value, -maximumSpeed, maximumSpeed) : 0.f;
}
}

void WindField::resize(int width, int height) {
  geometryValid_ = false;
  motionless_ = true;
  blockedFaces_ = 0;
  width_ = width;
  height_ = height;
  columns_ = (width + tileSize - 1) / tileSize;
  rows_ = (height + tileSize - 1) / tileSize;
  const int count = columns_ * rows_;
  velocity_.assign(count, {});
  source_.resize(count);
  for (auto *buffer : {&pressure_, &nextPressure_, &divergence_, &air_, &heat_, &gas_})
    buffer->assign(count, 0);
  u_.assign((columns_ + 1) * rows_, 0);
  v_.assign(columns_ * (rows_ + 1), 0);
  openU_ = u_;
  openV_ = v_;
  obstacle_.assign(static_cast<std::size_t>(width) * height, 0);
  outside_.assign(count, 0);
  component_.assign(count, -1);
  queue_.clear();
  queue_.reserve(count);
}

void WindField::reset() {
  width_ = height_ = columns_ = rows_ = 0;
  stats_ = {};
  geometryValid_ = false;
  motionless_ = true;
  blockedFaces_ = 0;
  velocity_.clear();
  source_.clear();
  u_.clear();
  v_.clear();
  openU_.clear();
  openV_.clear();
  pressure_.clear();
  nextPressure_.clear();
  obstacle_.clear();
  component_.clear();
  outside_.clear();
}

bool WindField::restore(int width, int height, const std::vector<Velocity> &values) {
  if (width < 2 || height < 2 || width > 4096 || height > 4096 ||
      values.size() != static_cast<std::size_t>((width + tileSize - 1) / tileSize) *
                           ((height + tileSize - 1) / tileSize))
    return false;
  for (const auto value : values)
    if (!std::isfinite(value.x) || !std::isfinite(value.y) || std::abs(value.x) > maximumSpeed ||
        std::abs(value.y) > maximumSpeed)
      return false;
  resize(width, height);
  velocity_ = values;
  for (auto value : values)
    motionless_ = motionless_ && value.x == 0 && value.y == 0;
  for (int y = 0; y < rows_; ++y)
    for (int x = 0; x <= columns_; ++x)
      u_[y * (columns_ + 1) + x] = .5f * (velocity_[y * columns_ + std::max(0, x - 1)].x +
                                          velocity_[y * columns_ + std::min(columns_ - 1, x)].x);
  for (int y = 0; y <= rows_; ++y)
    for (int x = 0; x < columns_; ++x)
      v_[y * columns_ + x] = .5f * (velocity_[std::max(0, y - 1) * columns_ + x].y +
                                    velocity_[std::min(rows_ - 1, y) * columns_ + x].y);
  return true;
}

void WindField::step(int width, int height, const std::vector<Particle> &grid,
                     const std::vector<float> &temperature, float ambientWindMS, float dt,
                     float simulationTime) {
  if (width < 2 || height < 2 || width > 4096 || height > 4096 ||
      grid.size() != static_cast<std::size_t>(width) * height ||
      temperature.size() != grid.size() || !std::isfinite(ambientWindMS) || !std::isfinite(dt) ||
      dt < 0 || dt > .1f || !std::isfinite(simulationTime))
    throw std::invalid_argument("Invalid wind field input");
  const auto begin = std::chrono::steady_clock::now();
  if (width != width_ || height != height_)
    resize(width, height);
  stats_ = {};
  stats_.tiles = columns_ * rows_;
  std::array<bool, 256> blocked{}, gaseous{};
  std::array<float, 256> gasDensity{};
  const auto &db = MaterialDB::getInstance();
  for (int id = 1; id < 256; ++id) {
    const auto &material = db.getMaterial(id);
    gaseous[id] = material.state == MatterState::Gas || material.state == MatterState::Plasma;
    blocked[id] = !gaseous[id] && material.id == id;
    gasDensity[id] = std::clamp(material.gasDensityRatio, .05f, 8.f);
  }
  std::fill(air_.begin(), air_.end(), 0);
  std::fill(heat_.begin(), heat_.end(), 0);
  std::fill(gas_.begin(), gas_.end(), 0);
  std::fill(source_.begin(), source_.end(), Velocity{});
  bool geometryChanged = !geometryValid_;
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const int i = y * width + x, t = (y / tileSize) * columns_ + x / tileSize;
      const auto &p = grid[i];
      const int id = p.matId > 0 && p.matId < 256 ? p.matId : 0;
      const float volume = std::isfinite(p.volume) ? std::clamp(p.volume, 0.f, 1.f) : 0;
      const bool obstacle = id && blocked[id] && p.volume >= .5f;
      geometryChanged = geometryChanged || obstacle_[i] != obstacle;
      obstacle_[i] = obstacle;
      if (!obstacle_[i])
        air_[t] += 1;
      if (id && std::isfinite(temperature[i])) {
        heat_[t] += std::max(0.f, temperature[i] - .06f) * volume;
        if (gaseous[id])
          gas_[t] += (gasDensity[id] - 1) * volume;
      }
      if (id && blocked[id] && (!y || !obstacle_[i - width])) {
        source_[t].x += bounded(p.velocityX * Units::CellMeters * Units::SimulationHz);
        source_[t].y += bounded(p.velocityY * Units::CellMeters * Units::SimulationHz);
      }
    }
  if (geometryChanged) {
    auto solid = [&](int x, int y) {
      return x >= 0 && y >= 0 && x < width && y < height && obstacle_[y * width + x];
    };
    for (int ty = 0; ty < rows_; ++ty)
      for (int tx = 0; tx <= columns_; ++tx) {
        const int left = std::max(0, tx * tileSize - tileSize / 2),
                  right = std::min(width - 1, tx * tileSize + tileSize / 2);
        int open = 0, total = 0;
        for (int y = ty * tileSize; y < std::min(height, (ty + 1) * tileSize); ++y) {
          bool free = true;
          for (int x = left; x <= right; ++x)
            free = free && !solid(x, y);
          open += free;
          ++total;
        }
        openU_[ty * (columns_ + 1) + tx] = float(open) / std::max(1, total);
      }
    for (int ty = 0; ty <= rows_; ++ty)
      for (int tx = 0; tx < columns_; ++tx) {
        const int top = std::max(0, ty * tileSize - tileSize / 2),
                  bottom = std::min(height - 1, ty * tileSize + tileSize / 2);
        int open = 0, total = 0;
        for (int x = tx * tileSize; x < std::min(width, (tx + 1) * tileSize); ++x) {
          bool free = true;
          for (int y = top; y <= bottom; ++y)
            free = free && !solid(x, y);
          open += free;
          ++total;
        }
        openV_[ty * columns_ + tx] = float(open) / std::max(1, total);
      }
    std::fill(component_.begin(), component_.end(), -1);
    std::fill(outside_.begin(), outside_.end(), 0);
    int component = 0;
    for (int start = 0; start < columns_ * rows_; ++start) {
      if (air_[start] == 0 || component_[start] >= 0)
        continue;
      queue_.clear();
      queue_.push_back(start);
      component_[start] = component;
      bool outside = false;
      for (std::size_t head = 0; head < queue_.size(); ++head) {
        const int i = queue_[head], x = i % columns_, y = i / columns_;
        outside = outside || (x == 0 && openU_[y * (columns_ + 1)] > 0) ||
                  (x == columns_ - 1 && openU_[y * (columns_ + 1) + columns_] > 0) ||
                  (y == 0 && openV_[x] > 0) || (y == rows_ - 1 && openV_[rows_ * columns_ + x] > 0);
        auto visit = [&](int j, float face) {
          if (face > 0 && air_[j] > 0 && component_[j] < 0) {
            component_[j] = component;
            queue_.push_back(j);
          }
        };
        if (x)
          visit(i - 1, openU_[y * (columns_ + 1) + x]);
        if (x + 1 < columns_)
          visit(i + 1, openU_[y * (columns_ + 1) + x + 1]);
        if (y)
          visit(i - columns_, openV_[y * columns_ + x]);
        if (y + 1 < rows_)
          visit(i + columns_, openV_[(y + 1) * columns_ + x]);
      }
      if (outside)
        for (int i : queue_)
          outside_[i] = 1;
      ++component;
    }
    blockedFaces_ = 0;
    for (float face : openU_)
      blockedFaces_ += face <= 0;
    for (float face : openV_)
      blockedFaces_ += face <= 0;
    geometryValid_ = true;
  }
  stats_.geometryRebuilt = geometryChanged;
  stats_.blockedFaces = blockedFaces_;
  if (motionless_ && ambientWindMS == 0) {
    bool source = false;
    for (int i = 0; i < columns_ * rows_ && !source; ++i)
      source = heat_[i] != 0 || gas_[i] != 0 || source_[i].x != 0 || source_[i].y != 0;
    if (!source) {
      stats_.quietFixedPoint = true;
      stats_.stepMs =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin)
              .count();
      return;
    }
  }
  const float relaxation = 1 - std::exp(-2.5f * dt), decay = std::exp(-.35f * dt);
  const float gust =
      1 + .07f * std::sin(simulationTime * .37f) + .03f * std::sin(simulationTime * .91f);
  const float ambient = bounded(ambientWindMS * gust);
  for (int y = 0; y < rows_; ++y) {
    float wake = 1;
    bool seenAir = false;
    for (int n = 0; n <= columns_; ++n) {
      const int x = ambient >= 0 ? n : columns_ - n, face = y * (columns_ + 1) + x;
      const int a = y * columns_ + std::max(0, x - 1), b = y * columns_ + std::min(columns_ - 1, x);
      const float openness = openU_[face];
      if (openness <= 0) {
        u_[face] = 0;
        if (seenAir)
          wake = 0;
        continue;
      }
      if (!seenAir) {
        seenAir = true;
        wake = 1;
      }
      const float target = (outside_[a] || outside_[b]) ? ambient * wake : 0;
      const float motion = .5f * (source_[a].x + source_[b].x) / (tileSize * tileSize);
      u_[face] =
          bounded((u_[face] * decay + (target - u_[face]) * relaxation + motion * dt) * openness);
      wake += .12f * (1 - wake);
    }
  }
  for (int y = 0; y <= rows_; ++y)
    for (int x = 0; x < columns_; ++x) {
      const int face = y * columns_ + x, a = std::max(0, y - 1) * columns_ + x,
                b = std::min(rows_ - 1, y) * columns_ + x;
      if (openV_[face] <= 0) {
        v_[face] = 0;
        continue;
      }
      const float buoyancy = (gas_[a] + gas_[b]) * 3.f / (tileSize * tileSize) -
                             (heat_[a] + heat_[b]) * 8.f / (tileSize * tileSize);
      const float motion = .5f * (source_[a].y + source_[b].y) / (tileSize * tileSize);
      v_[face] = bounded((v_[face] * decay + dt * (buoyancy + motion)) * openV_[face]);
    }
  const float spacing = tileSize * Units::CellMeters;
  for (int y = 0; y < rows_; ++y)
    for (int x = 0; x < columns_; ++x) {
      const int i = y * columns_ + x;
      divergence_[i] = (u_[y * (columns_ + 1) + x + 1] - u_[y * (columns_ + 1) + x] +
                        v_[(y + 1) * columns_ + x] - v_[y * columns_ + x]) *
                       spacing;
    }
  std::fill(pressure_.begin(), pressure_.end(), 0);
  for (int iteration = 0; iteration < 24; ++iteration) {
    for (int y = 0; y < rows_; ++y)
      for (int x = 0; x < columns_; ++x) {
        const int i = y * columns_ + x;
        float sum = 0, weight = 0;
        auto term = [&](int j, float face) {
          sum += face * pressure_[j];
          weight += face;
        };
        const float left = openU_[y * (columns_ + 1) + x],
                    right = openU_[y * (columns_ + 1) + x + 1];
        const float up = openV_[y * columns_ + x], down = openV_[(y + 1) * columns_ + x];
        if (x)
          term(i - 1, left);
        else
          weight += left;
        if (x + 1 < columns_)
          term(i + 1, right);
        else
          weight += right;
        if (y)
          term(i - columns_, up);
        else
          weight += up;
        if (y + 1 < rows_)
          term(i + columns_, down);
        else
          weight += down;
        nextPressure_[i] = weight > 0 ? (sum - divergence_[i]) / weight : 0;
      }
    pressure_.swap(nextPressure_);
  }
  motionless_ = true;
  for (int y = 0; y < rows_; ++y)
    for (int x = 0; x <= columns_; ++x) {
      const int face = y * (columns_ + 1) + x;
      const float a = x ? pressure_[y * columns_ + x - 1] : 0,
                  b = x < columns_ ? pressure_[y * columns_ + x] : 0;
      u_[face] = bounded(u_[face] - openU_[face] * (b - a) / spacing);
      motionless_ = motionless_ && u_[face] == 0;
    }
  for (int y = 0; y <= rows_; ++y)
    for (int x = 0; x < columns_; ++x) {
      const int face = y * columns_ + x;
      const float a = y ? pressure_[(y - 1) * columns_ + x] : 0,
                  b = y < rows_ ? pressure_[y * columns_ + x] : 0;
      v_[face] = bounded(v_[face] - openV_[face] * (b - a) / spacing);
      motionless_ = motionless_ && v_[face] == 0;
    }
  for (int y = 0; y < rows_; ++y)
    for (int x = 0; x < columns_; ++x) {
      auto &value = velocity_[y * columns_ + x];
      value = {.5f * (u_[y * (columns_ + 1) + x] + u_[y * (columns_ + 1) + x + 1]),
               .5f * (v_[y * columns_ + x] + v_[(y + 1) * columns_ + x])};
      if (air_[y * columns_ + x] == 0)
        value = {};
      stats_.maxSpeed = std::max(stats_.maxSpeed, std::hypot(value.x, value.y));
    }
  stats_.stepMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
}

WindField::Velocity WindField::sample(float x, float y) const {
  if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || y < 0 || x >= width_ || y >= height_ ||
      velocity_.empty())
    return {};
  if (obstacle_[static_cast<int>(y) * width_ + static_cast<int>(x)])
    return {};
  const int reference =
      std::min(rows_ - 1, int(y) / tileSize) * columns_ + std::min(columns_ - 1, int(x) / tileSize);
  const float gx = (x + .5f) / tileSize - .5f, gy = (y + .5f) / tileSize - .5f;
  const int left = int(std::floor(gx)), top = int(std::floor(gy));
  const float fx = gx - left, fy = gy - top;
  Velocity result{};
  float weight = 0;
  for (int dy = 0; dy < 2; ++dy)
    for (int dx = 0; dx < 2; ++dx) {
      const int xx = std::clamp(left + dx, 0, columns_ - 1),
                yy = std::clamp(top + dy, 0, rows_ - 1), i = yy * columns_ + xx;
      if (component_[reference] >= 0 && component_[i] != component_[reference])
        continue;
      const float w = (dx ? fx : 1 - fx) * (dy ? fy : 1 - fy);
      weight += w;
      result.x += velocity_[i].x * w;
      result.y += velocity_[i].y * w;
    }
  if (weight > 0) {
    result.x /= weight;
    result.y /= weight;
  }
  return result;
}

void WindField::addImpulse(float x, float y, float radius, float dx, float dy, float speed) {
  if (velocity_.empty() || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(radius) ||
      radius <= 0 || x < 0 || y < 0 || x >= width_ || y >= height_ || !std::isfinite(dx) ||
      !std::isfinite(dy) || !std::isfinite(speed))
    return;
  const float length = std::hypot(dx, dy);
  if (length <= 0)
    return;
  dx /= length;
  dy /= length;
  if (speed != 0)
    motionless_ = false;
  const int reference = (std::clamp(int(y), 0, height_ - 1) / tileSize) * columns_ +
                        std::clamp(int(x), 0, width_ - 1) / tileSize;
  for (int ty = 0; ty < rows_; ++ty)
    for (int tx = 0; tx < columns_; ++tx) {
      const float distance = std::hypot((tx + .5f) * tileSize - x, (ty + .5f) * tileSize - y);
      if (distance >= radius || air_[ty * columns_ + tx] <= 0 ||
          component_[ty * columns_ + tx] != component_[reference])
        continue;
      const float impulse =
          std::clamp(speed, -maximumSpeed, maximumSpeed) * (1 - distance / radius);
      auto &value = velocity_[ty * columns_ + tx];
      value.x = bounded(value.x + dx * impulse);
      value.y = bounded(value.y + dy * impulse);
    }
  for (int ty = 0; ty < rows_; ++ty)
    for (int tx = 0; tx <= columns_; ++tx)
      u_[ty * (columns_ + 1) + tx] = .5f *
                                     (velocity_[ty * columns_ + std::max(0, tx - 1)].x +
                                      velocity_[ty * columns_ + std::min(columns_ - 1, tx)].x) *
                                     openU_[ty * (columns_ + 1) + tx];
  for (int ty = 0; ty <= rows_; ++ty)
    for (int tx = 0; tx < columns_; ++tx)
      v_[ty * columns_ + tx] = .5f *
                               (velocity_[std::max(0, ty - 1) * columns_ + tx].y +
                                velocity_[std::min(rows_ - 1, ty) * columns_ + tx].y) *
                               openV_[ty * columns_ + tx];
}
