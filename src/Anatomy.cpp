#include "Anatomy.h"
#include "World.h"
#include "Units.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_set>

namespace {
struct Part {
  int x, y, w, h;
};
constexpr std::array<Part, 13> parts{{{-3, 0, 7, 7},
                                      {-3, 8, 7, 10},
                                      {-3, 19, 7, 4},
                                      {-7, 9, 3, 7},
                                      {-8, 17, 3, 7},
                                      {5, 9, 3, 7},
                                      {6, 17, 3, 7},
                                      {-4, 24, 3, 8},
                                      {-4, 33, 3, 8},
                                      {2, 24, 3, 8},
                                      {2, 33, 3, 8},
                                      {-5, 42, 5, 2},
                                      {2, 42, 5, 2}}};
struct Joint {
  int parent, child, px, py, cx, cy;
  float lower, upper, strength;
};
constexpr std::array<Joint, 12> joints{{{2, 1, 0, 8, 0, 4, -.65f, .65f, 200000},
                                        {2, 3, 0, 17, 0, 20, -.45f, .45f, 300000},
                                        {2, 4, -3, 10, -6, 10, -2.3f, 1.4f, 130000},
                                        {4, 5, -6, 15, -7, 18, -2.5f, .08f, 100000},
                                        {2, 6, 3, 10, 6, 10, -1.4f, 2.3f, 130000},
                                        {6, 7, 6, 15, 7, 18, -.08f, 2.5f, 100000},
                                        {3, 8, -2, 22, -3, 25, -1.8f, .7f, 200000},
                                        {8, 9, -3, 31, -3, 34, -.08f, 2.4f, 160000},
                                        {3, 10, 2, 22, 3, 25, -.7f, 1.8f, 200000},
                                        {10, 11, 3, 31, 3, 34, -2.4f, .08f, 160000},
                                        {9, 12, -3, 40, -3, 42, -.6f, .6f, 130000},
                                        {11, 13, 3, 40, 3, 42, -.6f, .6f, 130000}}};
constexpr int width = 17, height = 44, center = 8;
float density(const MaterialDB &db, int id) {
  return std::max(.05f, db.getMaterial(id).density) * 1000.f;
}
sf::Color skinColor(const Particle &particle, const MaterialDB &db) {
  const auto base = db.getMaterial(particle.matId).baseColor;
  if (particle.tissue == 3 && particle.damage < .6f)
    return sf::Color(50, 66, 68);
  const float damage = std::clamp(particle.damage * .65f, 0.f, .88f);
  return sf::Color(static_cast<sf::Uint8>(base.r * (1 - damage) + 137 * damage),
                   static_cast<sf::Uint8>(base.g * (1 - damage) + 32 * damage),
                   static_cast<sf::Uint8>(base.b * (1 - damage) + 44 * damage));
}
}

Construction::Stamp Anatomy::previewStamp(int scale) {
  Construction::Stamp stamp;
  if (scale < 1 || scale > 3)
    return stamp;
  const auto &db = MaterialDB::getInstance();
  const int flesh = db.getId("Flesh"), bone = db.getId("Bone");
  if (!flesh || !bone)
    return stamp;
  stamp.width = width * scale;
  stamp.height = height * scale;
  for (std::size_t part = 0; part < parts.size(); ++part) {
    const auto &shape = parts[part];
    for (int y = 0; y < shape.h * scale; ++y)
      for (int x = 0; x < shape.w * scale; ++x) {
        const int bx = x / scale, by = y / scale;
        if (part == 0 && ((by == 0 || by == shape.h - 1) && (bx == 0 || bx == shape.w - 1)))
          continue;
        bool skeleton = shape.h >= shape.w ? bx == shape.w / 2 && by > 0 && by < shape.h - 1
                                           : by == shape.h / 2 && bx > 0 && bx < shape.w - 1;
        if (part == 0)
          skeleton = bx >= 2 && bx <= 4 && by >= 2 && by <= 4;
        if (part == 1)
          skeleton = skeleton || (by == 3 && bx >= 1 && bx <= 5) || (by == 6 && bx >= 1 && bx <= 5);
        Construction::Cell cell;
        cell.x = (shape.x + center) * scale + x;
        cell.y = shape.y * scale + y;
        auto &p = cell.particle;
        p.matId = skeleton ? bone : flesh;
        p.assemblyId = 1;
        p.partId = static_cast<std::uint16_t>(part + 1);
        p.tissue = skeleton ? 2 : 1;
        p.lifetime_counter = 0;
        p.color = db.getMaterial(flesh).baseColor;
        if (part == 0 && by == 2 && bx == 5) {
          p.tissue = 3;
          p.color = sf::Color(50, 66, 68);
        }
        cell.temperature = Units::normalizedTemperature(37);
        stamp.cells.push_back(cell);
      }
  }
  return stamp;
}

