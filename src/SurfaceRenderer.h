#pragma once

#include "Particle.h"
#include <SFML/Graphics.hpp>
#include <cstddef>
#include <vector>

struct SurfaceVertex {
  float x = 0, y = 0;
  sf::Color color;
};

struct SurfaceBodyCell {
  float x = 0, y = 0, angle = 0;
  sf::Color color;
  int materialId = 0;
  float damage = 0;
  unsigned char exposedEdges = 0;
  float volume = 1;
};

class SurfaceRenderer {
public:
  enum Edge : unsigned char { Left = 1, Right = 2, Top = 4, Bottom = 8 };
  struct Stats {
    std::size_t liquidCells = 0, staticCells = 0, bodyCells = 0;
    std::size_t triangles = 0;
  };
  struct EffectsStats {
    bool supported = false, active = false;
    double uploadMs = 0, lightMs = 0, sceneMs = 0, shadeMs = 0, drawMs = 0;
    std::size_t uploadBytes = 0;
  };

  void buildLiquids(const std::vector<Particle> &grid, int width, int height, int quality,
                    float light = 1.0f);
  void buildStaticSolids(const std::vector<Particle> &grid, int width, int height,
                         const std::vector<unsigned char> &solidMask, int quality,
                         float light = 1.0f);
  void buildBodies(const std::vector<SurfaceBodyCell> &cells, int quality, float light = 1.0f);
  void draw(sf::RenderWindow &window, sf::Vector2f origin, sf::Vector2f scale);
  void prepareEffects(const std::vector<Particle> &grid, const std::vector<float> &temperature,
                      int width, int height, float simulationTime, int quality, float daylight,
                      bool glowEnabled);
  void drawWorld(sf::RenderWindow &window, const sf::Sprite &base);
  const EffectsStats &effectsStats() const { return effects; }
  void clear();
  const std::vector<SurfaceVertex> &liquidVertices() const { return liquidFill; }
  const std::vector<SurfaceVertex> &liquidHighlights() const { return liquidDetails; }
  const std::vector<sf::Uint8> &liquidRgbaPixels() const { return liquidPixels; }
  const std::vector<SurfaceVertex> &staticVertices() const { return staticFill; }
  const std::vector<SurfaceVertex> &bodyVertices() const { return bodyFill; }
  Stats stats() const;

private:
  std::vector<SurfaceVertex> liquidFill, liquidDetails, staticFill, bodyFill;
  std::vector<sf::Uint8> liquidPixels;
  std::size_t liquidCount = 0, staticCount = 0, bodyCount = 0;
  EffectsStats effects;
#ifndef MATTERBLOOM_HEADLESS
  std::vector<sf::Vertex> drawVertices;
  sf::Texture liquidTexture;
  int liquidWidth = 0, liquidHeight = 0;
  bool liquidBitmapReady = false;
  sf::Shader materialShader, propagationShader;
  sf::Texture fieldTexture, motionTexture, emitterTexture;
  sf::RenderTexture sceneTexture, shadedTexture, lightTextures[2];
  std::vector<sf::Uint8> fieldPixels, motionPixels, emitterPixels;
  int effectsWidth = 0, effectsHeight = 0, effectsQuality = 0, lightIndex = 0;
  float effectsTime = 0, effectsDaylight = 1;
  bool shaderAttempted = false, shaderReady = false, sceneDirty = true;
  bool lightEnabled = true;
  void drawGeometry(sf::RenderTarget &target, sf::Vector2f origin, sf::Vector2f scale);
#endif
};
