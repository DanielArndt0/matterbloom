#pragma once

#include "Particle.h"
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class WindField;

class RigidBodySystem {
public:
  struct Grid {
    int width, height;
    std::vector<Particle> &particles;
    std::array<std::vector<float> *, 2> temperature, humidity, nutrients, soilWater;
    const std::vector<float> *liquidPressure = nullptr;
    bool pressureProjected = false;
    float windSpeed = 0;
    const WindField *windField = nullptr;
  };
  struct CellState {
    float localX = 0, localY = 0;
    int gridIndex = -1;
    unsigned char exposedEdges = 0;
    Particle particle;
    std::array<float, 2> temperature{}, humidity{}, nutrients{}, soilWater{};
  };
  struct BodyState {
    std::uint64_t id = 0;
    float x = 0, y = 0, angle = 0;
    float vx = 0, vy = 0, omega = 0;
    bool anchored = false;
    std::vector<CellState> cells;
  };
  struct Stats {
    std::size_t bodies = 0, dynamicShapes = 0, staticShapes = 0;
    std::uint64_t geometryRebuilds = 0, rejectedSteps = 0;
    std::uint64_t fluidConstraints = 0, rasterConstraints = 0;
    double synchronizeMs = 0, solverMs = 0, rasterMs = 0;
    double refreshMs = 0, splitMs = 0, createMs = 0, discoverMs = 0, terrainMs = 0;
    double matchingMs = 0, displacementMs = 0;
    std::size_t cellsRefreshed = 0, fragmentsCreated = 0, matchingVisits = 0;
    std::uint64_t brokenConnections = 0;
  };
  enum class ConnectionType { Hinge, Spring, Rope, Weld };
  struct ConnectionState {
    std::uint64_t id = 0, bodyA = 0, bodyB = 0;
    ConnectionType type = ConnectionType::Hinge;
    float localAx = 0, localAy = 0, localBx = 0, localBy = 0;
    float length = 0, referenceAngle = 0, stiffness = 3, damping = .7f;
    float maxForce = 10000, maxTorque = 10000;
    bool limitEnabled = false;
    float lowerAngle = -3.14159265f, upperAngle = 3.14159265f;
  };
  struct ConnectionView {
    ConnectionState state;
    float ax = 0, ay = 0, bx = 0, by = 0, force = 0, torque = 0;
  };
  struct HumanControl {
    std::uint32_t assemblyId = 0;
    std::array<float, 13> strength{};
    float vitality = 0, shock = 0, cold = 0;
    double energyJ = 0;
    float phase = 0;
  };
  struct HumanWork {
    std::uint32_t assemblyId = 0;
    double positiveWorkJ = 0, dissipatedJ = 0;
    double motorWorkEstimateJ = 0, motorBoundErrorEstimateJ = 0;
    bool supported = false;
    float balance = 0;
  };
  void setHumanControls(const std::vector<HumanControl> &controls);
  const std::vector<HumanWork> &humanWork() const;
  struct PhysicalEvent {
    enum class Kind { Impact, Splash };
    std::uint64_t serial = 0;
    Kind kind = Kind::Impact;
    int materialId = 0;
    float x = 0, y = 0, energy = 0, speed = 0;
  };
  static constexpr std::size_t eventCapacity = 64;

  RigidBodySystem();
  ~RigidBodySystem();
  RigidBodySystem(RigidBodySystem &&) noexcept;
  RigidBodySystem &operator=(RigidBodySystem &&) noexcept;
  RigidBodySystem(const RigidBodySystem &) = delete;
  RigidBodySystem &operator=(const RigidBodySystem &) = delete;
  void reset();
  void invalidate(int gridIndex);
  bool owns(int gridIndex) const;
  const BodyState *bodyAt(int gridIndex) const;
  void synchronize(Grid &grid);
  static bool isCohesiveMaterial(int materialId);
  bool step(Grid &grid, float dt, float gravityScale);
  bool beginDrag(Grid &grid, float x, float y, float maxForce);
  void dragTo(float x, float y, float maxForce);
  void endDrag();
  bool isDragging() const;
  bool aimAt(Grid &grid, float gripX, float gripY, float targetAngleRad, float maxTorqueNm = 10000);
  void endAim();
  bool applyImpulse(Grid &grid, float x, float y, float impulseX, float impulseY);

  bool connect(Grid &grid, ConnectionType type, float ax, float ay, float bx, float by,
               float maxForce = 10000, float stiffness = 3, float damping = .7f,
               float maxTorque = 10000, bool limitEnabled = false, float lowerAngle = -3.14159265f,
               float upperAngle = 3.14159265f);
  bool removeConnection(std::uint64_t id);
  std::size_t disconnectAt(float x, float y, float radius);
  const std::vector<ConnectionState> &connections() const;
  const std::vector<ConnectionView> &connectionViews() const;
  void restoreConnections(const std::vector<ConnectionState> &states);
  std::vector<BodyState> exportState() const;
  std::size_t bodyCount() const;
  const BodyState &body(std::size_t index) const;
  void restoreState(const std::vector<BodyState> &states, Grid &grid);
  const Stats &stats() const;
  const std::array<PhysicalEvent, eventCapacity> &physicalEvents() const;
  std::uint64_t eventSerial() const;
  const std::string &lastError() const;
  static constexpr float cellMeters() { return 0.08f; }

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
