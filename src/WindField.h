#pragma once

#include "Particle.h"
#include <vector>

class WindField {
public:
  struct Velocity {
    float x = 0, y = 0;
  };
  struct Stats {
    double stepMs = 0;
    int tiles = 0, blockedFaces = 0;
    float maxSpeed = 0;
    bool geometryRebuilt = false, quietFixedPoint = false;
  };
  static constexpr int tileSize = 8;
  void step(int width, int height, const std::vector<Particle> &grid,
            const std::vector<float> &temperature, float ambientWindMS, float dt,
            float simulationTime);
  Velocity sample(float xCells, float yCells) const;
  void addImpulse(float x, float y, float radius, float directionX, float directionY,
                  float speedMS);
  void reset();
  int tileWidth() const { return columns_; }
  int tileHeight() const { return rows_; }
  const std::vector<Velocity> &velocities() const { return velocity_; }
  const Stats &stats() const { return stats_; }
  bool restore(int width, int height, const std::vector<Velocity> &velocity);

private:
  int width_ = 0, height_ = 0, columns_ = 0, rows_ = 0;
  std::vector<Velocity> velocity_, source_;
  std::vector<float> u_, v_, openU_, openV_, pressure_, nextPressure_, divergence_, air_, heat_,
      gas_;
  std::vector<unsigned char> obstacle_, outside_;
  std::vector<int> component_, queue_;
  Stats stats_;
  bool geometryValid_ = false, motionless_ = true;
  int blockedFaces_ = 0;
  void resize(int width, int height);
};
