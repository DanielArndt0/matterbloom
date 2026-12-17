#include "SurfaceRenderer.h"
#include "MaterialDB.h"
#include "LiquidMixture.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <chrono>
#ifndef MATTERBLOOM_HEADLESS
#include "WorldShaders.h"
#endif

namespace {
struct Point {
  float x, y;
};
sf::Color shade(sf::Color color, float multiplier, unsigned alpha = 255) {
  auto channel = [multiplier](sf::Uint8 value) {
    return static_cast<sf::Uint8>(std::clamp(value * multiplier, 0.0f, 255.0f));
  };
  return {channel(color.r), channel(color.g), channel(color.b), static_cast<sf::Uint8>(alpha)};
}

void triangle(std::vector<SurfaceVertex> &vertices, Point a, Point b, Point c, sf::Color colorA,
              sf::Color colorB, sf::Color colorC) {
  vertices.push_back({a.x, a.y, colorA});
  vertices.push_back({b.x, b.y, colorB});
  vertices.push_back({c.x, c.y, colorC});
}

void quad(std::vector<SurfaceVertex> &vertices, Point a, Point b, Point c, Point d,
          sf::Color colorA, sf::Color colorB, sf::Color colorC, sf::Color colorD) {
  triangle(vertices, a, b, c, colorA, colorB, colorC);
  triangle(vertices, a, c, d, colorA, colorC, colorD);
}

void solidCell(std::vector<SurfaceVertex> &vertices, float x, float y, float c, float s,
               sf::Color color, unsigned char, int, float light, float damage = 0,
               float volume = 1) {
  const float side = std::sqrt(std::clamp(volume, 0.f, 1.f));
  auto world = [&](Point p) {
    return Point{x + side * (p.x * c - p.y * s), y + side * (p.x * s + p.y * c)};
  };
  const sf::Color fill = shade(color, light * (1.0f - .3f * std::clamp(damage, 0.0f, 1.0f)));
  quad(vertices, world({-.5f, -.5f}), world({.5f, -.5f}), world({.5f, .5f}), world({-.5f, .5f}),
       fill, fill, fill, fill);
}

}

void SurfaceRenderer::buildLiquids(const std::vector<Particle> &grid, int width, int height,
                                   int quality, float light) {
  liquidFill.clear();
  liquidDetails.clear();
  liquidCount = 0;
#ifndef MATTERBLOOM_HEADLESS
  liquidBitmapReady = false;
  sceneDirty = true;
#endif
  (void)quality;
  if (width <= 0 || height <= 0 || grid.size() != static_cast<std::size_t>(width) * height) {
    liquidPixels.clear();
    return;
  }
  liquidPixels.assign(grid.size() * 4, 0);
#ifndef MATTERBLOOM_HEADLESS
  if (width != liquidWidth || height != liquidHeight) {
    if (liquidTexture.create(width, height)) {
      liquidWidth = width;
      liquidHeight = height;
      liquidTexture.setSmooth(false);
    } else
      liquidWidth = liquidHeight = 0;
  }
  liquidBitmapReady = liquidWidth == width && liquidHeight == height;
#endif
  const auto &db = MaterialDB::getInstance();
  const LiquidMixture mixture(db);
  std::array<bool, 256> liquid{};
  for (int id = 1; id < 256; ++id)
    liquid[id] = db.getMaterial(id).state == MatterState::Liquid;
  const int water = db.getId("Water"), saltwater = db.getId("Saltwater");
  light = std::clamp(light, 0.05f, 2.0f);
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const auto &particle = grid[static_cast<std::size_t>(y) * width + x];
      if (particle.matId <= 0 || particle.matId >= 256 || !liquid[particle.matId] ||
          !std::isfinite(particle.volume) || particle.volume <= 0)
        continue;
      ++liquidCount;
      const float coverage = std::clamp(particle.volume, 0.0f, 1.0f);
      const float secondary = mixture.secondary(particle);
      auto opacity = [&](int id) { return id == water || id == saltwater ? 208.f : 237.f; };
      const unsigned alpha = static_cast<unsigned>((opacity(particle.matId) * (1 - secondary) +
                                                    opacity(particle.secondaryMatId) * secondary) *
                                                   coverage);
      const auto color =
          shade(mixture.mixed(particle) ? mixture.color(particle) : particle.color, light, alpha);
      const auto offset = (static_cast<std::size_t>(y) * width + x) * 4;
      liquidPixels[offset] = color.r;
      liquidPixels[offset + 1] = color.g;
      liquidPixels[offset + 2] = color.b;
      liquidPixels[offset + 3] = color.a;
#ifndef MATTERBLOOM_HEADLESS
      if (!liquidBitmapReady)
#endif
        quad(liquidFill, {static_cast<float>(x), static_cast<float>(y)},
             {x + 1.0f, static_cast<float>(y)}, {x + 1.0f, y + 1.0f},
             {static_cast<float>(x), y + 1.0f}, color, color, color, color);
    }
