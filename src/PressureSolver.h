#pragma once
#include <array>
#include <vector>
#include <memory>
#include <cstdint>

class PressureSolver {
public:
  struct Row {
    int index, count;
    std::array<int, 4> neighbor;
    std::array<float, 4> weight;
  };
  struct ComputeStats {
    bool supported = false;
    std::uint64_t gpuSolves = 0, failures = 0;
    std::size_t bufferBytes = 0;
    double totalMs = 0, packingMs = 0, uploadMs = 0, computeMs = 0, readbackMs = 0,
           relativeResidual = 0;
    int iterations = 0;
  };
  class Backend {
  public:
    virtual ~Backend() = default;

    virtual bool solve(int width, const std::vector<Row> &rows, const std::vector<float> &diagonal,
                       const std::vector<float> &rhs, std::vector<float> &pressure,
                       int &iterations) = 0;
    virtual const ComputeStats &stats() const = 0;
  };
  void setBackend(std::shared_ptr<Backend> backend) { backend_ = std::move(backend); }
  const ComputeStats &computeStats() const {
    static const ComputeStats empty;
    return backend_ ? backend_->stats() : empty;
  }
  int solve(int width, const std::vector<Row> &rows, const std::vector<float> &diagonal,
            const std::vector<float> &rhs, std::vector<float> &pressure);

private:
  std::shared_ptr<Backend> backend_;
  struct Stencil {
    int leftIndex = 0, rightIndex = 0, upIndex = 0, downIndex = 0;
    float diagonal = 0, left = 0, right = 0, up = 0, down = 0;
  };
  struct Lower {
    int leftIndex = 0, upIndex = 0;
    float left = 0, up = 0;
  };
  struct Upper {
    int rightIndex = 0, downIndex = 0;
    float right = 0, down = 0, inverse = 0;
  };
  std::vector<int> rowMap_;
  std::vector<Stencil> matrix_;
  std::vector<Lower> lower_;
  std::vector<Upper> upper_;
  std::vector<float> residual_, direction_, product_, preconditioned_, solution_;
  void build(int width, const std::vector<Row> &, const std::vector<float> &);
  void precondition();
  float product(int, const std::vector<float> &) const;
};
