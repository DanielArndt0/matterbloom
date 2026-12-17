#include "PhysicalAudio.h"
#include "World.h"
#include <SFML/Audio.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {
constexpr unsigned sampleRate = 22050;
constexpr float pi = 3.14159265358979323846f;
enum Family { Glass, Metal, Wood, Stone, Drop, Splash, Pistol, Rifle, Shotgun, FamilyCount };
constexpr std::array<float, FamilyCount> durations = {.29f, .42f, .19f, .17f, .17f,
                                                      .34f, .18f, .15f, .26f};
constexpr std::array<float, FamilyCount> cooldowns = {.13f, .16f, .11f, .10f, .09f,
                                                      .18f, .10f, .07f, .22f};

std::vector<sf::Int16> synthesize(int family, int variant) {
  const float duration = durations[family];
  std::vector<sf::Int16> samples(static_cast<std::size_t>(duration * sampleRate));
  std::uint32_t random = 0x87a34b19u + static_cast<unsigned>(family * 997 + variant * 413);
  float low = 0, phase = 0;
  const float tuning = .96f + .04f * variant;
  for (std::size_t i = 0; i < samples.size(); ++i) {
    const float t = static_cast<float>(i) / sampleRate;
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    const float noise = (random & 65535u) / 32767.5f - 1;
    low += (noise - low) * (family == Splash ? .18f : .08f);
    float signal = 0;
    if (family == Glass || family == Metal) {
      const float base = family == Glass ? 1950.f : 640.f;
      constexpr float ratios[] = {1.f, 1.414f, 2.63f, 3.58f};
      for (int mode = 0; mode < 4; ++mode) {
        const float decay = family == Glass ? 13.f + mode * 9.f : 8.f + mode * 7.f;
        signal += std::sin(2 * pi * base * tuning * ratios[mode] * t) * std::exp(-decay * t) /
                  (mode + 2.f);
      }
      signal += noise * .11f * std::exp(-80 * t);
    } else if (family == Wood) {
      signal = .62f * std::sin(2 * pi * 175 * tuning * t) * std::exp(-34 * t) +
               .28f * std::sin(2 * pi * 463 * tuning * t) * std::exp(-51 * t) +
               low * .7f * std::exp(-25 * t);
    } else if (family == Stone) {
      signal = low * 1.5f * std::exp(-29 * t) +
               .34f * std::sin(2 * pi * 81 * tuning * t) * std::exp(-32 * t) +
               noise * .16f * std::exp(-120 * t);
    } else if (family == Drop) {
      phase += 2 * pi * (380 + 900 * std::exp(-39 * t)) * tuning / sampleRate;
      signal = .78f * std::sin(phase) * std::exp(-29 * t) + low * .22f * std::exp(-33 * t);
    } else if (family >= Pistol) {
      const float base = family == Pistol ? 112.f : family == Rifle ? 145.f : 79.f;
      phase += 2 * pi * (base + base * 2 * std::exp(-70 * t)) * tuning / sampleRate;
      const float crack = noise * std::exp(-(family == Rifle ? 115.f : 90.f) * t);
      const float body = std::sin(phase) * std::exp(-(family == Shotgun ? 24.f : 38.f) * t);
      const float tail = low * std::exp(-(family == Shotgun ? 15.f : 28.f) * t);
      signal = .84f * crack + .65f * body + .55f * tail;
    } else {
      phase += 2 * pi * (170 + 260 * std::exp(-23 * t)) * tuning / sampleRate;
      const float bubbles = .65f + .35f * std::sin(2 * pi * 31 * t);
      signal = low * 1.5f * std::exp(-11 * t) * bubbles +
               .25f * std::sin(phase) * std::exp(-19 * t) + noise * .10f * std::exp(-36 * t);
    }
    const float attack = std::min(1.f, t / .002f);
    const float release =
        std::min(1.f, static_cast<float>(samples.size() - 1 - i) / (sampleRate * .006f));
    const float shaped = signal * attack * release;
    samples[i] = static_cast<sf::Int16>(std::clamp(shaped, -1.f, 1.f) * 16000);
  }
  return samples;
}

