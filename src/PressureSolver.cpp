#include "PressureSolver.h"
#include <algorithm>
#include <cmath>

float PressureSolver::product(int i, const std::vector<float> &value) const {
  const auto &row = matrix_[i];
  return row.diagonal * value[i] - row.left * value[row.leftIndex] -
         row.right * value[row.rightIndex] - row.up * value[row.upIndex] -
         row.down * value[row.downIndex];
}

void PressureSolver::build(int width, const std::vector<Row> &rows,
                           const std::vector<float> &diagonal) {
  const int n = static_cast<int>(rows.size());

  rowMap_.resize(diagonal.size());
  matrix_.resize(n + 1);
  matrix_[n] = Stencil{};
  lower_.resize(n + 1);
  upper_.resize(n + 1);
  lower_[n] = Lower{};
  upper_[n] = Upper{};
  for (int i = 0; i < n; ++i)
    rowMap_[rows[i].index] = i;
  for (int i = 0; i < n; ++i) {
    const auto &source = rows[i];
    Stencil row;
    row.diagonal = diagonal[source.index];
    row.leftIndex = row.rightIndex = row.upIndex = row.downIndex = n;
    for (int edge = 0; edge < source.count; ++edge)
      if (source.weight[edge] > 0) {
        const int offset = source.neighbor[edge] - source.index;
        const int neighbor = rowMap_[source.neighbor[edge]];
        if (offset == -1) {
          row.leftIndex = neighbor;
          row.left = source.weight[edge];
        } else if (offset == 1) {
          row.rightIndex = neighbor;
          row.right = source.weight[edge];
        } else if (offset == -width) {
          row.upIndex = neighbor;
          row.up = source.weight[edge];
        } else {
          row.downIndex = neighbor;
          row.down = source.weight[edge];
        }
      }
    matrix_[i] = row;
  }
  for (int i = 0; i < n; ++i) {
    const auto &row = matrix_[i];
    const auto &left = matrix_[row.leftIndex], &up = matrix_[row.upIndex];
    float pivot =
        row.diagonal - row.left * (row.left + .97f * left.down) * upper_[row.leftIndex].inverse;
    pivot -= row.up * (row.up + .97f * up.right) * upper_[row.upIndex].inverse;

    if (pivot < row.diagonal * .25f)
      pivot = row.diagonal;
    lower_[i] = {row.leftIndex, row.upIndex, row.left * upper_[row.leftIndex].inverse,
                 row.up * upper_[row.upIndex].inverse};
    upper_[i] = {row.rightIndex, row.downIndex, row.right, row.down, pivot > 0 ? 1 / pivot : 0};
  }
}

void PressureSolver::precondition() {
  const int n = static_cast<int>(matrix_.size()) - 1;
  preconditioned_[n] = 0;
  float previous = 0;
  for (int i = 0; i < n; ++i) {
    const auto &row = lower_[i];
    const float left = row.leftIndex == i - 1 ? previous : preconditioned_[row.leftIndex];
    previous = residual_[i] + row.left * left + row.up * preconditioned_[row.upIndex];
    preconditioned_[i] = previous;
  }
  previous = 0;
  for (int i = n - 1; i >= 0; --i) {
    const auto &row = upper_[i];
    const float right = row.rightIndex == i + 1 ? previous : preconditioned_[row.rightIndex];
    previous =
        (preconditioned_[i] + row.right * right + row.down * preconditioned_[row.downIndex]) *
        row.inverse;
    preconditioned_[i] = previous;
  }
}

int PressureSolver::solve(int width, const std::vector<Row> &rows,
                          const std::vector<float> &diagonal, const std::vector<float> &rhs,
                          std::vector<float> &pressure) {
  int gpuIterations = 0;
  if (backend_ && backend_->solve(width, rows, diagonal, rhs, pressure, gpuIterations))
    return gpuIterations;
  if (rows.empty())
    return 0;
  build(width, rows, diagonal);
  const int n = static_cast<int>(rows.size());
  residual_.resize(n + 1);
  direction_.resize(n + 1);
  product_.resize(n + 1);
  preconditioned_.resize(n + 1);
  solution_.resize(n + 1);
  residual_[n] = direction_[n] = product_[n] = preconditioned_[n] = solution_[n] = 0;
  double rhsNorm = 0;
  for (int i = 0; i < n; ++i) {
    solution_[i] = pressure[rows[i].index];
    rhsNorm += static_cast<double>(rhs[rows[i].index]) * rhs[rows[i].index];
  }
  double initialNorm = 0;
  for (int i = 0; i < n; ++i) {
    residual_[i] = rhs[rows[i].index] - product(i, solution_);
    initialNorm += static_cast<double>(residual_[i]) * residual_[i];
  }
  if (initialNorm <= std::max(1e-12, rhsNorm * 1e-8))
    return 0;
  precondition();
  double rz = 0;
  for (int i = 0; i < n; ++i) {
    direction_[i] = preconditioned_[i];
    rz += static_cast<double>(residual_[i]) * preconditioned_[i];
  }
  int iterations = 0;
  while (iterations < 48 && rz > 1e-18) {
    double denominator = 0;
    for (int i = 0; i < n; ++i) {
      product_[i] = product(i, direction_);
      denominator += static_cast<double>(direction_[i]) * product_[i];
    }
    if (denominator <= 1e-30)
      break;
    const float alpha = static_cast<float>(rz / denominator);
    double norm = 0;
    for (int i = 0; i < n; ++i) {
      solution_[i] += alpha * direction_[i];
      residual_[i] -= alpha * product_[i];
      norm += static_cast<double>(residual_[i]) * residual_[i];
    }
    ++iterations;
    if (norm <= std::max(1e-12, rhsNorm * 1e-8))
      break;
    precondition();
    double next = 0;
    for (int i = 0; i < n; ++i)
      next += static_cast<double>(residual_[i]) * preconditioned_[i];
    const float beta = static_cast<float>(next / rz);
    for (int i = 0; i < n; ++i)
      direction_[i] = preconditioned_[i] + beta * direction_[i];
    rz = next;
  }
  for (int i = 0; i < n; ++i)
    pressure[rows[i].index] = solution_[i];
  return iterations;
}
