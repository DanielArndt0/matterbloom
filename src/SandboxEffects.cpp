#include "SandboxEffects.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <chrono>
#include <array>

namespace {
std::uint32_t hash(std::uint32_t value) {
  value ^= value >> 16;
  value *= 0x7feb352du;
  value ^= value >> 15;
  value *= 0x846ca68bu;
  return value ^ (value >> 16);
}
float unitHash(std::uint32_t value) { return (hash(value) & 65535) / 65535.f; }
sf::Color alpha(sf::Color color, float value) {
  color.a = static_cast<sf::Uint8>(std::clamp(value, 0.f, 255.f));
  return color;
}
}

void SandboxEffects::pixelTo(std::vector<sf::Vertex> &vertices, float x, float y, float size,
                             sf::Color color) {
  x = std::floor(x);
  y = std::floor(y);
  size = std::max(1.f, std::floor(size));
  vertices.emplace_back(sf::Vector2f(x, y), color);
  vertices.emplace_back(sf::Vector2f(x + size, y), color);
  vertices.emplace_back(sf::Vector2f(x + size, y + size), color);
  vertices.emplace_back(sf::Vector2f(x, y + size), color);
}

void SandboxEffects::pixel(float x, float y, float size, sf::Color color) {
  pixelTo(vertices_, x, y, size, color);
}

void SandboxEffects::line(sf::Vector2f a, sf::Vector2f b, float size, sf::Color color,
                          int maxSteps) {
  const float distance = std::max(std::abs(b.x - a.x), std::abs(b.y - a.y));
  const int steps =
      std::clamp(static_cast<int>(std::ceil(distance / std::max(1.f, size))), 1, maxSteps);
  for (int i = 0; i <= steps; ++i) {
    const float t = static_cast<float>(i) / steps;
    pixel(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, size, color);
  }
}

