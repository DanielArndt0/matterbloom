#pragma once

#include "MaterialDB.h"
#include "Particle.h"
#include <algorithm>

struct AqueousMixture {
  int water, brine;
  float waterDensity, brineDensity;
  explicit AqueousMixture(const MaterialDB &db)
      : water(db.getId("Water")), brine(db.getId("Saltwater")),
        waterDensity(std::max(.05f, db.getMaterial(water).density) * 1000.f),
        brineDensity(std::max(.05f, db.getMaterial(brine).density) * 1000.f) {}
  bool contains(int id) const { return id > 0 && (id == water || id == brine); }
  bool compatible(int a, int b) const { return a == b || (contains(a) && contains(b)); }
  float fraction(const Particle &p) const {
    return !contains(p.matId)    ? 0.f
           : p.brineFraction < 0 ? (p.matId == brine ? 1.f : 0.f)
                                 : std::clamp(p.brineFraction, 0.f, 1.f);
  }
  float density(const Particle &p) const {
    const float f = fraction(p);
    return waterDensity + (brineDensity - waterDensity) * f;
  }
};
