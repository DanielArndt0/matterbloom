#include "SurfaceRenderer.h"
#include "MaterialDB.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>

namespace {
double area(const std::vector<SurfaceVertex> &vertices) {
  assert(vertices.size() % 3 == 0);
  double result = 0;
  for (std::size_t i = 0; i < vertices.size(); i += 3) {
    const auto &a = vertices[i], &b = vertices[i + 1], &c = vertices[i + 2];
    result += std::abs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) * .5;
  }
  return result;
}

Particle liquid(int material, float volume) {
  Particle particle;
  particle.matId = material;
  particle.volume = volume;
  particle.color = sf::Color(60, 140, 200);
  return particle;
}

bool covered(const std::vector<SurfaceVertex> &vertices, float x, float y) {
  for (std::size_t i = 0; i < vertices.size(); i += 3) {
    const auto &p = vertices[i], &q = vertices[i + 1], &r = vertices[i + 2];
    if (std::abs((q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x)) < 1e-9)
      continue;
    bool positive = false, negative = false;
    for (int edge = 0; edge < 3; ++edge) {
      const auto &a = vertices[i + edge], &b = vertices[i + (edge + 1) % 3];
      const double cross = (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
      positive |= cross > 1e-6;
      negative |= cross < -1e-6;
    }
    if (!positive || !negative)
      return true;
  }
  return false;
}

void liquidGeometry() {
  auto &db = MaterialDB::getInstance();
  const int water = db.getId("Water"), oil = db.getId("Oil");
  std::vector<Particle> grid(8 * 6);
  grid[2 * 8 + 2] = liquid(water, .2f);
  grid[2 * 8 + 3] = liquid(water, .7f);
  grid[2 * 8 + 4] = liquid(oil, .4f);
  grid[2 * 8 + 4].color = sf::Color(90, 60, 20);
  grid[3 * 8 + 2] = liquid(db.getId("Sand"), 1);
  SurfaceRenderer renderer;
  for (int quality : {0, 1, 2})
    for (float light : {.01f, .7f, 1.5f, 3.f}) {
      renderer.buildLiquids(grid, 8, 6, quality, light);
      assert(renderer.stats().liquidCells == 3);
      const auto &vertices = renderer.liquidVertices();
      assert(vertices.size() == 18);
      assert(std::abs(area(vertices) - 3.0) < 1e-6);
      assert(renderer.liquidHighlights().empty());
      const auto &pixels = renderer.liquidRgbaPixels();
      assert(pixels.size() == grid.size() * 4);
      for (const auto &vertex : vertices) {
        assert(std::isfinite(vertex.x) && std::isfinite(vertex.y));
        assert(vertex.x == std::floor(vertex.x) && vertex.y == std::floor(vertex.y));
      }
      for (int cell = 0; cell < 3; ++cell) {
        for (int vertex = 1; vertex < 6; ++vertex) {
          const auto &a = vertices[cell * 6], &b = vertices[cell * 6 + vertex];
          assert(a.color.r == b.color.r && a.color.g == b.color.g && a.color.b == b.color.b &&
                 a.color.a == b.color.a);
        }
        const auto &reference = vertices[cell * 6].color;
        const auto offset = (2 * 8 + cell + 2) * 4;
        assert(pixels[offset] == reference.r && pixels[offset + 1] == reference.g &&
               pixels[offset + 2] == reference.b && pixels[offset + 3] == reference.a);
        assert(covered(vertices, cell + 2.01f, 2.01f));
        assert(covered(vertices, cell + 2.99f, 2.99f));
      }
      assert(!covered(vertices, 2.5f, 3.5f));
      assert(pixels[(3 * 8 + 2) * 4 + 3] == 0);
      assert(vertices.front().color.b != vertices[12].color.b);
      assert(grid[2 * 8 + 2].volume == .2f && grid[2 * 8 + 3].volume == .7f);
      assert(grid[2 * 8 + 2].matId == water && grid[2 * 8 + 4].matId == oil);
    }
  grid[2 * 8 + 3] = Particle{};
  renderer.buildLiquids(grid, 8, 6, 2);
  assert(std::abs(area(renderer.liquidVertices()) - 2.0) < 1e-6);
  assert(renderer.liquidRgbaPixels()[(2 * 8 + 3) * 4 + 3] == 0);
  grid[2 * 8 + 2].volume = 1e-8f;
  renderer.buildLiquids(grid, 8, 6, 2);
  assert(renderer.liquidVertices().front().color.a == 0);
  assert(renderer.liquidRgbaPixels()[(2 * 8 + 2) * 4 + 3] == 0);
  assert(grid[2 * 8 + 2].volume == 1e-8f);
  assert(!covered(renderer.liquidVertices(), 3.5f, 2.5f));
  renderer.buildLiquids({}, 8, 6, 2);
  assert(renderer.stats().liquidCells == 0 && renderer.liquidVertices().empty());
  assert(renderer.liquidRgbaPixels().empty());
}

void staticGeometry() {
  std::vector<Particle> grid(25);
  std::vector<unsigned char> mask(25, 0);
  for (int y = 1; y < 4; ++y)
    for (int x = 1; x < 4; ++x) {
      grid[y * 5 + x].color = sf::Color(100, 110, 120);
      mask[y * 5 + x] = 1;
    }
  SurfaceRenderer renderer;
  for (int quality : {0, 1, 2}) {
    renderer.buildStaticSolids(grid, 5, 5, mask, quality);
    assert(renderer.stats().staticCells == 8);
    assert(renderer.staticVertices().size() == 8 * 6);
    assert(std::abs(area(renderer.staticVertices()) - 8.0) < 1e-6);
    for (const auto &vertex : renderer.staticVertices()) {
      assert(vertex.x >= 1 && vertex.x <= 4);
      assert(vertex.y >= 1 && vertex.y <= 4);
      assert(vertex.x == std::floor(vertex.x) && vertex.y == std::floor(vertex.y));
    }
  }
  assert(mask[12] == 1);
}

void liquidOpticalCoverage() {
  auto &db = MaterialDB::getInstance();
  constexpr float volumes[] = {.004f, .02f, .125f, .25f, .5f, .75f, 1.f, 1.1f};
  for (const char *name : {"Water", "Saltwater", "Oil", "Lava", "Acid", "Resin", "Mud", "Fuel",
                           "Alkali", "MoltenMetal", "MoltenGlass"}) {
    const int material = db.getId(name);
    assert(material > 0);
    std::vector<Particle> grid(8 * 3);
    for (int x = 0; x < 8; ++x)
      grid[8 + x] = liquid(material, volumes[x]);
    SurfaceRenderer renderer;
    renderer.buildLiquids(grid, 8, 3, 2);
    const unsigned opacity =
        (material == db.getId("Water") || material == db.getId("Saltwater")) ? 208u : 237u;
    const auto &pixels = renderer.liquidRgbaPixels();
    const auto &vertices = renderer.liquidVertices();
    assert(renderer.stats().liquidCells == 8);
    assert(vertices.size() == 48 && std::abs(area(vertices) - 8.) < 1e-6);
    assert(renderer.liquidHighlights().empty());
    for (int x = 0; x < 8; ++x) {
      const unsigned expected = static_cast<unsigned>(opacity * std::clamp(volumes[x], 0.f, 1.f));
      assert(pixels[(8 + x) * 4 + 3] == expected);
      for (int v = 0; v < 6; ++v)
        assert(vertices[x * 6 + v].color.a == expected);
      assert(grid[8 + x].volume == volumes[x]);
      assert(pixels[x * 4 + 3] == 0 && pixels[(16 + x) * 4 + 3] == 0);
    }
    assert(pixels[8 * 4 + 3] == 0);
    assert(pixels[(8 + 3) * 4 + 3] == opacity / 4);
  }
}

void rigidGeometry() {
  SurfaceRenderer renderer;
  const float angle = .43f, c = std::cos(angle), s = std::sin(angle);
  SurfaceBodyCell first;
  first.x = 10;
  first.y = 12;
  first.angle = angle;
  first.color = sf::Color(130, 140, 150);
  first.exposedEdges = SurfaceRenderer::Top | SurfaceRenderer::Left;
  first.damage = .6f;
  SurfaceBodyCell second = first;
  second.x += c;
  second.y += s;
  renderer.buildBodies({first, second}, 2);
  const auto &vertices = renderer.bodyVertices();
  assert(vertices.size() == 12);
  assert(std::abs(area(vertices) - 2.0) < 1e-5);
  for (int cell = 0; cell < 2; ++cell) {
    for (int vertex = 0; vertex < 6; ++vertex) {
      const auto &v = vertices[cell * 6 + vertex];
      const auto &body = cell ? second : first;
      const float dx = v.x - body.x, dy = v.y - body.y;
      const float localX = dx * c + dy * s, localY = -dx * s + dy * c;
      assert(std::abs(std::abs(localX) - .5f) < 1e-5);
      assert(std::abs(std::abs(localY) - .5f) < 1e-5);
      assert(v.color.r == vertices[cell * 6].color.r);
    }
  }

  const auto &edgeA = vertices[1], &edgeB = vertices[2];
  assert(std::abs(edgeA.x - edgeB.x) > .01f && std::abs(edgeA.y - edgeB.y) > .01f);
  assert(std::abs(vertices[1].x - vertices[6].x) < 1e-5);
  assert(std::abs(vertices[1].y - vertices[6].y) < 1e-5);
  assert(std::abs(vertices[2].x - vertices[11].x) < 1e-5);
  assert(std::abs(vertices[2].y - vertices[11].y) < 1e-5);
  first.volume = .04f;
  renderer.buildBodies({first}, 2);
  assert(std::abs(area(renderer.bodyVertices()) - .04) < 1e-6);
  first.volume = 1e-8f;
  renderer.buildBodies({first}, 2);
  assert(area(renderer.bodyVertices()) < 2e-8);
  renderer.clear();
  assert(renderer.stats().triangles == 0);
}
}

int main() {
  MaterialDB::getInstance().loadMaterials("");
  liquidGeometry();
  liquidOpticalCoverage();
  staticGeometry();
  rigidGeometry();
  std::cout << "Pixel liquid cells are filled, grid aligned and preserve physical state; obstacles "
               "and rigid transforms passed\n";
}
