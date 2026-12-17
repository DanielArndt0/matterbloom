#include "World.h"
#include <algorithm>
#include <cstdlib>

void World::createPhysicsExperiment(int scenario, std::uint32_t experimentSeed) {
  createLaboratory(experimentSeed);
  std::srand(experimentSeed);
  const auto &db = MaterialDB::getInstance();
  const int wall = db.getId("Wall");
  auto fixed = [&](int x, int y) {
    setParticle(x, y, wall);
    getParticleRef(x, y).anchored = true;
  };
  if (scenario == 0) {
    const int length = std::min(20, (width - 24) / 2 - 6);
    const int top = std::max(12, height / 2 - 18);
    const int bench = std::min(height - 8, top + 60);
    const int metal = db.getId("Metal");
    for (int sample = 0; sample < 2; ++sample) {
      const int left = sample == 0 ? width / 2 - length - 8 : width / 2 + 8;
      for (int y = top; y < top + 4; ++y)
        for (int x = left; x < left + length; ++x)
          setParticle(x, y, metal);
      const int support = sample == 0 ? left : left + length / 2 - 1;
      for (int y = top + 4; y < bench; ++y)
        for (int x = support; x < support + 2; ++x)
          fixed(x, y);
    }
    for (int x = std::max(5, width / 2 - length - 20);
         x < std::min(width - 5, width / 2 + length + 20); ++x)
      for (int y = bench; y < std::min(height, bench + 3); ++y)
        fixed(x, y);
    logEvent("Vigas: apoio na ponta a esquerda; apoio central a direita");
  } else if (scenario == 1) {
    const int tankWidth = std::min(80, width - 24);
    const int tankHeight = std::min(48, height - 28);
    const int left = width / 2 - tankWidth / 2;
    const int right = left + tankWidth;
    const int top = height / 2 - tankHeight / 2;
    const int bottom = top + tankHeight;
    const int divider = width / 2;
    for (int x = left; x <= right; ++x)
      fixed(x, bottom);
    for (int y = top; y < bottom; ++y) {
      fixed(left, y);
      fixed(right, y);
      if (y < bottom - 5)
        fixed(divider, y);
    }
    const int water = db.getId("Water");
    for (int y = top + 8; y < bottom; ++y)
      for (int x = left + 1; x < divider; ++x)
        setParticle(x, y, water);
    logEvent("Agua: dois reservatorios conectados pela abertura inferior");
  } else if (scenario == 6) {
    const int half = std::min(85, (width - 24) / 2), left = width / 2 - half,
              right = width / 2 + half;
    const int bottom = height - 12, depth = std::min(56, height / 3), surface = bottom - depth;
    for (int x = left; x <= right; ++x)
      fixed(x, bottom);
    for (int y = surface - 32; y < bottom; ++y) {
      fixed(left, y);
      fixed(right, y);
    }
    for (int y = surface; y < bottom; ++y)
      for (int x = left + 1; x < right; ++x)
        setParticle(x, y, db.getId(y < surface + depth / 2 ? "Water" : "Saltwater"));
    const int radius = std::min(14, depth / 4), cy = surface - radius - 8;
    for (int y = -radius; y <= radius; ++y)
      for (int x = -radius; x <= radius; ++x)
        if (x * x + y * y <= radius * radius)
          setParticle(width / 2 + x, cy + y, db.getId("Granite"));
    logEvent("Mistura: pedra em agua doce e salgada, sem barreira entre liquidos");
  } else if (scenario == 5) {
    const int bottom = height - 12, half = std::min(85, (width - 24) / 3);
    const int ridge = std::min(64, height / 3), surface = bottom - std::min(48, height / 4);
    const int sand = db.getId("Sand"), water = db.getId("Water"), stone = db.getId("Granite");
    for (int x = 6; x < width - 6; ++x) {
      const int mound = std::max(
          0, ridge - std::min(std::abs(x - width / 2 + half), std::abs(x - width / 2 - half)));
      for (int y = bottom - mound; y < bottom; ++y)
        setParticle(x, y, sand);
    }
    for (int y = surface; y < bottom; ++y)
      for (int x = width / 2 - half; x < width / 2 + half; ++x)
        if (!getParticle(x, y).matId)
          setParticle(x, y, water);
    const int radius = std::min(14, half / 4), cy = surface - radius - 8;
    for (int side : {-1, 1})
      for (int y = -radius; y <= radius; ++y)
        for (int x = -radius; x <= radius; ++x)
          if (x * x + y * y <= radius * radius)
            setParticle(width / 2 + side * half / 3 + x, cy + y, stone);
    logEvent("Impacto: duas pedras em bacia de areia");
  } else if (scenario == 4) {
    const int tankWidth = std::min(160, width - 24), left = (width - tankWidth) / 2,
              right = left + tankWidth;
    const int bottom = height - 12, depth = std::min(56, std::max(12, height / 4)),
              surface = bottom - depth;
    for (int x = left; x <= right; ++x)
      fixed(x, bottom);
    for (int y = 8; y < bottom; ++y) {
      fixed(left, y);
      fixed(right, y);
    }
    for (int y = surface; y < bottom; ++y)
      for (int x = left + 1; x < right; ++x)
        setParticle(x, y, db.getId("Water"));
    const int blockWidth = std::max(4, std::min(24, tankWidth / 5));
    const int blockHeight = std::max(4, std::min(24, height / 8));
    const int blockBottom = std::max(blockHeight + 8, surface - 24);
    for (int y = blockBottom - blockHeight; y < blockBottom; ++y)
      for (int x = width / 2 - blockWidth / 2; x < width / 2 - blockWidth / 2 + blockWidth; ++x)
        setParticle(x, y, db.getId("Granite"));
    logEvent("Impacto: bloco de granito sobre reservatorio de agua");
  } else if (scenario == 3) {
    daylight = .18f;
    const int left = std::max(6, width / 2 - 132), right = std::min(width - 7, width / 2 + 132);
    const int bottom = std::min(height - 12, height / 2 + 90), top = std::max(6, bottom - 180);
    const int rock = db.getId("Granite"), water = db.getId("Water"), lava = db.getId("Lava");
    auto stone = [&](int x, int y) {
      setParticle(x, y, rock);
      getParticleRef(x, y).anchored = true;
    };
    for (int y = top; y <= bottom; ++y)
      for (int d = 0; d < 4; ++d) {
        stone(left + d, y);
        stone(right - d, y);
      }
    for (int x = left; x <= right; ++x)
      for (int d = 0; d < 5; ++d)
        stone(x, bottom + d);
    const int middle = (left + right) / 2;
    for (int y = bottom - 50; y < bottom; ++y)
      for (int x = middle - 3; x <= middle + 3; ++x)
        stone(x, y);
    for (int x = left + 4; x < left + 72 && x < middle - 4; ++x)
      stone(x, top + 40);
    for (int y = top + 32; y < top + 40; ++y)
      for (int x = left + 5; x < left + 54 && x < middle - 4; ++x)
        setParticle(x, y, water);
    for (int y = bottom - 8; y < bottom; ++y)
      for (int x = left + 5; x < middle - 4; ++x)
        setParticle(x, y, water);
    for (int y = bottom - 8; y < bottom; ++y)
      for (int x = middle + 5; x < right - 4; ++x)
        setParticle(x, y, lava);
    for (int y = bottom - 76; y < bottom - 73; ++y)
      for (int x = middle - 28; x < middle + 22; ++x)
        setParticle(x, y, db.getId("Metal"));
    for (int y = bottom - 73; y < bottom; ++y)
      for (int x = middle - 28; x < middle - 24; ++x)
        stone(x, y);
    for (int y = bottom - 46; y < bottom - 40; ++y)
      for (int x = middle + 30; x < middle + 36; ++x)
        setParticle(x, y, db.getId("Ice"));
    logEvent("Materia e luz: agua, lava, gelo e viga em apoio parcial");
  } else {
    const int chamberWidth = std::min(72, (width - 18) / 3);
    const int chamberHeight = std::min(96, height - 24);
    const int start = (width - chamberWidth * 3) / 2;
    const int top = (height - chamberHeight) / 2;
    const int bottom = top + chamberHeight;
    const int middle = (top + bottom) / 2;
    for (int sample = 0; sample < 3; ++sample) {
      const int left = start + sample * chamberWidth;
      const int right = left + chamberWidth - 1;
      for (int x = left; x <= right; ++x) {
        fixed(x, top);
        fixed(x, bottom);
      }
      for (int y = top; y <= bottom; ++y) {
        fixed(left, y);
        fixed(right, y);
      }
      const int gas = db.getId(sample == 0 ? "Hydrogen" : "CarbonDioxide");
      const int center = (left + right) / 2;
      for (int y = middle - 2; y <= middle + 2; ++y)
        for (int x = center - 2; x <= center + 2; ++x) {
          setParticle(x, y, gas);
          changeTemperature(x, y, (sample == 2 ? 0.8f : 0.06f) - getTemperature(x, y));
        }
    }
    logEvent("Camaras: hidrogenio; CO2 frio; CO2 inicialmente aquecido");
  }
  updatePressure();
}