bool Anatomy::spawn(World &world, int centerX, int topY, int scale) {
  const auto stamp = previewStamp(scale);
  if (stamp.empty())
    return false;
  const int left = centerX - center * scale;
  if (left < 0 || topY < 0 || left + stamp.width > world.width ||
      topY + stamp.height > world.height)
    return false;
  auto state = world.captureSnapshot();
  std::uint32_t assembly = 0;
  for (const auto &p : state.grid)
    assembly = std::max(assembly, p.assemblyId);
  if (assembly == std::numeric_limits<std::uint32_t>::max())
    return false;
  ++assembly;
  for (const auto &cell : stamp.cells)
    if (state.grid[(topY + cell.y) * state.width + left + cell.x].matId)
      return false;
  for (const auto &cell : stamp.cells) {
    const int index = (topY + cell.y) * state.width + left + cell.x;
    state.grid[index] = cell.particle;
    state.grid[index].assemblyId = assembly;
    state.temperature[index] = cell.temperature;
    state.humidity[index] = .5f;
    state.soilWater[index] = 0;
    state.nutrients[index] = 0;
  }
  const auto before = world.captureSnapshot();
  world.restoreSnapshot(state);
  auto view = world.rigidGrid();
  for (const auto &joint : joints) {
    if (!world.rigidBodies.connect(
            view, RigidBodySystem::ConnectionType::Hinge, float(centerX + joint.px * scale),
            float(topY + joint.py * scale), float(centerX + joint.cx * scale),
            float(topY + joint.cy * scale), joint.strength * scale * scale, 3, .8f,
            joint.strength * .08f * scale * scale, true, joint.lower, joint.upper)) {
      world.restoreSnapshot(before);
      return false;
    }
  }
  world.surfaceDirty = true;
  ++world.visualRevision;
  world.structuralActivityTicks = 240;
  auto initialize = [&](Anatomy &anatomy) {
    anatomy.states_.erase(std::remove_if(anatomy.states_.begin(), anatomy.states_.end(),
                                         [&](const State &s) { return s.assemblyId == assembly; }),
                          anatomy.states_.end());
    anatomy.rebuild(world);
    anatomy.updateViews(world);
  };
  initialize(world.anatomy);
  if (this != &world.anatomy)
    initialize(*this);
  return true;
}