int materialFamily(int materialId) {
  const auto &material = MaterialDB::getInstance().getMaterial(materialId);
  if (material.name == "Glass" || material.name == "Ice" || material.name == "Obsidian")
    return Glass;
  if (material.name == "Metal" || material.name == "ReinforcedConcrete")
    return Metal;
  if (material.name == "Wood" || material.name == "Rubber")
    return Wood;
  if (material.name == "Flesh" || material.name == "Blood")
    return Drop;
  return Stone;
}
int familyOf(const RigidBodySystem::PhysicalEvent &event) {
  if (event.kind == RigidBodySystem::PhysicalEvent::Kind::Splash)
    return event.energy < .12f ? Drop : Splash;
  return materialFamily(event.materialId);
}

}

struct PhysicalAudio::Impl {
  std::array<std::array<sf::SoundBuffer, 3>, FamilyCount> buffers;
  struct Voice {
    sf::Sound sound;
    float priority = 0;
  };
  std::array<Voice, 8> voices;
  std::array<float, FamilyCount> cooldown{};
  Stats stats;
  bool enabled = true, skipPending = false, listenerSet = false;
  float volume = 26, x = 0, y = 0, radius = 128;
  std::uint64_t consumed = 0, consumedProjectile = 0, projectileGeneration = 0, previousStep = 0;
  const World *previousWorld = nullptr;

  Impl() {
    for (int family = 0; family < FamilyCount; ++family)
      for (int variant = 0; variant < 3; ++variant) {
        const auto samples = synthesize(family, variant);
        if (buffers[family][variant].loadFromSamples(samples.data(), samples.size(), 1, sampleRate))
          ++stats.readyBuffers;
      }
    stats.ready = stats.readyBuffers == FamilyCount * 3;
    for (auto &voice : voices) {
      voice.sound.setRelativeToListener(true);
      voice.sound.setAttenuation(0);
    }
  }
  void stop() {
    for (auto &voice : voices) {
      voice.sound.stop();
      voice.priority = 0;
    }
    stats.activeVoices = 0;
    cooldown.fill(0);
  }
};

PhysicalAudio::PhysicalAudio() : impl(std::make_unique<Impl>()) {}
PhysicalAudio::~PhysicalAudio() = default;
void PhysicalAudio::setEnabled(bool enabled) {
  if (enabled == impl->enabled)
    return;
  impl->enabled = enabled;
  impl->skipPending = true;
  if (!enabled)
    impl->stop();
}
void PhysicalAudio::setVolume(float volume) {
  impl->volume = std::isfinite(volume) ? std::clamp(volume, 0.f, 100.f) : 0;
  if (impl->volume == 0) {
    impl->stop();
    impl->skipPending = true;
  }
}
void PhysicalAudio::setListener(float x, float y, float radius) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(radius))
    return;
  impl->x = x;
  impl->y = y;
  impl->radius = std::max(8.f, radius);
  impl->listenerSet = true;
}
void PhysicalAudio::stop() {
  impl->stop();
  impl->skipPending = true;
}
const PhysicalAudio::Stats &PhysicalAudio::stats() const { return impl->stats; }

