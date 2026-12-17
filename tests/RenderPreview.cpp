#include "../src/World.h"
#include "TempPaths.h"
#include <fstream>
#include <iostream>

void savePreview(const World &world, const std::filesystem::path &path) {
  std::ofstream file(path, std::ios::binary);
  file << "P6\n" << world.getWidth() << " " << world.getHeight() << "\n255\n";
  const auto &pixels = sf::Texture::lastPixels;
  for (std::size_t i = 0; i < pixels.size(); i += 4)
    file.write(reinterpret_cast<const char *>(&pixels[i]), 3);
}

int main() {
  MaterialDB::getInstance().loadMaterials("");
  MaterialDB::getInstance().loadReactions("");
  sf::RenderWindow window;
  World world(512, 512);
  world.setGraphicsQuality(2);
  world.createLaboratory();
  world.render(window);
  savePreview(world, testTempFile("laboratory-empty.ppm"));
  world.createPhysicsExperiment(4);
  for (int step = 0; step < 60; ++step)
    world.update(World::fixedTimeStep());
  world.render(window);
  savePreview(world, testTempFile("laboratory-impact.ppm"));
  world.createPhysicsExperiment(6);
  for (int step = 0; step < 60; ++step)
    world.update(World::fixedTimeStep());
  world.render(window);
  savePreview(world, testTempFile("laboratory-mixture.ppm"));
  std::cout << "Laboratory visual previews written to the test temporary directory\n";
}
