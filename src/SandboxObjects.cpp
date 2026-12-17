#include "SandboxObjects.h"
#include "MaterialDB.h"
#include "RigidBodySystem.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace SandboxObjects {
namespace {
constexpr std::array<Definition, 23> catalog{{{Kind::Beam, "Viga", "Wood", 24, 4},
                                              {Kind::Plate, "Placa", "Metal", 24, 3},
                                              {Kind::Block, "Bloco", "Concrete", 12, 12},
                                              {Kind::Weight, "Peso", "Metal", 12, 12},
                                              {Kind::Gate, "Comporta", "Metal", 5, 24},
                                              {Kind::Valve, "Aro de válvula", "Metal", 16, 16},
                                              {Kind::Crate, "Caixa", "Wood", 18, 18},
                                              {Kind::Chair, "Cadeira", "Wood", 12, 20},
                                              {Kind::Table, "Mesa", "Wood", 28, 18},
                                              {Kind::Barrel, "Tambor", "Metal", 16, 22},
                                              {Kind::Bottle, "Garrafa", "Glass", 8, 20},
                                              {Kind::Vase, "Vaso", "Glass", 14, 18},
                                              {Kind::BrickWall, "Muro", "Brick", 30, 20},
                                              {Kind::Hammer, "Martelo", "Metal", 9, 24},
                                              {Kind::Anvil, "Bigorna", "Metal", 24, 14},
                                              {Kind::Pipe, "Calha", "Metal", 28, 8},
                                              {Kind::Ramp, "Rampa", "Wood", 28, 16},
                                              {Kind::Wheel, "Roda", "Rubber", 18, 18},
                                              {Kind::GlassPanel, "Vidraça", "Glass", 20, 3},
                                              {Kind::Pistol, "Pistola", "Metal", 14, 8, true},
                                              {Kind::Rifle, "Rifle", "Metal", 30, 9, true},
                                              {Kind::Shotgun, "Espingarda", "Metal", 28, 8, true},
                                              {Kind::Human, "Humano", "Flesh", 16, 48}}};
}
int count() { return static_cast<int>(catalog.size()); }
const Definition &definition(Kind kind) {
  const int index = static_cast<int>(kind);
  return catalog[std::clamp(index, 0, count() - 1)];
}
bool isWeapon(Kind kind) { return definition(kind).weapon; }
bool hasPixelPrefab(Kind kind) {
  return kind == Kind::Bottle || kind == Kind::Vase || kind == Kind::Hammer || kind == Kind::Table;
}
const char *composition(Kind kind) {
  if (kind == Kind::Hammer)
    return "Aço e madeira";
  if (kind == Kind::Table)
    return "Madeira e fixações de aço";
  if (kind == Kind::Bottle || kind == Kind::Vase)
    return "Vidro";
  return definition(kind).material;
}
namespace {
Construction::Stamp pixelPrefab(Kind kind) {
  const auto &info = definition(kind);
  const auto &db = MaterialDB::getInstance();
  Construction::Stamp stamp;
  stamp.width = info.width;
  stamp.height = info.height;
  const std::array<const char *, 20> bottle{
      {"  h..s  ", "  h..s  ", "  h..s  ", "  h..s  ", "  h..s  ", " hh..ss ", "hh....ss",
       "hH....ss", "hH....ss", "hH....ss", "hH....ss", "hH....ss", "hH....ss", "hH....ss",
       "h.....ss", "h.....ss", "h.....ss", "hs....ss", " hssssS ", "  sSSs  "}};
  const std::array<const char *, 18> vase{
      {"   hh....ss   ", "   hh....ss   ", "    h....s    ", "    h....s    ", "   hh....ss   ",
       "  hh......ss  ", " hh........ss ", "hh..........ss", "hH..........ss", "hH..........ss",
       "hH..........ss", "hH..........ss", "hh..........ss", " hh........ss ", "  hh......ss  ",
       "   hsssssss   ", "   hssssssS   ", "    sSSSSs    "}};
  for (int y = 0; y < stamp.height; ++y)
    for (int x = 0; x < stamp.width; ++x) {
      char pixel = '.';
      if (kind == Kind::Bottle)
        pixel = bottle[y][x];
      else if (kind == Kind::Vase)
        pixel = vase[y][x];
      else if (kind == Kind::Hammer) {
        if (y < 6 && !(y == 0 && (x == 0 || x == 8)))
          pixel = y == 0 ? 'H' : x == 8 || y == 5 ? 'S' : 'm';
        else if (y >= 6 && x >= 3 && x <= 5)
          pixel = x == 3 ? 'w' : x == 5 ? 'd' : y % 5 == 0 ? 'd' : 'W';
      } else if (kind == Kind::Table) {
        if (y < 3)
          pixel = y == 0 ? 'w' : y == 2 ? 'd' : x % 7 == 0 ? 'd' : 'W';
        else if (y < 6 && x >= 2 && x < 26)
          pixel = y == 5 ? 'd' : 'W';
        else if (y >= 6 && ((x >= 2 && x < 5) || (x >= 23 && x < 26)))
          pixel = x == 2 || x == 23 ? 'w' : 'd';
        if (y == 3 && (x == 3 || x == 24))
          pixel = 'm';
      }
      if (pixel == '.' || pixel == ' ')
        continue;
      const bool glass = kind == Kind::Bottle || kind == Kind::Vase;
      const bool wood = pixel == 'w' || pixel == 'W' || pixel == 'd';
      const int material = db.getId(glass ? "Glass" : wood ? "Wood" : "Metal");
      if (!material || !RigidBodySystem::isCohesiveMaterial(material))
        return {};
      Construction::Cell cell;
      cell.x = x;
      cell.y = y;
      cell.particle.matId = material;
      cell.particle.assemblyId = 1;
      cell.particle.partId = 1;
      switch (pixel) {
      case 'h':
        cell.particle.color = {133, 193, 194, 255};
        break;
      case 'H':
        cell.particle.color = glass ? sf::Color(216, 247, 232) : sf::Color(192, 202, 208);
        break;
      case 's':
        cell.particle.color = {71, 118, 133, 255};
        break;
      case 'S':
        cell.particle.color = glass ? sf::Color(49, 76, 92) : sf::Color(53, 65, 80);
        break;
      case 'w':
        cell.particle.color = {190, 133, 73, 255};
        break;
      case 'W':
        cell.particle.color = {133, 81, 46, 255};
        break;
      case 'd':
        cell.particle.color = {82, 48, 35, 255};
        break;
      default:
        cell.particle.color = {115, 132, 147, 255};
        break;
      }
      const auto &m = db.getMaterial(material);
      cell.particle.lifetime_counter = m.lifetime > 0 ? float(m.lifetime) : -1.f;
      cell.temperature = m.initialTemperature <= 1 ? m.initialTemperature : .06f;
      stamp.cells.push_back(cell);
    }
  return stamp;
}
}
Construction::Stamp makeStamp(Kind kind, int material, int width, int height) {
  Construction::Stamp stamp;
  if (static_cast<int>(kind) < 0 || static_cast<int>(kind) >= count() || kind == Kind::Human)
    return stamp;
  const auto &info = definition(kind);
  const auto &db = MaterialDB::getInstance();
  if (material == 0)
    material = db.getId(info.material);
  width = info.width;
  height = info.height;
  if (!RigidBodySystem::isCohesiveMaterial(material) || width < 2 || height < 2 || width > 256 ||
      height > 256)
    return stamp;
  if (hasPixelPrefab(kind))
    return pixelPrefab(kind);
  stamp.width = width;
  stamp.height = height;
  const auto &m = db.getMaterial(material);
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const float u = (x + .5f) / width, v = (y + .5f) / height;
      const int edge = std::max(1, std::min(width, height) / 7);
      const bool border = x < edge || x >= width - edge || y < edge || y >= height - edge;
      bool filled = true;
      bool accent = false;
      switch (kind) {
      case Kind::Weight:
        filled = std::pow((u - .5f) * 2, 2) + std::pow((v - .5f) * 2, 2) <= 1;
        break;
      case Kind::Valve:
      case Kind::Wheel: {
        const float d = std::hypot((u - .5f) * 2, (v - .5f) * 2);
        filled = d <= 1 && (d >= .64f || std::abs(u - .5f) < .06f || std::abs(v - .5f) < .06f);
        break;
      }
      case Kind::Crate:
        accent = border || std::abs(u - v) < .065f || std::abs(u + v - 1) < .065f;
        break;
      case Kind::Chair:
        filled = (u < .19f && v < .65f) || (v > .5f && v < .66f) ||
                 (v >= .66f && (u < .19f || u > .81f));
        break;
      case Kind::Table:
        filled = v < .18f || (v > .18f && (u < .11f || u > .89f));
        break;
      case Kind::Barrel:
        filled = border;
        accent = y < edge * 2 || y >= height - edge * 2;
        break;
      case Kind::Bottle: {
        const int neckLeft = std::max(1, width / 3),
                  neckRight = std::min(width - 2, width - 1 - width / 3), shoulder = height / 3;
        filled =
            y < shoulder
                ? (x == neckLeft || x == neckRight || (y == 0 && x >= neckLeft && x <= neckRight))
                : (y == shoulder || y >= height - edge || x < edge || x >= width - edge);
        break;
      }
      case Kind::Vase: {
        const float half = .22f + .24f * std::sin(v * 3.14159265f);
        const float d = std::abs(u - .5f);
        filled = (d < half && d > half - .12f) || v > .88f;
        break;
      }
      case Kind::BrickWall:
        accent = (y % (std::max(3, height / 4)) == 0) ||
                 ((x + (y / (std::max(3, height / 4)) % 2) * 4) % std::max(4, width / 5) == 0);
        break;
      case Kind::Hammer:
        filled = v < .26f || (u > .4f && u < .6f);
        accent = v < .26f;
        break;
      case Kind::Anvil:
        filled = v < .24f || (v < .42f && u > .1f && u < .78f) || (u > .34f && u < .63f) ||
                 (v > .78f && u > .15f && u < .86f);
        break;
      case Kind::Pipe:
        filled = v < .25f || v > .75f || u < .12f;
        break;
      case Kind::Ramp:
        filled = v >= 1 - u;
        break;
      case Kind::Pistol:
        filled = v < .45f || (u > .12f && u < .36f && v > .3f);
        accent = v < .25f;
        break;
      case Kind::Rifle:
        filled = (v > .15f && v < .4f) || (u < .22f && v < .7f) ||
                 (u > .36f && u < .48f && v > .3f) || (u > .5f && u < .62f && v > .3f && v < .86f);
        accent = v < .3f;
        break;
      case Kind::Shotgun:
        filled =
            (v > .15f && v < .4f) || (u < .32f && v < .76f) || (u > .38f && u < .58f && v < .6f);
        accent = v < .27f;
        break;
      default:
        break;
      }
      if (!filled)
        continue;
      Construction::Cell cell;
      cell.x = x;
      cell.y = y;
      cell.particle.matId = material;
      cell.particle.color = m.baseColor;
      const float shade = accent ? .76f : (x == 0 || y == 0 ? 1.12f : 1.f);
      cell.particle.color.r = static_cast<sf::Uint8>(std::clamp(m.baseColor.r * shade, 0.f, 255.f));
      cell.particle.color.g = static_cast<sf::Uint8>(std::clamp(m.baseColor.g * shade, 0.f, 255.f));
      cell.particle.color.b = static_cast<sf::Uint8>(std::clamp(m.baseColor.b * shade, 0.f, 255.f));
      cell.particle.lifetime_counter = m.lifetime > 0 ? float(m.lifetime) : -1.f;
      cell.temperature = m.initialTemperature <= 1 ? m.initialTemperature : .06f;
      stamp.cells.push_back(cell);
    }
  return stamp;
}
std::vector<Construction::Point> cut(Construction::Point a, Construction::Point b, int thickness) {
  return Construction::shapeCells(Construction::Shape::Line, a, b, true,
                                  std::clamp(thickness, 1, 64));
}
std::vector<Construction::Point> drill(Construction::Point center, int radius) {
  radius = std::clamp(radius, 0, 128);
  return Construction::shapeCells(Construction::Shape::Circle,
                                  {center.x - radius, center.y - radius},
                                  {center.x + radius, center.y + radius}, true);
}
}
