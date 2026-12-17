#pragma once

#include "AqueousMixture.h"
#include <array>
#include <cmath>

struct LiquidMixture {
  struct Component {
    int material = 0;
    float volume = 0;
  };
  const MaterialDB &db;
  AqueousMixture aqueous;
  explicit LiquidMixture(const MaterialDB &database) : db(database), aqueous(database) {}
  bool mixed(const Particle &p) const {
    return p.secondaryMatId > 0 && p.secondaryFraction > 0 && p.secondaryFraction < 1;
  }
  float secondary(const Particle &p) const {
    return mixed(p) ? std::clamp(p.secondaryFraction, 0.f, 1.f) : 0.f;
  }
  std::array<Component, 2> components(const Particle &p) const {
    const float fraction = secondary(p);
    return {{{p.matId, p.volume * (1 - fraction)},
             {fraction > 0 ? p.secondaryMatId : 0, p.volume * fraction}}};
  }
  float componentVolume(const Particle &p, int material) const {
    float result = 0;
    for (const auto &c : components(p))
      if (c.material == material)
        result += c.volume;
    return result;
  }
  int phase(int material) const { return aqueous.contains(material) ? aqueous.water : material; }
  float aqueousFraction(const Particle &p) const {
    if (!aqueous.contains(p.matId) && !aqueous.contains(p.secondaryMatId))
      return 0;
    if (p.brineFraction >= 0)
      return std::clamp(p.brineFraction, 0.f, 1.f);
    return aqueous.contains(p.matId) ? float(p.matId == aqueous.brine)
                                     : float(p.secondaryMatId == aqueous.brine);
  }
  float materialDensity(int material, float salinity) const {
    return aqueous.contains(material)
               ? aqueous.waterDensity + (aqueous.brineDensity - aqueous.waterDensity) * salinity
               : std::max(.05f, db.getMaterial(material).density) * 1000.f;
  }
  float density(const Particle &p) const {
    const float f = secondary(p), salt = aqueousFraction(p);
    return materialDensity(p.matId, salt) * (1 - f) +
           (f > 0 ? materialDensity(p.secondaryMatId, salt) * f : 0);
  }
  float materialViscosity(int material, float salinity) const {
    auto value = [&](int id) {
      return 1e-6f * std::pow(10.f, 6.f * std::clamp(db.getMaterial(id).viscosity, 0.f, 1.f));
    };
    return aqueous.contains(material)
               ? value(aqueous.water) + (value(aqueous.brine) - value(aqueous.water)) * salinity
               : value(material);
  }
  float viscosity(const Particle &p) const {
    const float f = secondary(p), salt = aqueousFraction(p);
    return materialViscosity(p.matId, salt) * (1 - f) +
           (f > 0 ? materialViscosity(p.secondaryMatId, salt) * f : 0);
  }
  sf::Color color(const Particle &p) const {
    auto blend = [](sf::Color a, sf::Color b, float f) {
      auto channel = [&](int x, int y) {
        return static_cast<sf::Uint8>(std::lround(x + (y - x) * f));
      };
      return sf::Color(channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b));
    };
    auto base = [&](int id) {
      return aqueous.contains(id)
                 ? blend(db.getMaterial(aqueous.water).baseColor,
                         db.getMaterial(aqueous.brine).baseColor, aqueousFraction(p))
                 : db.getMaterial(id).baseColor;
    };
    return mixed(p) ? blend(base(p.matId), base(p.secondaryMatId), secondary(p)) : base(p.matId);
  }
  static void clearSecondary(Particle &p) {
    p.secondaryMatId = 0;
    p.secondaryFraction = 0;
  }
  void setComponents(Particle &p, int idA, float volumeA, int idB, float volumeB,
                     float salinity = -1) const {
    if (volumeA <= 0 || idA <= 0) {
      idA = idB;
      volumeA = volumeB;
      idB = 0;
      volumeB = 0;
    }
    if (volumeB <= 0 || idB <= 0) {
      idB = 0;
      volumeB = 0;
    }
    const float total = volumeA + volumeB;
    if (total <= 0) {
      p = Particle{};
      return;
    }
    if (salinity < 0) {
      const float aqueousVolume =
          (aqueous.contains(idA) ? volumeA : 0) + (aqueous.contains(idB) ? volumeB : 0);
      salinity =
          aqueousVolume > 0
              ? ((idA == aqueous.brine ? volumeA : 0) + (idB == aqueous.brine ? volumeB : 0)) /
                    aqueousVolume
              : 0;
    }
    if (aqueous.contains(idA))
      idA = salinity >= .5f ? aqueous.brine : aqueous.water;
    if (aqueous.contains(idB))
      idB = salinity >= .5f ? aqueous.brine : aqueous.water;
    if (idA == idB) {
      volumeA = total;
      idB = 0;
      volumeB = 0;
    }
    if (volumeB > volumeA) {
      std::swap(idA, idB);
      std::swap(volumeA, volumeB);
    }
    p.matId = idA;
    p.volume = total;
    p.secondaryMatId = idB;
    p.secondaryFraction = volumeB / total;
    p.brineFraction =
        (aqueous.contains(idA) || aqueous.contains(idB)) ? std::clamp(salinity, 0.f, 1.f) : -1.f;
    p.color = color(p);
  }
};