#ifndef MATTERBLOOM_HEADLESS
  if (liquidBitmapReady && liquidCount)
    liquidTexture.update(liquidPixels.data());
#endif
}

void SurfaceRenderer::buildStaticSolids(const std::vector<Particle> &grid, int width, int height,
                                        const std::vector<unsigned char> &mask, int quality,
                                        float light) {
  staticFill.clear();
  staticCount = 0;
  if (width <= 0 || height <= 0 || grid.size() != static_cast<std::size_t>(width) * height ||
      mask.size() != grid.size())
    return;
  auto occupied = [&](int x, int y) {
    return x >= 0 && y >= 0 && x < width && y < height &&
           mask[static_cast<std::size_t>(y) * width + x];
  };
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const std::size_t index = static_cast<std::size_t>(y) * width + x;
      if (!mask[index])
        continue;
      unsigned char edges = 0;
      if (!occupied(x - 1, y))
        edges |= Left;
      if (!occupied(x + 1, y))
        edges |= Right;
      if (!occupied(x, y - 1))
        edges |= Top;
      if (!occupied(x, y + 1))
        edges |= Bottom;
      if (!edges && grid[index].volume >= 1)
        continue;
      ++staticCount;
      solidCell(staticFill, x + .5f, y + .5f, 1, 0, grid[index].color, edges, quality, light,
                grid[index].damage, grid[index].volume);
    }
}

void SurfaceRenderer::buildBodies(const std::vector<SurfaceBodyCell> &cells, int quality,
                                  float light) {
  bodyFill.clear();
  bodyCount = cells.size();
  float angle = 0, c = 1, s = 0;
  for (const auto &cell : cells) {
    if (cell.angle != angle) {
      angle = cell.angle;
      c = std::cos(angle);
      s = std::sin(angle);
    }
    solidCell(bodyFill, cell.x, cell.y, c, s, cell.color, cell.exposedEdges, quality, light,
              cell.damage, cell.volume);
  }
}

void SurfaceRenderer::draw(sf::RenderWindow &window, sf::Vector2f origin, sf::Vector2f scale) {
#ifndef MATTERBLOOM_HEADLESS
  drawGeometry(window, origin, scale);
#else
  (void)window;
  (void)origin;
  (void)scale;
#endif
}

#ifndef MATTERBLOOM_HEADLESS
void SurfaceRenderer::drawGeometry(sf::RenderTarget &target, sf::Vector2f origin,
                                   sf::Vector2f scale) {
  auto batch = [&](const std::vector<SurfaceVertex> &source) {
    if (source.empty())
      return;
    drawVertices.clear();
    if (drawVertices.capacity() < source.size())
      drawVertices.reserve(source.size());
    for (const auto &vertex : source)
      drawVertices.emplace_back(
          sf::Vector2f(origin.x + vertex.x * scale.x, origin.y + vertex.y * scale.y), vertex.color);
    target.draw(drawVertices.data(), drawVertices.size(), sf::Triangles);
  };
  batch(staticFill);
  if (liquidBitmapReady && liquidCount) {
    sf::Sprite liquid(liquidTexture);
    liquid.setPosition(origin);
    liquid.setScale(scale);
    target.draw(liquid);
  } else
    batch(liquidFill);
  batch(liquidDetails);
  batch(bodyFill);
}
#endif