void SandboxEffects::draw(sf::RenderWindow &target, const std::vector<Particle> &grid, int width,
                          int height, const WindField &wind, const Electricity &electricity,
                          sf::Vector2f origin, float scale, float time, float intensity,
                          bool inspectWind,
                          const std::vector<RigidBodySystem::ConnectionView> *connections,
                          const ProjectileSystem *projectiles) {
  const auto begin = std::chrono::steady_clock::now();
  vertices_.clear();
  glowVertices_.clear();
  electricVertices_.clear();
  stats_ = {};
  if (width <= 0 || height <= 0 || scale <= 0 || !std::isfinite(scale) ||
      grid.size() != static_cast<std::size_t>(width) * height)
    return;
  intensity = std::clamp(intensity, 0.f, 2.f);
  if (intensity == 0)
    return;
  if (vertices_.capacity() < 32768)
    vertices_.reserve(32768);
  if (glowVertices_.capacity() < 32768)
    glowVertices_.reserve(32768);
  if (electricVertices_.capacity() < 16384)
    electricVertices_.reserve(16384);
  const sf::Vector2u display = target.getSize();
  const int minX = std::clamp(static_cast<int>(std::floor(-origin.x / scale)), 0, width);
  const int minY = std::clamp(static_cast<int>(std::floor(-origin.y / scale)), 0, height);
  const int maxX =
      std::clamp(static_cast<int>(std::ceil((display.x - origin.x) / scale)), 0, width);
  const int maxY =
      std::clamp(static_cast<int>(std::ceil((display.y - origin.y) / scale)), 0, height);
  if (maxX <= minX || maxY <= minY)
    return;
  const float pixelSize = std::max(1.f, std::floor(scale));
  const auto screen = [&](float x, float y) {
    return sf::Vector2f(origin.x + x * scale, origin.y + y * scale);
  };
  const auto freeCell = [&](int x, int y) {
    return x >= 0 && x < width && y >= 0 && y < height && grid[y * width + x].matId == 0;
  };
  const int visibleArea = (maxX - minX) * (maxY - minY);
  const int stride = std::max(
      8, static_cast<int>(std::ceil(std::sqrt(visibleArea / (inspectWind ? 240.f : 340.f)))));
  for (int y = (minY / stride) * stride; y < maxY; y += stride) {
    for (int x = (minX / stride) * stride; x < maxX; x += stride) {
      const auto seed = static_cast<std::uint32_t>(x + y * width);
      float px = x + unitHash(seed) * stride, py = y + unitHash(seed + 891) * stride;
      const auto velocity = wind.sample(px, py);
      const float speed = std::hypot(velocity.x, velocity.y);
      if (!std::isfinite(speed) || speed < .08f)
        continue;
      const float dx = velocity.x / speed, dy = velocity.y / speed;
      if (!inspectWind) {
        const float phase =
            std::fmod(time * std::min(speed, 25.f) * 1.5f + unitHash(seed + 317) * stride,
                      static_cast<float>(stride));
        px += dx * phase;
        py += dy * phase;
      }
      const float length =
          inspectWind ? std::clamp(speed * .65f, 3.f, 14.f) : std::clamp(speed * .22f, 1.5f, 5.f);
      const auto color =
          alpha(sf::Color(168, 214, 224),
                intensity * (inspectWind ? 145.f : std::clamp(13.f + speed * 1.4f, 13.f, 48.f)));
      bool painted = false;
      for (int i = 0; i <= static_cast<int>(std::ceil(length)); ++i) {
        const float cx = px + dx * i, cy = py + dy * i;
        if (!freeCell(static_cast<int>(cx), static_cast<int>(cy)))
          break;
        const auto p = screen(cx, cy);
        pixel(p.x, p.y, pixelSize, color);
        painted = true;
      }
      if (painted) {
        ++stats_.windStrokes;
        if (inspectWind) {
          const auto end = screen(px + dx * length, py + dy * length);
          for (int sign : {-1, 1}) {
            const auto tip = screen(px + dx * (length - 2) + sign * dy * 2,
                                    py + dy * (length - 2) - sign * dx * 2);
            line(end, tip, pixelSize, color, 12);
          }
        }
      }
    }
  }
  const float corePixel = std::max(1.f, std::floor(scale * .3f));
  auto electricLine = [&](sf::Vector2f a, sf::Vector2f b, float brightness, bool discharge) {
    const float distance = std::max(std::abs(b.x - a.x), std::abs(b.y - a.y));
    const int steps = std::clamp(int(std::ceil(distance * scale / corePixel)), 1, 96);
    for (int i = 0; i <= steps; ++i) {
      const float t = float(i) / steps, cx = a.x + (b.x - a.x) * t, cy = a.y + (b.y - a.y) * t;
      if (!freeCell(int(std::floor(cx)), int(std::floor(cy))))
        return false;
      const auto p = screen(cx, cy);
      const sf::Color blue = alpha(sf::Color(64, 139, 255), brightness * (discharge ? 32.f : 18.f));
      const sf::Color cyan = alpha(sf::Color(125, 211, 255), brightness * 70.f);
      pixelTo(glowVertices_, p.x - corePixel * 3, p.y - corePixel * 3, corePixel * 7, blue);
      pixelTo(glowVertices_, p.x - corePixel, p.y - corePixel, corePixel * 3, cyan);
      pixelTo(electricVertices_, p.x, p.y, corePixel,
              alpha(sf::Color(237, 250, 255), brightness * 245.f));
    }
    return true;
  };
  auto arc = [&](float x, float y, float dx, float dy, float reach, std::uint32_t seed,
                 float brightness, bool discharge) {
    std::array<sf::Vector2f, 11> points{};
    points[0] = {x, y};
    int count = 1;
    for (int i = 1; i <= 10; ++i) {
      const float t = i * .1f;
      const float bend =
          (unitHash(seed + i * 127) - .5f) * reach * .38f * std::sin(t * 3.14159265f);
      sf::Vector2f next(x + dx * reach * t - dy * bend, y + dy * reach * t + dx * bend);
      if (!electricLine(points[count - 1], next, brightness, discharge))
        break;
      points[count++] = next;
    }
    for (int branch = 0; branch < 2 && count > 4; ++branch) {
      const int index = 2 + int(hash(seed + 31 * branch) % (count - 3));
      const float sign = branch ? -1.f : 1.f;
      const float bx = dx * .6f - dy * sign * .8f, by = dy * .6f + dx * sign * .8f;
      auto previous = points[index];
      for (int i = 1; i <= 3; ++i) {
        const float t = i / 3.f,
                    jitter = (unitHash(seed + 349 + branch * 17 + i) - .5f) * reach * .18f;
        const auto p = points[index];
        const sf::Vector2f next(p.x + bx * reach * .45f * t - by * jitter,
                                p.y + by * reach * .45f * t + bx * jitter);
        if (!electricLine(previous, next, brightness * .66f, discharge))
          break;
        previous = next;
      }
      ++stats_.electricBranches;
    }
  };
  const auto &charged = electricity.activeCells();
  const std::size_t sampleStride = std::max<std::size_t>(1, (charged.size() + 4095) / 4096);
  const auto phase = static_cast<std::uint32_t>(std::max(0.f, std::floor(time * 12.f)));
  for (std::size_t cursor = 0; cursor < charged.size() && stats_.electricStrokes < 64;
       cursor += sampleStride) {
    const int index = charged[cursor];
    if (index < 0 || static_cast<std::size_t>(index) >= grid.size())
      continue;
    const int x = index % width, y = index / width;
    if (x < minX || x >= maxX || y < minY || y >= maxY || grid[index].matId == 0)
      continue;
    const double volts = electricity.potential(grid[index]);
    if (!std::isfinite(volts) || std::abs(volts) < 8)
      continue;
    const auto seed = hash(static_cast<std::uint32_t>(index));
    const float power =
        std::clamp(static_cast<float>(std::sqrt(std::abs(volts) / 1200.)), .08f, 1.5f);
    int nx = 0, ny = 0;
    const int start = static_cast<int>((seed >> 8) % 4);
    for (int edge = 0; edge < 4; ++edge) {
      const int direction = (edge + start) % 4;
      const int ex = direction == 0   ? 1
                     : direction == 1 ? -1
                                      : 0,
                ey = direction == 2   ? 1
                     : direction == 3 ? -1
                                      : 0;
      if (freeCell(x + ex, y + ey)) {
        nx = ex;
        ny = ey;
        break;
      }
    }
    if (nx == 0 && ny == 0)
      continue;

    if (unitHash(seed + phase * 821) > .12f + .15f * power)
      continue;
    const auto animated = seed + phase * 199;
    const float angle = (unitHash(animated + 357) - .5f) * 1.1f, c = std::cos(angle),
                s = std::sin(angle);
    const float dx = nx * c - ny * s, dy = nx * s + ny * c;
    const float reach =
        std::clamp((2.f + 8.f * power) * (.65f + .35f * unitHash(animated + 88)), 2.f, 18.f);
    const float brightness = intensity * std::clamp(.4f + power * .55f, .25f, 1.f);
    arc(x + .5f + nx * .7f, y + .5f + ny * .7f, dx, dy, reach, animated, brightness, false);
    ++stats_.electricStrokes;
  }
  int dischargeArcs = 0;
  for (const auto &event : electricity.dischargeEvents()) {
    const float age = time - event.time;
    if (age < 0 || age > .18f || event.x < minX || event.x >= maxX || event.y < minY ||
        event.y >= maxY || dischargeArcs >= 24)
      continue;
    const float brightness = (1 - age / .18f) * intensity;
    const float reach = std::clamp(float(std::sqrt(event.energy) * 1.5), 2.f, 16.f) * (1 + age * 4);
    const auto seed = hash(static_cast<std::uint32_t>(event.x + event.y * width) + phase * 17);
    for (int ray = 0; ray < 4; ++ray) {
      const float angle = ray * 1.5707963f + unitHash(seed + ray) * .7f;
      const float dx = std::cos(angle), dy = std::sin(angle);
      arc(event.x + .5f + dx, event.y + .5f + dy, dx, dy, reach, seed + ray, brightness, true);
    }
    ++dischargeArcs;
  }
  if (projectiles)
    for (const auto &event : projectiles->feedbackEvents()) {
      if (!event.serial || event.serial > projectiles->feedbackSerial())
        continue;
      const float age = time - event.time;
      const bool shot = event.kind == ProjectileSystem::FeedbackEvent::Kind::Shot;
      const float duration = shot ? .065f : .10f;
      if (age < 0 || age > duration || event.x < minX - 5 || event.x > maxX + 5 ||
          event.y < minY - 5 || event.y > maxY + 5)
        continue;
      const float fade = (1 - age / duration) * intensity;
      const auto seed = hash(static_cast<std::uint32_t>(event.serial));
      const float length = shot ? (event.weapon == ProjectileSystem::Weapon::Shotgun ? 5.f
                                   : event.weapon == ProjectileSystem::Weapon::Rifle ? 4.f
                                                                                     : 3.f)
                                : std::clamp(std::sqrt(event.energy) * .12f, 1.f, 3.f);
      const auto center = screen(event.x, event.y);
      if (shot) {
        const float width = event.weapon == ProjectileSystem::Weapon::Shotgun ? 2.f : 1.f;
        for (int i = 0; i <= static_cast<int>(length); ++i) {
          const float spread = (i % 2 ? .65f : .25f) * width;
          for (int side = -1; side <= 1; ++side) {
            const auto point = screen(event.x + event.dx * i - event.dy * spread * side,
                                      event.y + event.dy * i + event.dx * spread * side);
            pixelTo(electricVertices_, point.x, point.y, pixelSize,
                    alpha(i < 2 ? sf::Color(255, 252, 218) : sf::Color(255, 182, 80),
                          fade * (220 - i * 20)));
          }
        }
        pixelTo(glowVertices_, center.x - 3 * pixelSize, center.y - 3 * pixelSize, 7 * pixelSize,
                alpha(sf::Color(255, 161, 58), fade * 24));
        ++stats_.muzzleFlashes;
      } else {
        const auto &material = MaterialDB::getInstance().getMaterial(event.materialId);
        const sf::Color tint = material.name == "Metal" ? sf::Color(255, 218, 152)
                               : material.name == "Flesh" || material.name == "Blood"
                                   ? sf::Color(171, 42, 57)
                               : material.name == "Glass" ? sf::Color(182, 222, 240)
                                                          : material.baseColor;
        for (int ray = 0; ray < 3; ++ray) {
          const float angle = unitHash(seed + ray * 113) * 6.2831853f;
          const float dx = std::cos(angle), dy = std::sin(angle);
          const auto point = screen(event.x + dx * length * (.3f + age * 8),
                                    event.y + dy * length * (.3f + age * 8));
          pixelTo(electricVertices_, point.x, point.y, pixelSize, alpha(tint, fade * 180));
        }
        ++stats_.projectileImpacts;
      }
    }
  if (connections) {
    for (const auto &view : *connections) {
      if (stats_.connectionSegments >= 4096)
        break;
      if (!inspectWind) {
        bool anatomical = false;
        for (const auto anchor : {sf::Vector2f(view.ax, view.ay), sf::Vector2f(view.bx, view.by)})
          for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
              const int x = static_cast<int>(std::round(anchor.x)) + dx,
                        y = static_cast<int>(std::round(anchor.y)) + dy;
              if (x >= 0 && y >= 0 && x < width && y < height && grid[y * width + x].tissue)
                anatomical = true;
            }
        if (anatomical)
          continue;
      }
      if (std::max(view.ax, view.bx) < minX || std::min(view.ax, view.bx) > maxX ||
          std::max(view.ay, view.by) < minY || std::min(view.ay, view.by) > maxY)
        continue;
      const float stress =
          std::clamp(std::abs(view.force) / std::max(1.f, view.state.maxForce), 0.f, 1.f);
      const sf::Color color = alpha(sf::Color(static_cast<sf::Uint8>(139 + 116 * stress),
                                              static_cast<sf::Uint8>(211 - 113 * stress),
                                              static_cast<sf::Uint8>(193 - 84 * stress)),
                                    220 * intensity);
      const auto a = screen(view.ax, view.ay), b = screen(view.bx, view.by);
      const float dx = b.x - a.x, dy = b.y - a.y, distance = std::hypot(dx, dy);
      const auto type = view.state.type;
      if (type == RigidBodySystem::ConnectionType::Spring && distance > 4) {
        const float nx = -dy / distance, ny = dx / distance;
        const int steps = std::clamp(static_cast<int>(distance / 5), 4, 32);
        auto previous = a;
        for (int i = 1; i <= steps; ++i) {
          const float t = static_cast<float>(i) / steps;
          const float offset = i == steps ? 0 : (i % 2 ? 2.f : -2.f) * pixelSize;
          const sf::Vector2f p(a.x + dx * t + nx * offset, a.y + dy * t + ny * offset);
          line(previous, p, pixelSize, color, 64);
          previous = p;
          ++stats_.connectionSegments;
        }
      } else {
        line(a, b, pixelSize, color, 256);
        ++stats_.connectionSegments;
      }
      for (auto p : {a, b}) {
        const float radius =
            type == RigidBodySystem::ConnectionType::Hinge ? 2 * pixelSize : pixelSize;
        if (type == RigidBodySystem::ConnectionType::Weld) {
          line({p.x - radius, p.y - radius}, {p.x + radius, p.y + radius}, pixelSize, color, 8);
          line({p.x - radius, p.y + radius}, {p.x + radius, p.y - radius}, pixelSize, color, 8);
        } else if (type == RigidBodySystem::ConnectionType::Hinge) {
          line({p.x - radius, p.y - radius}, {p.x + radius, p.y - radius}, pixelSize, color, 8);
          line({p.x - radius, p.y + radius}, {p.x + radius, p.y + radius}, pixelSize, color, 8);
          pixel(p.x - radius, p.y, pixelSize, color);
          pixel(p.x + radius, p.y, pixelSize, color);
          pixel(p.x, p.y, pixelSize, sf::Color(29, 42, 54));
        } else {
          pixel(p.x - radius, p.y - radius, radius * 2 + pixelSize, sf::Color(29, 42, 54));
          pixel(p.x, p.y, pixelSize, color);
        }
      }
    }
  }
  if (!vertices_.empty())
    target.draw(vertices_.data(), vertices_.size(), sf::Quads);
  if (!glowVertices_.empty())
    target.draw(glowVertices_.data(), glowVertices_.size(), sf::Quads, sf::BlendAdd);
  if (!electricVertices_.empty())
    target.draw(electricVertices_.data(), electricVertices_.size(), sf::Quads);
  stats_.vertices = vertices_.size() + glowVertices_.size() + electricVertices_.size();
  stats_.cpuMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
}
