#pragma once
#include <array>
#include <cstdint>
#include <vector>

class World;
class ProjectileSystem {
public:
  enum class Weapon { Pistol, Rifle, Shotgun };
  struct FeedbackEvent {
    enum class Kind { Shot, Impact };
    Kind kind = Kind::Shot;
    std::uint64_t serial = 0;
    Weapon weapon = Weapon::Pistol;
    int materialId = 0;
    float x = 0, y = 0, dx = 1, dy = 0, time = 0, energy = 0;
  };
  static constexpr std::size_t feedbackCapacity = 64;
  struct WeaponDef {
    const char *name;
    float muzzleSpeed, mass, cooldown, spread;
    int pellets;
  };
  struct Projectile {
    float x = 0, y = 0, previousX = 0, previousY = 0, vx = 0, vy = 0, mass = .008f, energy = 0,
          lifetime = 0;
  };
  struct State {
    std::vector<Projectile> projectiles;
    std::array<int, 3> ammunition{{120, 90, 24}};
    std::array<float, 3> cooldown{{0, 0, 0}};
    std::uint32_t serial = 0;
  };
  struct Stats {
    int active = 0, hits = 0;
    std::uint64_t shots = 0;
    double injectedEnergyJ = 0, absorbedEnergyJ = 0, expiredEnergyJ = 0, stepMs = 0;
  };
  static constexpr std::size_t maximumProjectiles = 128;
  static const WeaponDef &specification(Weapon weapon);
  bool fire(World &world, float x, float y, float dx, float dy, Weapon weapon);
  void step(World &world, float dt);
  void reset();
  int ammo(Weapon weapon) const;
  void reload(Weapon weapon);
  const std::vector<Projectile> &projectiles() const { return data.projectiles; }
  const State &state() const { return data; }
  bool restore(const State &state);
  const Stats &stats() const { return stats_; }
  const std::array<FeedbackEvent, feedbackCapacity> &feedbackEvents() const { return feedback_; }
  std::uint64_t feedbackSerial() const { return feedbackSerial_; }
  std::uint64_t feedbackGeneration() const { return feedbackGeneration_; }

private:
  State data;
  Stats stats_;
  std::array<FeedbackEvent, feedbackCapacity> feedback_{};
  std::uint64_t feedbackSerial_ = 0, feedbackGeneration_ = 1;
  int feedbackImpacts_ = 0;
  void emitFeedback(FeedbackEvent::Kind kind, Weapon weapon, int material, float x, float y,
                    float dx, float dy, float time, float energy);
};