void SurfaceRenderer::prepareEffects(const std::vector<Particle> &grid,
                                     const std::vector<float> &temperature, int width, int height,
                                     float simulationTime, int quality, float daylight,
                                     bool glowEnabled) {
  effects = {};
#ifndef MATTERBLOOM_HEADLESS
  using Clock = std::chrono::steady_clock;
  const auto begin = Clock::now();
  auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
  effectsQuality = quality;
  effectsTime = simulationTime;
  effectsDaylight = daylight;
  lightEnabled = glowEnabled;
  sceneDirty = true;
  if (quality <= 0)
    return;
  if (!shaderAttempted) {
    shaderAttempted = true;
    shaderReady = sf::Shader::isAvailable() &&
                  materialShader.loadFromMemory(WorldShaders::material, sf::Shader::Fragment) &&
                  propagationShader.loadFromMemory(WorldShaders::propagation, sf::Shader::Fragment);
  }
  effects.supported = shaderReady;
  if (!shaderReady || width < 1 || height < 1 ||
      grid.size() != static_cast<std::size_t>(width) * height || temperature.size() != grid.size())
    return;
  const int tilesX = (width + 3) / 4, tilesY = (height + 3) / 4;
  if (width != effectsWidth || height != effectsHeight) {
    const bool created =
        fieldTexture.create(width, height) && motionTexture.create(width, height) &&
        emitterTexture.create(tilesX, tilesY) && sceneTexture.create(width, height) &&
        shadedTexture.create(width, height) && lightTextures[0].create(tilesX, tilesY) &&
        lightTextures[1].create(tilesX, tilesY);
    if (!created)
      return;
    effectsWidth = width;
    effectsHeight = height;
    fieldTexture.setSmooth(false);
    motionTexture.setSmooth(false);
    emitterTexture.setSmooth(false);
    sceneTexture.setSmooth(false);
    shadedTexture.setSmooth(false);
    lightTextures[0].setSmooth(false);
    lightTextures[1].setSmooth(false);
    fieldPixels.resize(grid.size() * 4);
    motionPixels.resize(grid.size() * 4);
    emitterPixels.resize(static_cast<std::size_t>(tilesX) * tilesY * 4);
  }
  std::fill(fieldPixels.begin(), fieldPixels.end(), 0);
  std::fill(motionPixels.begin(), motionPixels.end(), 128);
  std::fill(emitterPixels.begin(), emitterPixels.end(), 0);
  struct VisualMaterial {
    unsigned char kind = 0;
    bool solid = false;
    sf::Color emission;
  };
  std::array<VisualMaterial, 256> materials{};
  const auto &db = MaterialDB::getInstance();
  for (int id = 1; id < 256; ++id) {
    const auto &m = db.getMaterial(id);
    auto &v = materials[id];
    if (m.state == MatterState::Solid) {
      v.kind = 1;
      v.solid = true;
    } else if (m.state == MatterState::Granular) {
      v.kind = 2;
      v.solid = true;
    } else if (m.state == MatterState::Liquid) {
      v.kind = m.name == "Water" || m.name == "Saltwater"                               ? 3
               : m.name == "Oil" || m.name == "Fuel"                                    ? 4
               : m.name == "Lava" || m.name == "MoltenMetal" || m.name == "MoltenGlass" ? 6
               : m.name == "Acid"                                                       ? 7
                                                                                        : 5;
    } else if (m.state == MatterState::Gas)
      v.kind = 9;
    if (m.name == "Lava")
      v.emission = {255, 73, 14};
    else if (m.name == "Fire") {
      v.kind = 8;
      v.emission = {255, 163, 49};
    } else if (m.name == "MoltenMetal" || m.name == "MoltenGlass")
      v.emission = {255, 113, 34};
    else if (m.state == MatterState::Plasma) {
      v.kind = 8;
      v.emission = {92, 170, 255};
    }
  }
  auto byte = [](float f) { return static_cast<sf::Uint8>(std::clamp(f, 0.0f, 255.0f)); };
  bool hasEmission = false;
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const std::size_t i = static_cast<std::size_t>(y) * width + x, offset = i * 4;
      const auto &p = grid[i];
      const auto &v = materials[static_cast<unsigned>(p.matId) < 256 ? p.matId : 0];
      if (!v.kind)
        continue;
      const float volume = std::isfinite(p.volume) ? std::clamp(p.volume, 0.0f, 1.0f) : 0;
      const float heat = std::isfinite(temperature[i]) ? temperature[i] : 0;
      fieldPixels[offset] = v.kind;
      fieldPixels[offset + 1] = byte(volume * 255);
      fieldPixels[offset + 2] = byte((heat * .5f + .5f) * 255);
      fieldPixels[offset + 3] = 255;
      motionPixels[offset] = byte((p.velocityX * .25f + .5f) * 255);
      motionPixels[offset + 1] = byte((p.velocityY * .25f + .5f) * 255);
      motionPixels[offset + 2] = motionPixels[offset + 3] = 255;
      const std::size_t tile = (static_cast<std::size_t>(y / 4) * tilesX + x / 4) * 4;
      if (v.solid)
        emitterPixels[tile + 3] = byte(emitterPixels[tile + 3] + 255.f * volume / 16);
      if (v.emission.r || v.emission.g || v.emission.b) {
        const float coverage = v.kind >= 3 && v.kind <= 7 ? volume : std::sqrt(volume);
        const float emission = std::clamp((heat - .25f) / .65f, 0.0f, 1.0f) * coverage;
        for (int channel = 0; channel < 3; ++channel) {
          const auto value = channel == 0   ? v.emission.r
                             : channel == 1 ? v.emission.g
                                            : v.emission.b;
          const auto emitted = byte(value * emission);
          emitterPixels[tile + channel] = std::max(emitterPixels[tile + channel], emitted);
          hasEmission = hasEmission || emitted > 0;
        }
      }
    }
  fieldTexture.update(fieldPixels.data());
  motionTexture.update(motionPixels.data());
  emitterTexture.update(emitterPixels.data());
  const auto uploaded = Clock::now();
  effects.uploadMs = ms(begin, uploaded);
  effects.uploadBytes = fieldPixels.size() + motionPixels.size() + emitterPixels.size();
  if (!glowEnabled || !hasEmission) {
    lightIndex = 0;
    lightTextures[0].clear(sf::Color::Black);
    lightTextures[0].display();
    effects.lightMs = ms(uploaded, Clock::now());
    effects.active = true;
    return;
  }
  const std::array<float, 8> strides = {1, 2, 4, 2, 1, 1, 1, 1};
  const int passes = glowEnabled ? (quality > 1 ? 8 : 4) : 1;
  const sf::Texture *previous = &emitterTexture;
  propagationShader.setUniform("sources", emitterTexture);
  propagationShader.setUniform("texel", sf::Glsl::Vec2(1.f / tilesX, 1.f / tilesY));
  for (int pass = 0; pass < passes; ++pass) {
    lightIndex = pass % 2;
    auto &target = lightTextures[lightIndex];
    propagationShader.setUniform("lightField", *previous);
    propagationShader.setUniform("distance", strides[pass]);
    propagationShader.setUniform("inputFlipped", pass ? 1.f : 0.f);
    sf::RenderStates state;
    state.shader = &propagationShader;
    state.blendMode = sf::BlendNone;
    target.clear(sf::Color::Transparent);
    target.draw(sf::Sprite(*previous), state);
    target.display();
    previous = &target.getTexture();
  }
  effects.lightMs = ms(uploaded, Clock::now());
  effects.active = true;
