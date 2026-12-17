#include "World.h"
#include <SFML/Graphics.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
struct Observation {
  int count = 0, minX = 2048, maxX = -1, minY = 2048, maxY = -1;
  float velocityY = 0.0f;
};

Observation observe(const World &world, int material) {
  Observation result;
  for (int y = 0; y < world.getHeight(); ++y)
    for (int x = 0; x < world.getWidth(); ++x) {
      const auto p = world.getParticle(x, y);
      if (p.matId != material)
        continue;
      ++result.count;
      result.minX = std::min(result.minX, x);
      result.maxX = std::max(result.maxX, x);
      result.minY = std::min(result.minY, y);
      result.maxY = std::max(result.maxY, y);
      result.velocityY = p.velocityY;
      if (p.damage != 0.0f || p.volume != 1.0f || p.anchored)
        throw std::runtime_error("Plate changed damage, volume, or anchor in free fall");
    }
  return result;
}

void capture(sf::RenderWindow &window, World &world, const std::filesystem::path &destination) {
  window.clear(sf::Color::Black);
  world.setScale(2.0f, 2.0f);
  world.setPosition(0.0f, 0.0f);
  world.render(window);
  sf::Texture snapshot;
  if (!snapshot.create(window.getSize().x, window.getSize().y))
    throw std::runtime_error("Cannot allocate native screenshot texture");
  snapshot.update(window);
  if (!snapshot.copyToImage().saveToFile(destination.string()))
    throw std::runtime_error("Cannot save native screenshot");
  window.display();
}
}

int main(int argc, char **argv) {
  try {
    const std::filesystem::path output = argc > 1 ? argv[1] : "../build-preview";
    std::filesystem::create_directories(output);
    auto &db = MaterialDB::getInstance();
    db.loadMaterials("materials.json");
    db.loadReactions("reactions.json");
    if (db.getMaterialCount() < 50)
      throw std::runtime_error("Real JSON catalogue was not loaded");
    sf::RenderWindow window(sf::VideoMode(512, 320), "Matterbloom A2 native structural QA",
                            sf::Style::Titlebar | sf::Style::Close);
    window.setVerticalSyncEnabled(false);
    for (const char *name : {"Granite", "Stone", "Concrete", "Metal", "Brick", "Glass"}) {
      const int material = db.getId(name);
      if (!material)
        throw std::runtime_error(std::string("Missing real material ") + name);
      for (bool large : {false, true})
        for (int hz : {30, 60, 120}) {
          std::srand(81574);
          World world(large ? 1024 : 512, large ? 768 : 512);
          world.createLaboratory(81574);
          world.setGravityScale(0.70f);
          world.setGraphicsQuality(1);
          world.setRenderTuning(false, 1.0f);
          for (int y = 20; y < 30; ++y)
            for (int x = 100; x < 120; ++x)
              world.setParticle(x, y, material);
          const std::string size = large ? "1024x768" : "512x512";
          const bool screenshot = std::string(name) == "Granite" && hz == 60;
          if (screenshot)
            capture(window, world, output / ("a2-granito-" + size + "-passo0.png"));
          for (int call = 0; call < hz / 2; ++call) {
            sf::Event event;
            while (window.pollEvent(event))
              if (event.type == sf::Event::Closed)
                throw std::runtime_error("QA window closed before completion");
            world.update(1.0f / static_cast<float>(hz));
          }
          const auto result = observe(world, material);
          std::cout << name << " world=" << size << " hz=" << hz
                    << " steps=" << world.getSimulationSteps() << " count=" << result.count
                    << " bounds=" << result.minX << ',' << result.minY << ':' << result.maxX << ','
                    << result.maxY << " vy=" << result.velocityY << std::endl;
          if (world.getSimulationSteps() != 30 || result.count != 200 || result.minX != 100 ||
              result.maxX != 119 || result.minY != 105 || result.maxY != 114 ||
              std::abs(result.velocityY - 6.69328f) >= 0.00001f)
            throw std::runtime_error("Real catalogue structural result differs from acceptance");
          if (screenshot)
            capture(window, world, output / ("a2-granito-" + size + "-passo30.png"));
        }
    }
    window.close();
    std::cout << "Native SFML real catalogue structural acceptance passed" << std::endl;
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << std::endl;
    return 1;
  }
}