void Anatomy::step(World &world, float dt) {
  const auto start = std::chrono::steady_clock::now();
  stats_ = {};
  if (!std::isfinite(dt) || dt <= 0)
    return;
  const auto &db = MaterialDB::getInstance();
  const int flesh = db.getId("Flesh"), bone = db.getId("Bone"), blood = db.getId("Blood"),
            acid = db.getId("Acid");
  if (!flesh || !bone || !blood)
    return;
  auto &temperature = world.usingBufferA ? world.tempA : world.tempB;
  rebuild(world);
  for (const auto &work : world.rigidBodies.humanWork())
    for (auto &state : states_)
      if (state.assemblyId == work.assemblyId) {
        const double workJ = std::max(0., work.positiveWorkJ);
        const double excited = std::min(state.excitationEnergyJ, workJ);
        state.excitationEnergyJ -= excited;
        state.chemicalEnergyJ = std::max(0., state.chemicalEnergyJ - (workJ - excited));
        depositHeat(world, state.assemblyId, std::max(0., work.dissipatedJ));
      }
  for (auto &state : states_)
    state.shock *= std::exp(-dt * 2.5f);
  assemblyKeys_.clear();
  partKeys_.clear();
  for (std::size_t b = 0; b < world.rigidBodies.bodyCount(); ++b) {
    const auto &body = world.rigidBodies.body(b);
    if (body.cells.empty() || !body.cells.front().particle.tissue)
      continue;
    const auto &first = body.cells.front().particle;
    assemblyKeys_.push_back(first.assemblyId);
    partKeys_.push_back((std::uint64_t(first.assemblyId) << 16) | first.partId);
    for (const auto &cell : body.cells) {
      const int index = cell.gridIndex;
      auto &p = world.grid[index];
      if (!p.assemblyId || !p.tissue || (p.matId != flesh && p.matId != bone))
        continue;
      const int x = index % world.width, y = index / world.width;
      const float celsius = Units::celsius(temperature[index]);
      const float oldDamage = p.damage;
      if (celsius > 55)
        p.damage += dt * std::min(5.f, (celsius - 55) * .012f);
      if (celsius < -5)
        p.damage += dt * std::min(1.f, (-5 - celsius) * .003f);
      bool exposed = false;
      int wet = 0;
      float acidContact = 0;
      for (const auto offset : {std::pair<int, int>{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
        const int nx = x + offset.first, ny = y + offset.second;
        if (nx < 0 || ny < 0 || nx >= world.width || ny >= world.height)
          continue;
        const auto &other = world.grid[ny * world.width + nx];
        exposed =
            exposed || !other.matId || other.assemblyId != p.assemblyId || other.partId != p.partId;
        if (other.matId == acid)
          acidContact += std::min(1.f, other.volume);
        wet += other.matId && db.getMaterial(other.matId).state == MatterState::Liquid;
      }
      if (acidContact > 0)
        p.damage += dt * acidContact * (p.matId == bone ? .12f : .7f);
      (void)wet;
      if (p.electricCharge != 0) {
        const double energy = world.electricity.energy(p);
        const double absorbed = energy * (-std::expm1(-double(dt) * .12));
        const double mass = density(db, p.matId) * p.volume * Units::CellMeters * Units::CellMeters;
        const double capacity = mass * std::max(.05f, db.getMaterial(p.matId).heatCapacity) * 1000;
        const double accepted = std::min(absorbed, std::max(0., 1200. - celsius) * capacity);
        if (accepted > 0 && energy > 0) {
          p.electricCharge *= static_cast<float>(std::sqrt(std::max(0., 1 - accepted / energy)));
          double twitch = 0;
          for (auto &state : states_)
            if (state.assemblyId == p.assemblyId) {
              twitch = accepted * .15;
              state.excitationEnergyJ += twitch;
              state.shock = std::min(
                  1.f, state.shock + static_cast<float>(accepted / std::max(.001, mass * .08)));
            }
          temperature[index] =
              Units::normalizedTemperature(celsius + (accepted - twitch) / capacity);
          p.damage +=
              static_cast<float>(accepted / std::max(.01, mass * (p.matId == bone ? 160. : 12.)));
        }
      }
      p.damage = std::clamp(p.damage, 0.f, 8.f);
      if (p.damage > .12f)
        ++stats_.woundedCells;
      if (p.matId == flesh) {
        if (p.damage >= 1.7f || (exposed && p.damage >= .45f)) {
          p.lifetime_counter = std::max(0.f, p.lifetime_counter) +
                               dt * (p.damage >= 1.7f ? 90.f : std::min(3.f, p.damage));
          if (p.lifetime_counter >= 1) {
            const float volume = p.volume * density(db, flesh) / density(db, blood);
            if (volume <= 1) {
              const double enthalpy =
                  Units::celsius(temperature[index]) * db.getMaterial(flesh).heatCapacity;
              p.matId = blood;
              p.volume = volume;
              p.color = db.getMaterial(blood).baseColor;
              p.assemblyId = 0;
              p.partId = 0;
              p.tissue = 0;
              p.damage = 0;
              p.lifetime_counter = -1;
              temperature[index] = Units::normalizedTemperature(
                  enthalpy / std::max(.05f, db.getMaterial(blood).heatCapacity));
              stats_.bloodVolume += volume;
              world.rigidBodies.invalidate(index);
              world.wakeAt(x, y);
              world.surfaceDirty = true;
              continue;
            }
          }
        }
        auto next = skinColor(p, db);
        const float chill = std::clamp((12.f - celsius) / 25.f, 0.f, 1.f) * .7f;
        if (chill > 0)
          next = sf::Color(static_cast<sf::Uint8>(next.r * (1 - chill) + 144 * chill),
                           static_cast<sf::Uint8>(next.g * (1 - chill) + 196 * chill),
                           static_cast<sf::Uint8>(next.b * (1 - chill) + 230 * chill));
        if (p.tissue == 3 && p.damage < .6f)
          for (const auto &state : states_)
            if (state.assemblyId == p.assemblyId &&
                std::fmod(state.elapsedSeconds + state.assemblyId * .7f, 4.5f) < .12f)
              next = db.getMaterial(flesh).baseColor;
        if (next.r != p.color.r || next.g != p.color.g || next.b != p.color.b ||
            next.a != p.color.a) {
          p.color = next;
          ++world.visualRevision;
          world.surfaceDirty = true;
        }
      } else {
        const auto next =
            exposed ? db.getMaterial(bone).baseColor : db.getMaterial(flesh).baseColor;
        if (next.r != p.color.r || next.g != p.color.g || next.b != p.color.b ||
            next.a != p.color.a) {
          p.color = next;
          ++world.visualRevision;
          world.surfaceDirty = true;
        }
      }
      if (p.damage != oldDamage)
        world.wakeAt(x, y);
    }
  }
  rebuild(world);
  for (auto &state : states_) {
    const auto frame = std::find_if(frames_.begin(), frames_.end(),
                                    [&](const Frame &f) { return f.id == state.assemblyId; });
    if (frame == frames_.end())
      continue;
    const float lost = std::max(0.f, state.remainingFleshVolume - frame->connectedFlesh);
    if (state.initialFleshVolume > 0)
      state.blood = std::max(0.f, state.blood - lost / state.initialFleshVolume);
    state.remainingFleshVolume = frame->connectedFlesh;
    float pain = 0, cold = 0, total = 0;
    for (int part = 0; part < 13; ++part)
      if (frame->volume[part] > 0) {
        const float damage = frame->damage[part] / frame->volume[part];
        pain = std::max(pain, std::clamp(damage * .75f, 0.f, 1.f));
        cold +=
            std::clamp((12.f - frame->temperature[part] / frame->volume[part]) / 25.f, 0.f, 1.f) *
            frame->volume[part];
        total += frame->volume[part];
      }
    pain = std::max(pain, std::min(1.f, lost / std::max(.01f, state.initialFleshVolume) * 8.f));
    state.pain = std::max(state.pain * std::exp(-dt * .35f), pain);
    const float coldTarget = total > 0 ? cold / total : 0;
    state.cold +=
        (coldTarget - state.cold) * (-std::expm1(-dt * (coldTarget > state.cold ? 2.f : .4f)));
    state.oxygen = std::clamp(state.oxygen + dt * (frame->breathing ? .1f : -.12f), 0.f, 1.f);
    state.elapsedSeconds += dt;

    const double heat = state.excitationEnergyJ * (-std::expm1(-double(dt) * 2));
    state.excitationEnergyJ -= heat;
    depositHeat(world, state.assemblyId, heat);
  }
  updateViews(world);
  std::sort(assemblyKeys_.begin(), assemblyKeys_.end());
  std::sort(partKeys_.begin(), partKeys_.end());
  stats_.humans = static_cast<std::size_t>(std::unique(assemblyKeys_.begin(), assemblyKeys_.end()) -
                                           assemblyKeys_.begin());
  stats_.parts =
      static_cast<std::size_t>(std::unique(partKeys_.begin(), partKeys_.end()) - partKeys_.begin());
  stats_.stepMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

const char *Anatomy::partName(int id) {
  static constexpr const char *names[] = {"CabeÃ§a",
                                          "TÃ³rax",
                                          "Pelve",
                                          "BraÃ§o esquerdo",
                                          "AntebraÃ§o esquerdo",
                                          "BraÃ§o direito",
                                          "AntebraÃ§o direito",
                                          "Coxa esquerda",
                                          "Perna esquerda",
                                          "Coxa direita",
                                          "Perna direita",
                                          "PÃ© esquerdo",
                                          "PÃ© direito"};
  return id >= 1 && id <= 13 ? names[id - 1] : "RegiÃ£o";
}

const Anatomy::View *Anatomy::view(std::uint32_t id) const {
  for (const auto &item : views_)
    if (item.state.assemblyId == id)
      return &item;
  return nullptr;
}

bool Anatomy::restore(const std::vector<State> &states) {
  std::unordered_set<std::uint32_t> ids;
  if (states.size() > 4096)
    return false;
  for (const auto &s : states) {
    if (!s.assemblyId || !ids.insert(s.assemblyId).second)
      return false;
    for (float value : {s.blood, s.pain, s.oxygen, s.shock, s.cold})
      if (!std::isfinite(value) || value < 0 || value > 1)
        return false;
    for (double energy : {s.chemicalEnergyJ, s.excitationEnergyJ})
      if (!std::isfinite(energy) || energy < 0 || energy > 1e12)
        return false;
    for (float value : {s.initialFleshVolume, s.remainingFleshVolume, s.elapsedSeconds})
      if (!std::isfinite(value) || value < 0 || value > 1e9)
        return false;
    for (float value : s.initialPartVolume)
      if (!std::isfinite(value) || value < 0 || value > 1e8)
        return false;
    double initialVolume = 0;
    for (float value : s.initialPartVolume)
      initialVolume += value;
    if (s.initialFleshVolume > initialVolume + .01 ||
        s.remainingFleshVolume > s.initialFleshVolume + .01)
      return false;
  }
  states_ = states;
  views_.clear();
  return true;
}

void Anatomy::depositHeat(World &world, std::uint32_t assemblyId, double joules) {
  if (!(joules > 0))
    return;
  const auto &db = MaterialDB::getInstance();
  auto &temperature = world.usingBufferA ? world.tempA : world.tempB;
  double capacity = 0;
  for (std::size_t bi = 0; bi < world.rigidBodies.bodyCount(); ++bi)
    for (const auto &cell : world.rigidBodies.body(bi).cells) {
      const auto &p = world.grid[cell.gridIndex];
      if (p.assemblyId == assemblyId && p.tissue &&
          Units::celsius(temperature[cell.gridIndex]) < 1200)
        capacity += density(db, p.matId) * p.volume * Units::CellMeters * Units::CellMeters *
                    std::max(.05f, db.getMaterial(p.matId).heatCapacity) * 1000;
    }
  double deposited = 0;
  if (capacity > 0)
    for (std::size_t bi = 0; bi < world.rigidBodies.bodyCount(); ++bi)
      for (const auto &cell : world.rigidBodies.body(bi).cells) {
        const auto &p = world.grid[cell.gridIndex];
        if (p.assemblyId != assemblyId || !p.tissue)
          continue;
        const double before = Units::celsius(temperature[cell.gridIndex]);
        const double localCapacity = density(db, p.matId) * p.volume * Units::CellMeters *
                                     Units::CellMeters *
                                     std::max(.05f, db.getMaterial(p.matId).heatCapacity) * 1000;
        const double accepted = std::min(std::max(0., 1200. - before) * localCapacity,
                                         joules * localCapacity / capacity);
        temperature[cell.gridIndex] =
            Units::normalizedTemperature(before + accepted / localCapacity);
        deposited += accepted;
      }
  stats_.muscleHeatJ += deposited;
  stats_.environmentEnergyJ += std::max(0., joules - deposited);
}

void Anatomy::rebuild(World &world) {
  frames_.clear();
  bodies_.clear();
  const auto &db = MaterialDB::getInstance();
  const int flesh = db.getId("Flesh"), bone = db.getId("Bone");
  const auto &temperature = world.usingBufferA ? world.tempA : world.tempB;
  for (std::size_t bi = 0; bi < world.rigidBodies.bodyCount(); ++bi) {
    const auto &body = world.rigidBodies.body(bi);
    if (body.cells.empty() || !body.cells.front().particle.tissue)
      continue;
    BodySample sample;
    sample.bodyId = body.id;
    for (const auto &cell : body.cells) {
      const auto &p = world.grid[cell.gridIndex];
      if (!p.assemblyId || p.partId < 1 || p.partId > 13 || !p.tissue ||
          (p.matId != flesh && p.matId != bone))
        continue;
      sample.assemblyId = p.assemblyId;
      sample.partId = p.partId;
      sample.volume += p.volume;
      if (p.matId == flesh)
        sample.flesh += p.volume;
      auto frame = std::find_if(frames_.begin(), frames_.end(),
                                [&](const Frame &f) { return f.id == p.assemblyId; });
      if (frame == frames_.end()) {
        frames_.push_back({});
        frames_.back().id = p.assemblyId;
        frame = frames_.end() - 1;
      }
      const auto part = p.partId - 1;
      frame->volume[part] += p.volume;
      frame->damage[part] += p.damage * p.volume;
      frame->temperature[part] += Units::celsius(temperature[cell.gridIndex]) * p.volume;
      frame->px[part] += (cell.gridIndex % world.width + p.subcellX) * p.volume;
      frame->py[part] += (cell.gridIndex / world.width + p.subcellY) * p.volume;
      if (p.matId == flesh)
        frame->flesh += p.volume;
    }
    if (sample.volume > 0)
      bodies_.push_back(sample);
  }
  for (auto &frame : frames_) {
    BodySample *root = nullptr;
    for (auto &body : bodies_)
      if (body.assemblyId == frame.id && body.partId == 2 && (!root || body.volume > root->volume))
        root = &body;
    if (root)
      root->connected = true;
    bool changed = true;
    while (changed) {
      changed = false;
      for (const auto &link : world.rigidBodies.connections()) {
        BodySample *a = nullptr, *b = nullptr;
        for (auto &body : bodies_)
          if (body.assemblyId == frame.id) {
            if (body.bodyId == link.bodyA)
              a = &body;
            if (body.bodyId == link.bodyB)
              b = &body;
          }
        if (a && b && a->connected != b->connected) {
          a->connected = b->connected = true;
          changed = true;
        }
      }
    }
    for (const auto &body : bodies_)
      if (body.assemblyId == frame.id && body.connected) {
        frame.connectedVolume[body.partId - 1] += body.volume;
        frame.connectedFlesh += body.flesh;
      }
    frame.breathing = false;
    for (std::size_t bi = 0; bi < world.rigidBodies.bodyCount(); ++bi) {
      const auto &head = world.rigidBodies.body(bi);
      if (head.cells.empty() || head.cells.front().particle.assemblyId != frame.id ||
          head.cells.front().particle.partId != 1)
        continue;
      const auto found = std::find_if(bodies_.begin(), bodies_.end(), [&](const BodySample &b) {
        return b.bodyId == head.id && b.connected;
      });
      if (found == bodies_.end())
        continue;
      float extent = 0;
      for (const auto &cell : head.cells)
        extent = std::max(extent, cell.localX);
      const int x = static_cast<int>(std::round(head.x + std::cos(head.angle) * (extent + 1.15f)));
      const int y = static_cast<int>(std::round(head.y + std::sin(head.angle) * (extent + 1.15f)));
      if (!world.inBounds(x, y))
        continue;
      const auto &p = world.grid[y * world.width + x];
      const auto &material = db.getMaterial(p.matId);
      frame.breathing = !p.matId || (material.state == MatterState::Liquid && p.volume < .2f) ||
                        (material.state == MatterState::Gas && material.name != "Smoke" &&
                         material.name != "ToxicGas" && material.name != "CarbonDioxide");
      break;
    }
    auto state = std::find_if(states_.begin(), states_.end(),
                              [&](const State &item) { return item.assemblyId == frame.id; });
    if (state == states_.end()) {
      State initial;
      initial.assemblyId = frame.id;
      initial.initialFleshVolume = frame.flesh;
      initial.remainingFleshVolume = frame.connectedFlesh;
      initial.initialPartVolume = frame.volume;
      float volume = 0;
      for (float v : frame.volume)
        volume += v;
      initial.chemicalEnergyJ = volume * Units::CellMeters * Units::CellMeters * 1050. * 8000.;
      if (frame.flesh <= 0)
        initial.blood = 0;
      states_.push_back(initial);
    }
  }
  states_.erase(std::remove_if(states_.begin(), states_.end(),
                               [&](const State &s) {
                                 return std::none_of(
                                     frames_.begin(), frames_.end(),
                                     [&](const Frame &f) { return f.id == s.assemblyId; });
                               }),
                states_.end());
  std::sort(states_.begin(), states_.end(),
            [](const State &a, const State &b) { return a.assemblyId < b.assemblyId; });
}

void Anatomy::updateViews(World &world) {
  views_.clear();
  for (const auto &state : states_) {
    const auto frame = std::find_if(frames_.begin(), frames_.end(),
                                    [&](const Frame &f) { return f.id == state.assemblyId; });
    if (frame == frames_.end())
      continue;
    View item;
    item.state = state;
    for (int part = 0; part < 13; ++part) {
      auto &target = item.parts[part];
      target.partId = static_cast<std::uint16_t>(part + 1);
      const float volume = frame->volume[part];
      target.present = volume > 0;
      target.connected = frame->connectedVolume[part] > 0;
      if (volume > 0) {
        target.temperatureC = frame->temperature[part] / volume;
        target.x = frame->px[part] / volume;
        target.y = frame->py[part] / volume;
      }
      const float integrity =
          state.initialPartVolume[part] > 0
              ? std::min(1.f, frame->connectedVolume[part] / state.initialPartVolume[part])
              : 0;
      const float damage = volume > 0 ? frame->damage[part] / volume : 1;
      target.health = integrity * std::clamp(1 - damage * .9f, 0.f, 1.f);
      target.strength = target.health * (1 - .8f * state.cold);
      if (integrity < .85f)
        target.flags |= HumanFlags::Missing;
      if (damage >= .45f && frame->connectedVolume[part] > 0)
        target.flags |= HumanFlags::Bleeding;
      if (target.temperatureC > 60)
        target.flags |= HumanFlags::Burning;
      if (target.temperatureC < 0)
        target.flags |= HumanFlags::Frozen;
      item.flags |= target.flags;
    }
    item.x = item.parts[1].x;
    item.y = item.parts[1].y;
    item.vitality = std::clamp((state.blood - .15f) / .65f, 0.f, 1.f) *
                    std::clamp((state.oxygen - .08f) / .5f, 0.f, 1.f) * (1 - .7f * state.pain) *
                    (1 - .85f * state.shock) * item.parts[0].health * item.parts[1].health;
    if (state.chemicalEnergyJ + state.excitationEnergyJ <= 1e-8)
      item.vitality = 0;
    if (!frame->breathing)
      item.flags |= HumanFlags::Submerged;
    if (state.shock > .08f)
      item.flags |= HumanFlags::Shock;
    if (state.cold > .3f)
      item.flags |= HumanFlags::Frozen;
    if (item.vitality < .08f)
      item.flags |= HumanFlags::Unconscious;
    for (const auto &work : world.rigidBodies.humanWork())
      if (work.assemblyId == state.assemblyId) {
        item.supported = work.supported;
        item.balance = work.balance;
      }
    if (!item.supported)
      item.flags |= HumanFlags::Unsupported;
    views_.push_back(item);
  }
}

void Anatomy::refresh(World &world) {
  rebuild(world);
  updateViews(world);
}

void Anatomy::beforePhysics(World &world, float dt) {
  if (!std::isfinite(dt) || dt <= 0)
    return;
  refresh(world);
  controls_.clear();
  for (const auto &item : views_) {
    RigidBodySystem::HumanControl control;
    control.assemblyId = item.state.assemblyId;
    control.vitality = item.vitality;
    control.shock = item.state.shock;
    control.cold = item.state.cold;
    control.energyJ = item.state.chemicalEnergyJ + item.state.excitationEnergyJ;
    control.phase = item.state.elapsedSeconds;
    for (int part = 0; part < 13; ++part)
      control.strength[part] = item.parts[part].strength;
    controls_.push_back(control);
  }
  world.rigidBodies.setHumanControls(controls_);
}

int Anatomy::heal(World &world, int x, int y, float radius) {
  if (!world.inBounds(x, y) || !std::isfinite(radius) || radius < 0)
    return 0;
  rebuild(world);
  std::vector<std::uint32_t> selected;
  for (std::size_t bi = 0; bi < world.rigidBodies.bodyCount(); ++bi) {
    const auto &body = world.rigidBodies.body(bi);
    for (const auto &cell : body.cells) {
      const auto &p = world.grid[cell.gridIndex];
      if (!p.assemblyId || !p.tissue)
        continue;
      const int cx = cell.gridIndex % world.width, cy = cell.gridIndex / world.width;
      if (std::hypot(float(cx - x), float(cy - y)) <= radius &&
          std::find(selected.begin(), selected.end(), p.assemblyId) == selected.end())
        selected.push_back(p.assemblyId);
    }
  }
  const auto &db = MaterialDB::getInstance();
  for (std::size_t bi = 0; bi < world.rigidBodies.bodyCount(); ++bi) {
    const auto &body = world.rigidBodies.body(bi);
    for (const auto &cell : body.cells) {
      auto &p = world.grid[cell.gridIndex];
      if (!p.tissue || std::find(selected.begin(), selected.end(), p.assemblyId) == selected.end())
        continue;
      const int cx = cell.gridIndex % world.width, cy = cell.gridIndex / world.width;
      const double mass = density(db, p.matId) * p.volume * Units::CellMeters * Units::CellMeters;
      const double capacity = mass * std::max(.05f, db.getMaterial(p.matId).heatCapacity) * 1000;
      stats_.externalEnergyJ += capacity * (37. - Units::celsius(world.getTemperature(cx, cy))) -
                                world.electricity.discharge(p);
      p.damage = 0;
      p.lifetime_counter = 0;
      world.tempA[cell.gridIndex] = world.tempB[cell.gridIndex] = Units::normalizedTemperature(37);
      world.wakeAt(cx, cy);
    }
  }
  rebuild(world);
  for (auto &state : states_)
    if (std::find(selected.begin(), selected.end(), state.assemblyId) != selected.end()) {
      const auto frame = std::find_if(frames_.begin(), frames_.end(),
                                      [&](const Frame &f) { return f.id == state.assemblyId; });
      if (frame == frames_.end())
        continue;
      float volume = 0;
      for (float v : frame->volume)
        volume += v;
      const double energy = volume * Units::CellMeters * Units::CellMeters * 1050. * 8000.;
      stats_.externalEnergyJ += energy - state.chemicalEnergyJ - state.excitationEnergyJ;
      state.chemicalEnergyJ = energy;
      state.excitationEnergyJ = 0;
      state.blood = frame->connectedFlesh > 0 ? 1.f : 0.f;
      state.pain = state.shock = state.cold = 0;
      state.oxygen = 1;
      state.remainingFleshVolume = frame->connectedFlesh;
    }
  updateViews(world);
  world.surfaceDirty = true;
  ++world.visualRevision;
  return static_cast<int>(selected.size());
}
