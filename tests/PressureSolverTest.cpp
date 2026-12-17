#include "PressureSolver.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>

void domain(int width, int height, bool barrier, bool sealed = false) {
  std::vector<PressureSolver::Row> rows;
  std::vector<float> diagonal(width * height), rhs(width * height), pressure(width * height),
      exact(width * height);
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x)
      exact[y * width + x] = sealed ? std::cos((x + .5f) * 3.1415926536f / width) *
                                          std::cos((y + .5f) * 3.1415926536f / height)
                                    : std::sin((x + .5f) * 3.1415926536f / width) *
                                          std::sin((y + .5f) * 3.1415926536f / height);
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const int i = y * width + x;
      PressureSolver::Row row{};
      row.index = i;
      diagonal[i] = 4;
      auto add = [&](int xx, int yy) {
        if (xx < 0 || yy < 0 || xx >= width || yy >= height) {
          if (sealed)
            diagonal[i] -= 1;
          return;
        }
        if (barrier && ((x < width / 2) != (xx < width / 2))) {
          diagonal[i] -= 1;
          return;
        }
        row.neighbor[row.count] = yy * width + xx;
        row.weight[row.count++] = 1;
      };
      add(x - 1, y);
      add(x + 1, y);
      add(x, y - 1);
      add(x, y + 1);
      rhs[i] = diagonal[i] * exact[i];
      for (int j = 0; j < row.count; ++j)
        rhs[i] -= row.weight[j] * exact[row.neighbor[j]];
      rows.push_back(row);
    }
  PressureSolver solver;
  const int iterations = solver.solve(width, rows, diagonal, rhs, pressure);
  double norm = 0, rhsNorm = 0, error = 0, solutionNorm = 0;
  double gauge = 0;
  if (sealed) {
    for (std::size_t i = 0; i < pressure.size(); ++i)
      gauge += pressure[i] - exact[i];
    gauge /= pressure.size();
  }
  for (const auto &row : rows) {
    double residual = rhs[row.index] - diagonal[row.index] * pressure[row.index];
    for (int j = 0; j < row.count; ++j)
      residual += row.weight[j] * pressure[row.neighbor[j]];
    norm += residual * residual;
    rhsNorm += rhs[row.index] * rhs[row.index];
    const double difference = pressure[row.index] - exact[row.index] - gauge;
    error += difference * difference;
    solutionNorm += exact[row.index] * exact[row.index];
  }
  std::cout << width << 'x' << height << " barrier=" << barrier << " iterations=" << iterations
            << " residual=" << std::sqrt(norm / rhsNorm)
            << " error=" << std::sqrt(error / solutionNorm) << '\n';
  assert(std::sqrt(norm / rhsNorm) < 3e-4);
  assert(std::sqrt(error / solutionNorm) < .002);
  std::fill(rhs.begin(), rhs.end(), 0);
  std::fill(pressure.begin(), pressure.end(), 0);
  solver.solve(width, rows, diagonal, rhs, pressure);
  for (float value : pressure)
    assert(value == 0);
}
void sparseReuse() {
  PressureSolver solver;
  for (const auto size : {std::pair<int, int>{19, 13}, {53, 37}, {19, 13}}) {
    const int width = size.first, height = size.second, count = width * height;
    std::vector<unsigned char> active(count);
    std::vector<float> diagonal(count), rhs(count), pressure(count, 9), exact(count);
    std::vector<PressureSolver::Row> rows;
    for (int i = 0; i < count; ++i) {
      const int x = i % width, y = i / width;
      active[i] = (x % 7 != 3 && ((x / 4 + y / 3) % 9) != 0);
      exact[i] = .2f + std::sin(x * .13f) * std::cos(y * .17f);
      if (active[i])
        pressure[i] = 0;
    }
    for (int i = 0; i < count; ++i)
      if (active[i]) {
        PressureSolver::Row row{};
        row.index = i;
        const int x = i % width, y = i / width;
        auto add = [&](int xx, int yy) {
          if (xx < 0 || yy < 0 || xx >= width || yy >= height || !active[yy * width + xx]) {
            diagonal[i] += 1;
            return;
          }
          const int neighbor = yy * width + xx;
          const float weight = .5f + ((i + neighbor) % 7) * .125f;
          diagonal[i] += weight;
          row.neighbor[row.count] = neighbor;
          row.weight[row.count++] = weight;
        };
        add(x - 1, y);
        add(x + 1, y);
        add(x, y - 1);
        add(x, y + 1);
        rhs[i] = diagonal[i] * exact[i];
        for (int edge = 0; edge < row.count; ++edge)
          rhs[i] -= row.weight[edge] * exact[row.neighbor[edge]];
        rows.push_back(row);
      }
    solver.solve(width, rows, diagonal, rhs, pressure);
    double residualNorm = 0, rhsNorm = 0, error = 0, exactNorm = 0;
    for (const auto &row : rows) {
      double residual = rhs[row.index] - diagonal[row.index] * pressure[row.index];
      for (int edge = 0; edge < row.count; ++edge)
        residual += row.weight[edge] * pressure[row.neighbor[edge]];
      residualNorm += residual * residual;
      rhsNorm += static_cast<double>(rhs[row.index]) * rhs[row.index];
      const double difference = pressure[row.index] - exact[row.index];
      error += difference * difference;
      exactNorm += static_cast<double>(exact[row.index]) * exact[row.index];
    }
    assert(std::sqrt(residualNorm / rhsNorm) < 3e-4);
    assert(std::sqrt(error / exactNorm) < .002);
    for (int i = 0; i < count; ++i)
      if (!active[i])
        assert(pressure[i] == 9);
  }
}
int main() {
  domain(8, 8, false);
  domain(32, 32, false);
  domain(128, 96, false);
  domain(128, 96, true);
  domain(32, 32, false, true);
  sparseReuse();
  std::cout
      << "Pressure residual, analytic solution, disconnected chambers and zero forcing passed\n";
}
