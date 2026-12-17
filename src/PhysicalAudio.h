#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

class World;

class PhysicalAudio {
public:
  struct Stats {
    bool ready = false;
    std::size_t readyBuffers = 0, activeVoices = 0;
    std::uint64_t submitted = 0, discarded = 0, submittedShots = 0, submittedProjectileImpacts = 0;
  };
  PhysicalAudio();
  ~PhysicalAudio();
  PhysicalAudio(const PhysicalAudio &) = delete;
  PhysicalAudio &operator=(const PhysicalAudio &) = delete;
  void setEnabled(bool enabled);
  void setVolume(float volume);
  void setListener(float xCells, float yCells, float radiusCells);
  void update(const World &world, float dt, bool paused);
  void stop();
  const Stats &stats() const;
  static bool verifySynthesis(std::string *report = nullptr);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