#else
  (void)grid;
  (void)temperature;
  (void)width;
  (void)height;
  (void)simulationTime;
  (void)quality;
  (void)daylight;
  (void)glowEnabled;
#endif
}

void SurfaceRenderer::drawWorld(sf::RenderWindow &window, const sf::Sprite &base) {
#ifndef MATTERBLOOM_HEADLESS
  using Clock = std::chrono::steady_clock;
  const auto begin = Clock::now();
  if (!effects.active || !base.getTexture()) {
    window.draw(base);
    draw(window, base.getPosition(), base.getScale());
    return;
  }
  if (sceneDirty) {
    sceneTexture.clear(sf::Color::Black);
    sf::Sprite local(*base.getTexture());
    sceneTexture.draw(local);
    drawGeometry(sceneTexture, {0, 0}, {1, 1});
    sceneTexture.display();
    effects.sceneMs = std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
    const auto shadeBegin = Clock::now();
    materialShader.setUniform("scene", sceneTexture.getTexture());
    materialShader.setUniform("fields", fieldTexture);
    materialShader.setUniform("motion", motionTexture);
    materialShader.setUniform("illumination", lightTextures[lightIndex].getTexture());
    materialShader.setUniform("worldSize", sf::Glsl::Vec2(effectsWidth, effectsHeight));
    materialShader.setUniform("simulationTime", effectsTime);
    materialShader.setUniform("daylight", effectsDaylight);
    materialShader.setUniform("quality", static_cast<float>(effectsQuality));
    materialShader.setUniform("glowEnabled", lightEnabled ? 1.f : 0.f);
    sf::RenderStates state;
    state.shader = &materialShader;
    state.blendMode = sf::BlendNone;
    shadedTexture.clear(sf::Color::Black);
    shadedTexture.draw(sf::Sprite(sceneTexture.getTexture()), state);
    shadedTexture.display();
    sceneDirty = false;
    effects.shadeMs = std::chrono::duration<double, std::milli>(Clock::now() - shadeBegin).count();
  } else {
    effects.sceneMs = effects.shadeMs = effects.uploadMs = effects.lightMs = 0;
    effects.uploadBytes = 0;
  }
  const auto drawn = Clock::now();
  sf::Sprite composed(shadedTexture.getTexture());
  composed.setPosition(base.getPosition());
  composed.setScale(base.getScale());
  window.draw(composed);
  effects.drawMs = std::chrono::duration<double, std::milli>(Clock::now() - drawn).count();
#else
  window.draw(base);
  draw(window, base.getPosition(), base.getScale());
#endif
}

void SurfaceRenderer::clear() {
  liquidFill.clear();
  liquidDetails.clear();
  staticFill.clear();
  bodyFill.clear();
  liquidPixels.clear();
  liquidCount = staticCount = bodyCount = 0;
  effects = {};
#ifndef MATTERBLOOM_HEADLESS
  liquidBitmapReady = false;
  sceneDirty = true;
#endif
}

SurfaceRenderer::Stats SurfaceRenderer::stats() const {
  std::size_t bitmapTriangles = 0;
#ifndef MATTERBLOOM_HEADLESS
  if (liquidBitmapReady && liquidCount)
    bitmapTriangles = 2;
#endif
  return {liquidCount, staticCount, bodyCount,
          (liquidFill.size() + liquidDetails.size() + staticFill.size() + bodyFill.size()) / 3 +
              bitmapTriangles};
}