void PhysicalAudio::update(const World &world, float dt, bool paused) {
  auto &state = *impl;
  dt = std::isfinite(dt) ? std::clamp(dt, 0.f, 1.f) : 0;
  const auto &bodies = world.getRigidBodies();
  const auto &projectiles = world.getProjectileSystem();
  const auto serial = bodies.eventSerial(), projectileSerial = projectiles.feedbackSerial(),
             step = world.getSimulationSteps();
  if (state.previousWorld != &world || step < state.previousStep || serial < state.consumed)
    state.consumed = 0;
  if (state.previousWorld != &world || step < state.previousStep ||
      projectileSerial < state.consumedProjectile ||
      state.projectileGeneration != projectiles.feedbackGeneration())
    state.consumedProjectile = 0;
  state.projectileGeneration = projectiles.feedbackGeneration();
  state.previousWorld = &world;
  state.previousStep = step;
  state.stats.activeVoices = 0;
  for (auto &voice : state.voices) {
    voice.priority *= std::exp(-dt * 4);
    if (voice.sound.getStatus() == sf::Sound::Playing)
      ++state.stats.activeVoices;
  }
  for (float &cooldown : state.cooldown)
    cooldown = std::max(0.f, cooldown - dt);
  if (paused || !state.enabled || state.volume == 0 || !state.stats.ready || state.skipPending) {
    state.consumed = serial;
    state.consumedProjectile = projectileSerial;
    state.skipPending = false;
    if (paused || !state.enabled || state.volume == 0)
      state.stop();
    return;
  }
  struct Candidate {
    std::uint64_t serial = 0;
    float energy = 0, priority = 0, pan = 0, attenuation = 0;
    bool projectile = false;
  };
  std::array<Candidate, FamilyCount> candidates{};
  const float listenerX = state.listenerSet ? state.x : world.getWidth() * .5f;
  const float listenerY = state.listenerSet ? state.y : world.getHeight() * .5f;
  const float radius =
      state.listenerSet ? state.radius : std::max(world.getWidth(), world.getHeight()) * .5f;
  auto consider = [&](int family, std::uint64_t eventSerial, float energy, float x, float y,
                      bool projectile = false) {
    const float dx = (x - listenerX) / radius, dy = (y - listenerY) / radius;
    const float distance = dx * dx + dy * dy;
    if (distance > 16 || state.cooldown[family] > 0) {
      ++state.stats.discarded;
      return;
    }
    const float attenuation = 1 / (1 + distance);
    const float priority = std::log1p(energy * 8) * attenuation;
    if (priority > candidates[family].priority)
      candidates[family] = {eventSerial, energy,    priority, std::clamp(dx, -.75f, .75f),
                            attenuation, projectile};
  };
  for (const auto &event : bodies.physicalEvents()) {
    if (event.serial <= state.consumed || event.serial > serial)
      continue;
    consider(familyOf(event), event.serial, event.energy, event.x, event.y);
  }
  for (const auto &event : projectiles.feedbackEvents()) {
    if (event.serial <= state.consumedProjectile || event.serial > projectileSerial)
      continue;
    const bool shot = event.kind == ProjectileSystem::FeedbackEvent::Kind::Shot;
    const int family = shot ? Pistol + std::clamp(static_cast<int>(event.weapon), 0, 2)
                            : materialFamily(event.materialId);
    consider(family, event.serial, event.energy, event.x, event.y, true);
  }
  state.consumed = serial;
  state.consumedProjectile = projectileSerial;
  std::array<int, FamilyCount> order{};
  for (int i = 0; i < FamilyCount; ++i)
    order[i] = i;
  std::sort(order.begin(), order.end(),
            [&](int a, int b) { return candidates[a].priority > candidates[b].priority; });
  int played = 0;
  for (int family : order) {
    const auto &candidate = candidates[family];
    if (!candidate.serial || played >= 3)
      continue;
    auto *selected = &state.voices[0];
    bool free = false;
    for (auto &voice : state.voices) {
      if (voice.sound.getStatus() != sf::Sound::Playing) {
        selected = &voice;
        free = true;
        break;
      }
      if (voice.priority < selected->priority)
        selected = &voice;
    }
    if (!free && candidate.priority <= selected->priority * 1.25f) {
      ++state.stats.discarded;
      continue;
    }
    selected->sound.stop();
    const int variant = static_cast<int>(candidate.serial % 3);
    selected->sound.setBuffer(state.buffers[family][variant]);
    const float gain =
        std::clamp(std::log1p(candidate.energy * 12) * .32f, .08f, 1.f) * candidate.attenuation;
    selected->sound.setVolume(state.volume * .125f * gain);
    selected->sound.setPitch(std::clamp(1.10f - .055f * std::log1p(candidate.energy), .75f, 1.1f));
    selected->sound.setPosition(candidate.pan, 0, -1);
    selected->priority = candidate.priority;
    selected->sound.play();
    state.cooldown[family] = cooldowns[family];
    ++state.stats.submitted;
    ++played;
    if (family >= Pistol)
      ++state.stats.submittedShots;
    else if (candidate.projectile)
      ++state.stats.submittedProjectileImpacts;
  }
  state.stats.activeVoices = 0;
  for (const auto &voice : state.voices)
    if (voice.sound.getStatus() == sf::Sound::Playing)
      ++state.stats.activeVoices;
}

bool PhysicalAudio::verifySynthesis(std::string *report) {
  bool passed = true;
  int largestPeak = 0;
  for (int family = 0; family < FamilyCount; ++family)
    for (int variant = 0; variant < 3; ++variant) {
      const auto samples = synthesize(family, variant);
      int peak = 0;
      for (auto sample : samples)
        peak = std::max(peak, std::abs(static_cast<int>(sample)));
      largestPeak = std::max(largestPeak, peak);
      passed = passed && !samples.empty() && samples.front() == 0 && samples.back() == 0 &&
               peak > 500 && peak <= 16000;
    }
  if (report)
    *report =
        std::to_string(FamilyCount * 3) +
        " original mono buffers, 22050 Hz, zero endpoints, peak=" + std::to_string(largestPeak) +
        ", passed=" + std::to_string(passed);
  return passed;
}
