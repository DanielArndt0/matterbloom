#pragma once
#include "ConstructionTools.h"
#include "HumanState.h"
#include <cstddef>
#include <cstdint>
#include <vector>

class World;
class Anatomy {
public:
  using State = HumanState;
  using View = HumanView;
  struct Stats {
    std::size_t humans = 0, parts = 0, woundedCells = 0;
    double bloodVolume = 0, stepMs = 0, externalEnergyJ = 0, muscleHeatJ = 0,
           environmentEnergyJ = 0;
  };
  static Construction::Stamp previewStamp(int scale = 1);
  bool spawn(World &world, int centerX, int topY, int scale = 1);
  void refresh(World &world);
  void beforePhysics(World &world, float dt);
  void step(World &world, float dt);
  int heal(World &world, int x, int y, float radius);
  const std::vector<State> &states() const { return states_; }
  bool restore(const std::vector<State> &states);
  const std::vector<View> &views() const { return views_; }
  const View *view(std::uint32_t id) const;
  static const char *partName(int partId);
  const Stats &stats() const { return stats_; }
  void reset() {
    stats_ = {};
    assemblyKeys_.clear();
    partKeys_.clear();
    states_.clear();
    views_.clear();
  }

private:
  struct BodySample {
    std::uint64_t bodyId = 0;
    std::uint32_t assemblyId = 0;
    int partId = 0;
    float volume = 0, flesh = 0;
    bool connected = false;
  };
  struct Frame {
    std::uint32_t id = 0;
    std::array<float, 13> volume{}, connectedVolume{}, damage{}, temperature{}, px{}, py{};
    float flesh = 0, connectedFlesh = 0;
    bool breathing = true;
  };
  Stats stats_;
  std::vector<State> states_;
  std::vector<View> views_;
  std::vector<BodySample> bodies_;
  std::vector<Frame> frames_;
  std::vector<RigidBodySystem::HumanControl> controls_;
  void rebuild(World &world);
  void updateViews(World &world);
  void depositHeat(World &world, std::uint32_t assemblyId, double joules);
  std::vector<std::uint32_t> assemblyKeys_;
  std::vector<std::uint64_t> partKeys_;
};
