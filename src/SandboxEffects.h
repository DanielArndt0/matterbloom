#pragma once

#include "Electricity.h"
#include "RigidBodySystem.h"
#include "WindField.h"
#include "ProjectileSystem.h"
#include <SFML/Graphics.hpp>
#include <vector>

class SandboxEffects {
public:
  struct Stats {
    std::size_t muzzleFlashes = 0, projectileImpacts = 0, windStrokes = 0, electricStrokes = 0,
                connectionSegments = 0, electricBranches = 0, vertices = 0;
    double cpuMs = 0;
  };
  void draw(sf::RenderWindow &target, const std::vector<Particle> &grid, int width, int height,
            const WindField &wind, const Electricity &electricity, sf::Vector2f origin, float scale,
            float simulationTime, float intensity = 1, bool inspectWind = false,
            const std::vector<RigidBodySystem::ConnectionView> *connections = nullptr,
            const ProjectileSystem *projectiles = nullptr);
  const Stats &stats() const { return stats_; }

private:
  std::vector<sf::Vertex> vertices_, glowVertices_, electricVertices_;
  Stats stats_;
  static void pixelTo(std::vector<sf::Vertex> &vertices, float x, float y, float size,
                      sf::Color color);
  void pixel(float x, float y, float size, sf::Color color);
  void line(sf::Vector2f a, sf::Vector2f b, float size, sf::Color color, int maxSteps = 256);
};
