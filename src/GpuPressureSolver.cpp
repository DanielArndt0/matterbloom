#include "GpuPressureSolver.h"
#include "GpuPressureKernels.h"
#include <SFML/Window/Context.hpp>
#include <SFML/OpenGL.hpp>
#include <GL/glext.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace {
using Clock = std::chrono::steady_clock;
double milliseconds(Clock::time_point a, Clock::time_point b) {
  return std::chrono::duration<double, std::milli>(b - a).count();
}
#define GPU_FUNCTIONS(X)                                                                         \
  X(PFNGLCREATESHADERPROC, glCreateShader)                                                       \
  X(PFNGLSHADERSOURCEPROC, glShaderSource)                                                       \
  X(PFNGLCOMPILESHADERPROC, glCompileShader)                                                     \
  X(PFNGLGETSHADERIVPROC, glGetShaderiv)                                                         \
  X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog)                                               \
  X(PFNGLDELETESHADERPROC, glDeleteShader)                                                       \
  X(PFNGLCREATEPROGRAMPROC, glCreateProgram)                                                     \
  X(PFNGLATTACHSHADERPROC, glAttachShader)                                                       \
  X(PFNGLLINKPROGRAMPROC, glLinkProgram)                                                         \
  X(PFNGLGETPROGRAMIVPROC, glGetProgramiv)                                                       \
  X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog)                                             \
  X(PFNGLDELETEPROGRAMPROC, glDeleteProgram)                                                     \
  X(PFNGLUSEPROGRAMPROC, glUseProgram)                                                           \
  X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation)                                           \
  X(PFNGLUNIFORM1UIPROC, glUniform1ui)                                                           \
  X(PFNGLGENBUFFERSPROC, glGenBuffers)                                                           \
  X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers)                                                     \
  X(PFNGLBINDBUFFERPROC, glBindBuffer)                                                           \
  X(PFNGLBUFFERDATAPROC, glBufferData)                                                           \
  X(PFNGLBUFFERSUBDATAPROC, glBufferSubData)                                                     \
  X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase)                                                   \
  X(PFNGLGETBUFFERSUBDATAPROC, glGetBufferSubData)                                               \
  X(PFNGLDISPATCHCOMPUTEPROC, glDispatchCompute)                                                 \
  X(PFNGLMEMORYBARRIERPROC, glMemoryBarrier)                                                     \
  X(PFNGLGETINTEGERI_VPROC, glGetIntegeri_v)
struct Api {
#define DECLARE(type, name) type name = nullptr;
  GPU_FUNCTIONS(DECLARE)
#undef DECLARE
  Api() {
#define LOAD(type, name)                                                                           \
  name = reinterpret_cast<type>(sf::Context::getFunction(#name));                                  \
  if (!name)                                                                                       \
    throw std::runtime_error(#name);
    GPU_FUNCTIONS(LOAD)
#undef LOAD
  }
};
struct StateGuard {
  Api &api;
  GLint program = 0, storage = 0;
  std::array<GLint, 9> indexed{};
  explicit StateGuard(Api &a) : api(a) {
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING, &storage);
    for (unsigned i = 0; i < indexed.size(); ++i)
      api.glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, i, &indexed[i]);
  }
  ~StateGuard() {
    for (unsigned i = 0; i < indexed.size(); ++i)
      api.glBindBufferBase(GL_SHADER_STORAGE_BUFFER, i, indexed[i]);
    api.glBindBuffer(GL_SHADER_STORAGE_BUFFER, storage);
    api.glUseProgram(program);
  }
};
struct MatrixCell {
  float diagonal = 0, right = 0, down = 0, pad = 0;
};
struct Global {
  float rz = 0, rhsNorm = 0, alpha = 0, beta = 0, residualNorm = 0;
  int done = 0, iterations = 0, pad = 0;
};
struct Program {
  GLuint id = 0;
  GLint width = -1, height = -1, coarseWidth = -1, coarseHeight = -1, mode = -1, groups = -1,
        initialize = -1;
};
class GpuPressure final : public PressureSolver::Backend {
  struct Level {
    int w = 0, h = 0;
    std::size_t capacity = 0;
    std::array<GLuint, 4> buffer{};
  };
  std::unique_ptr<Api> api_;
  std::uint64_t context_ = 0;
  std::size_t minimumRows_;
  PressureSolver::ComputeStats stats_;
  Program mg_, cg_;
  std::vector<Level> levels_;
  std::size_t levelCount_ = 0, vectorCapacity_ = 0;
  std::array<GLuint, 8> vectors_{};
  std::vector<MatrixCell> matrix_;
  std::vector<float> rhs_, initial_, candidate_;
  bool broken_ = false;
  int cooldown_ = 0;
  Program compile(const char *source) {
    auto &gl = *api_;
    const GLuint shader = gl.glCreateShader(GL_COMPUTE_SHADER);
    gl.glShaderSource(shader, 1, &source, nullptr);
    gl.glCompileShader(shader);
    GLint okay = 0;
    gl.glGetShaderiv(shader, GL_COMPILE_STATUS, &okay);
    char log[8192]{};
    if (!okay) {
      gl.glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
      gl.glDeleteShader(shader);
      throw std::runtime_error(log);
    }
    Program result;
    result.id = gl.glCreateProgram();
    gl.glAttachShader(result.id, shader);
    gl.glLinkProgram(result.id);
    gl.glDeleteShader(shader);
    gl.glGetProgramiv(result.id, GL_LINK_STATUS, &okay);
    if (!okay) {
      gl.glGetProgramInfoLog(result.id, sizeof(log), nullptr, log);
      gl.glDeleteProgram(result.id);
      throw std::runtime_error(log);
    }
    result.width = gl.glGetUniformLocation(result.id, "width");
    result.height = gl.glGetUniformLocation(result.id, "height");
    result.coarseWidth = gl.glGetUniformLocation(result.id, "coarseWidth");
    result.coarseHeight = gl.glGetUniformLocation(result.id, "coarseHeight");
    result.mode = gl.glGetUniformLocation(result.id, "mode");
    result.groups = gl.glGetUniformLocation(result.id, "groups");
    result.initialize = gl.glGetUniformLocation(result.id, "initializeDirection");
    return result;
  }
  void allocate(GLuint buffer, std::size_t bytes, const void *data = nullptr) {
    api_->glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
    api_->glBufferData(GL_SHADER_STORAGE_BUFFER, bytes, data, GL_DYNAMIC_DRAW);
    if (glGetError() != GL_NO_ERROR)
      throw std::runtime_error("GPU pressure buffer allocation failed");
  }
  void upload(GLuint buffer, std::size_t bytes, const void *data) {
    api_->glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
    api_->glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, bytes, data);
  }
  void bind(unsigned binding, GLuint buffer) {
    api_->glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding, buffer);
  }
  void dispatch(const Program &p, int mode, int count) {
    api_->glUniform1ui(p.mode, mode);
    api_->glDispatchCompute((count + 127) / 128, 1, 1);
    api_->glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
  }
  void dimensions(const Program &p, int w, int h) {
    api_->glUseProgram(p.id);
    api_->glUniform1ui(p.width, w);
    api_->glUniform1ui(p.height, h);
  }
  void releaseLevels() {
    for (auto &level : levels_)
      api_->glDeleteBuffers(level.buffer.size(), level.buffer.data());
    levels_.clear();
  }
  void resize(int w, int h) {
    if (!levels_.empty() && levels_[0].w == w && levels_[0].h == h)
      return;
    levelCount_ = 0;
    for (;;) {
      if (levelCount_ == levels_.size()) {
        Level level;
        api_->glGenBuffers(level.buffer.size(), level.buffer.data());
        levels_.push_back(level);
      }
      auto &level = levels_[levelCount_++];
      level.w = w;
      level.h = h;
      const auto required = static_cast<std::size_t>(w) * h;
      if (required > level.capacity) {
        level.capacity = std::max(required, level.capacity + level.capacity / 2);
        for (int b = 0; b < 4; ++b)
          allocate(level.buffer[b], level.capacity * (b == 0 ? sizeof(MatrixCell) : sizeof(float)));
      }
      if (required <= 64)
        break;
      w = (w + 1) / 2;
      h = (h + 1) / 2;
    }
    const auto count = static_cast<std::size_t>(levels_[0].w) * levels_[0].h;
    if (count > vectorCapacity_) {
      vectorCapacity_ = std::max(count, vectorCapacity_ + vectorCapacity_ / 2);
      for (int b = 0; b < 8; ++b)
        allocate(vectors_[b], b == 6   ? ((vectorCapacity_ + 127) / 128) * 16
                              : b == 7 ? sizeof(Global)
                              : b == 4 ? 4096 * sizeof(float)
                                       : vectorCapacity_ * sizeof(float));
    }
    matrix_.resize(count);
    rhs_.resize(count);
    initial_.resize(count);
    candidate_.resize(count);
    stats_.bufferBytes = vectorCapacity_ * 5 * sizeof(float) +
                         ((vectorCapacity_ + 127) / 128) * 16 + 4096 * sizeof(float) +
                         sizeof(Global);
    for (const auto &level : levels_)
      stats_.bufferBytes += level.capacity * (sizeof(MatrixCell) + 3 * sizeof(float));
  }
  void mgBindings(std::size_t index, GLuint rhs, GLuint solution) {
    const auto &level = levels_[index];
    dimensions(mg_, level.w, level.h);
    bind(0, level.buffer[0]);
    bind(1, rhs);
    bind(2, solution);
    bind(3, level.buffer[3]);
    const auto &coarse = levels_[std::min(index + 1, levelCount_ - 1)];
    api_->glUniform1ui(mg_.coarseWidth, coarse.w);
    api_->glUniform1ui(mg_.coarseHeight, coarse.h);
    bind(4, coarse.buffer[0]);
    bind(5, coarse.buffer[1]);
    bind(6, coarse.buffer[2]);
    bind(7, vectors_[4]);
    bind(8, vectors_[7]);
  }
  void smooth(std::size_t index, GLuint rhs, GLuint solution, int passes) {
    const auto &level = levels_[index];
    mgBindings(index, rhs, solution);
    for (int pass = 0; pass < passes; ++pass) {
      bind(2, pass % 2 ? level.buffer[3] : solution);
      bind(3, pass % 2 ? solution : level.buffer[3]);
      dispatch(mg_, 1, level.w * level.h);
    }
  }
  void cycle(std::size_t index, GLuint rhs, GLuint solution) {
    const auto &level = levels_[index];
    if (index + 1 == levelCount_) {
      mgBindings(index, rhs, solution);
      dispatch(mg_, 7, 1);
      return;
    }
    smooth(index, rhs, solution, 2);
    mgBindings(index, rhs, solution);
    const auto &coarse = levels_[index + 1];
    dispatch(mg_, 3, coarse.w * coarse.h);
    cycle(index + 1, coarse.buffer[1], coarse.buffer[2]);
    mgBindings(index, rhs, solution);
    dispatch(mg_, 4, level.w * level.h);
    smooth(index, rhs, solution, 2);
  }
  void cgBindings() {
    const auto &fine = levels_[0];
    dimensions(cg_, fine.w, fine.h);
    bind(0, fine.buffer[0]);
    bind(1, vectors_[0]);
    bind(2, vectors_[1]);
    bind(3, vectors_[2]);
    bind(4, vectors_[3]);
    bind(5, fine.buffer[2]);
    bind(6, vectors_[5]);
    bind(7, vectors_[6]);
    bind(8, vectors_[7]);
    api_->glUniform1ui(cg_.groups, (fine.w * fine.h + 127) / 128);
  }
  void precondition(bool initial) {
    const auto &fine = levels_[0];
    mgBindings(0, vectors_[1], fine.buffer[2]);
    dispatch(mg_, 0, fine.w * fine.h);
    cycle(0, vectors_[1], fine.buffer[2]);
    cgBindings();
    api_->glUniform1ui(cg_.initialize, initial ? 1 : 0);
    dispatch(cg_, 6, fine.w * fine.h);
    dispatch(cg_, 7, 1);
    dispatch(cg_, 8, fine.w * fine.h);
  }
  Global status() {
    api_->glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    Global result;
    api_->glBindBuffer(GL_SHADER_STORAGE_BUFFER, vectors_[7]);
    api_->glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(result), &result);
    return result;
  }

public:
  explicit GpuPressure(std::size_t minimum) : minimumRows_(minimum) {
    try {
      const char *version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
      int major = 0, minor = 0;
      if (!version || std::sscanf(version, "%d.%d", &major, &minor) != 2 || major < 4 ||
          (major == 4 && minor < 3))
        return;
      GLint blocks = 0, bindings = 0;
      glGetIntegerv(GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS, &blocks);
      glGetIntegerv(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS, &bindings);
      if (blocks < 9 || bindings < 9)
        return;
      context_ = sf::Context::getActiveContextId();
      if (!context_)
        return;
      api_ = std::make_unique<Api>();
      StateGuard restore(*api_);
      mg_ = compile(GpuPressureKernels::multigrid);
      cg_ = compile(GpuPressureKernels::pcg);
      api_->glGenBuffers(vectors_.size(), vectors_.data());
      stats_.supported = true;
    } catch (const std::exception &e) {
      broken_ = true;
      std::cerr << "GPU pressure unavailable: " << e.what() << '\n';
    }
  }
  ~GpuPressure() override {
    if (!api_)
      return;
    std::unique_ptr<sf::Context> cleanup;
    if (!sf::Context::getActiveContextId())
      cleanup = std::make_unique<sf::Context>(sf::ContextSettings(0, 0, 0, 4, 3), 1, 1);
    StateGuard restore(*api_);
    releaseLevels();
    api_->glDeleteBuffers(vectors_.size(), vectors_.data());
    if (mg_.id)
      api_->glDeleteProgram(mg_.id);
    if (cg_.id)
      api_->glDeleteProgram(cg_.id);
  }
  const PressureSolver::ComputeStats &stats() const override { return stats_; }
  bool solve(int width, const std::vector<PressureSolver::Row> &rows,
             const std::vector<float> &diagonal, const std::vector<float> &rhs,
             std::vector<float> &pressure, int &iterations) override {
    stats_.totalMs = stats_.packingMs = stats_.uploadMs = stats_.computeMs = stats_.readbackMs = 0;
    if (!stats_.supported || broken_ || rows.empty() || rows.size() < minimumRows_ ||
        sf::Context::getActiveContextId() != context_)
      return false;
    if (width <= 0 || diagonal.size() % width || rhs.size() < diagonal.size() ||
        pressure.size() < diagonal.size())
      return false;
    if (cooldown_ > 0) {
      --cooldown_;
      return false;
    }
    const auto start = Clock::now();
    try {
      StateGuard restore(*api_);
      int left = width, right = 0, top = static_cast<int>(diagonal.size()) / width, bottom = 0;
      for (const auto &row : rows) {
        if (row.index < 0 || static_cast<std::size_t>(row.index) >= diagonal.size() ||
            row.count < 0 || row.count > 4)
          return false;
        left = std::min(left, row.index % width);
        right = std::max(right, row.index % width);
        top = std::min(top, row.index / width);
        bottom = std::max(bottom, row.index / width);
      }
      const int w = right - left + 1, h = bottom - top + 1;
      if (static_cast<std::size_t>(w) * h > rows.size() * 4)
        return false;
      resize(w, h);
      std::fill(matrix_.begin(), matrix_.end(), MatrixCell{});
      std::fill(rhs_.begin(), rhs_.end(), 0);
      std::fill(initial_.begin(), initial_.end(), 0);
      auto local = [&](int index) { return (index / width - top) * w + index % width - left; };
      double rhsNorm = 0, maximumPressure = 0, maximumRow = 0;
      for (const auto &row : rows) {
        const int index = local(row.index);
        auto &cell = matrix_[index];
        cell.diagonal = diagonal[row.index];
        rhs_[index] = rhs[row.index];
        initial_[index] = pressure[row.index];
        rhsNorm += static_cast<double>(rhs_[index]) * rhs_[index];
        if (!std::isfinite(cell.diagonal) || !std::isfinite(rhs_[index]) ||
            !std::isfinite(initial_[index]))
          return false;
        maximumPressure = std::max(maximumPressure, std::abs(static_cast<double>(initial_[index])));
        double rowMagnitude = cell.diagonal;
        for (int edge = 0; edge < row.count; ++edge) {
          if (row.neighbor[edge] < 0 ||
              static_cast<std::size_t>(row.neighbor[edge]) >= diagonal.size() ||
              !std::isfinite(row.weight[edge]) || row.weight[edge] < 0)
            return false;
          if (row.weight[edge] == 0)
            continue;
          const int nx = row.neighbor[edge] % width, ny = row.neighbor[edge] / width;
          if (nx < left || nx > right || ny < top || ny > bottom ||
              std::abs(nx - row.index % width) + std::abs(ny - row.index / width) != 1)
            return false;
          rowMagnitude += row.weight[edge];
          const int offset = row.neighbor[edge] - row.index;
          if (offset == 1 && ny == row.index / width)
            cell.right = row.weight[edge];
          else if (offset == width)
            cell.down = row.weight[edge];
          else if (offset != -1 && offset != -width)
            return false;
        }
        maximumRow = std::max(maximumRow, rowMagnitude);
      }
      if (maximumPressure * maximumRow * std::numeric_limits<float>::epsilon() >
          std::max(1e-6, std::sqrt(rhsNorm / rows.size()) * .01))
        std::fill(initial_.begin(), initial_.end(), 0);
      const auto packed = Clock::now();
      upload(levels_[0].buffer[0], matrix_.size() * sizeof(MatrixCell), matrix_.data());
      upload(vectors_[0], initial_.size() * sizeof(float), initial_.data());
      upload(vectors_[5], rhs_.size() * sizeof(float), rhs_.data());
      Global state;
      upload(vectors_[7], sizeof(state), &state);
      if (glGetError() != GL_NO_ERROR)
        throw std::runtime_error("GPU pressure upload failed");
      for (std::size_t index = 0; index + 1 < levelCount_; ++index) {
        mgBindings(index, levels_[index].buffer[1], levels_[index].buffer[2]);
        const auto &coarse = levels_[index + 1];
        dispatch(mg_, 5, coarse.w * coarse.h);
      }
      mgBindings(levelCount_ - 1, levels_[levelCount_ - 1].buffer[1],
                 levels_[levelCount_ - 1].buffer[2]);
      dispatch(mg_, 6, 1);
      const auto uploaded = Clock::now();
      cgBindings();
      dispatch(cg_, 0, w * h);
      dispatch(cg_, 1, 1);
      state = status();
      if (state.done == 0)
        precondition(true);
      for (int iteration = 0; iteration < 128 && state.done == 0; ++iteration) {
        cgBindings();
        dispatch(cg_, 2, w * h);
        dispatch(cg_, 3, 1);
        dispatch(cg_, 4, w * h);
        dispatch(cg_, 5, 1);
        if ((iteration + 1) % 4 == 0 || iteration + 1 == 128)
          state = status();
        if (state.done == 0 && iteration + 1 < 128)
          precondition(false);
      }
      const auto computed = Clock::now();
      api_->glBindBuffer(GL_SHADER_STORAGE_BUFFER, vectors_[0]);
      api_->glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
      api_->glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, candidate_.size() * sizeof(float),
                               candidate_.data());
      double norm = 0, roundoffNorm = 0;
      bool finite = true;
      for (const auto &row : rows) {
        const int index = local(row.index);
        const double value = candidate_[index];
        finite &= std::isfinite(value);
        double residual = static_cast<double>(diagonal[row.index]) * value - rhs[row.index];
        double magnitude = std::abs(static_cast<double>(diagonal[row.index]) * value);
        for (int edge = 0; edge < row.count; ++edge) {
          if (row.weight[edge] == 0)
            continue;
          const double term =
              static_cast<double>(row.weight[edge]) * candidate_[local(row.neighbor[edge])];
          residual -= term;
          magnitude += std::abs(term);
        }
        const double roundoff = std::numeric_limits<float>::epsilon() * magnitude;
        roundoffNorm += roundoff * roundoff;
        norm += residual * residual;
      }
      const auto end = Clock::now();
      stats_.packingMs = milliseconds(start, packed);
      stats_.uploadMs = milliseconds(packed, uploaded);
      stats_.computeMs = milliseconds(uploaded, computed);
      stats_.readbackMs = milliseconds(computed, end);
      stats_.totalMs = milliseconds(start, end);
      stats_.relativeResidual = std::sqrt(norm / std::max(1e-30, rhsNorm));
      stats_.iterations = state.iterations;

      const double allowedNorm =
          std::min(std::max(1e-12, rhsNorm * 1e-8) + roundoffNorm, std::max(1e-12, rhsNorm * 1e-6));
      if (state.done != 1 || !finite || norm > allowedNorm) {
        ++stats_.failures;
        cooldown_ = 8;
        return false;
      }
      for (const auto &row : rows)
        pressure[row.index] = candidate_[local(row.index)];
      stats_.readbackMs = milliseconds(computed, Clock::now());
      stats_.totalMs = milliseconds(start, Clock::now());
      iterations = state.iterations;
      ++stats_.gpuSolves;
      return true;
    } catch (const std::exception &e) {
      stats_.totalMs = milliseconds(start, Clock::now());
      ++stats_.failures;
      broken_ = true;
      std::cerr << "GPU pressure failed, using CPU: " << e.what() << '\n';
      return false;
    }
  }
};
}

std::shared_ptr<PressureSolver::Backend> createGpuPressureBackend(std::size_t minimumRows) {
  return std::make_shared<GpuPressure>(minimumRows);
}

bool checkGpuPressure(std::string &report) {
  auto backend = createGpuPressureBackend(0);
  std::ostringstream output;
  bool okay = backend->stats().supported;
  const std::array<std::pair<int, int>, 8> sizes{
      {{32, 32}, {128, 96}, {256, 192}, {32, 32}, {53, 37}, {19, 13}, {32, 32}, {32, 32}}};
  for (std::size_t scene = 0; scene < sizes.size(); ++scene) {
    const auto size = sizes[scene];
    const bool sealed = scene == 3 || scene == 6, holes = scene == 4, barrier = scene == 5;
    const int w = size.first, h = size.second, n = w * h;
    std::vector<PressureSolver::Row> rows;
    std::vector<float> diagonal(n), rhs(n), pressure(n, 9), exact(n);
    std::vector<unsigned char> active(n, 1);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const int index = y * w + x;
        active[index] = !holes || (x % 7 != 3 && ((x / 4 + y / 3) % 9) != 0);
        exact[index] =
            sealed
                ? std::cos((x + .5f) * 3.1415926536f / w) * std::cos((y + .5f) * 3.1415926536f / h)
                : std::sin((x + .5f) * 3.1415926536f / w) * std::sin((y + .5f) * 3.1415926536f / h);
        if (active[index])
          pressure[index] = scene >= 6 ? 1e12f : 0;
      }
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const int index = y * w + x;
        PressureSolver::Row row{};
        row.index = index;
        if (!active[index])
          continue;
        auto add = [&](int xx, int yy) {
          if (barrier && xx >= 0 && xx < w && ((x < w / 2) != (xx < w / 2)))
            return;
          if (xx < 0 || yy < 0 || xx >= w || yy >= h || !active[yy * w + xx]) {
            if (!sealed)
              diagonal[index] += 1;
            return;
          }
          const int neighbor = yy * w + xx;
          const float weight = holes ? .5f + ((index + neighbor) % 7) * .125f : 1;
          row.neighbor[row.count] = neighbor;
          row.weight[row.count++] = weight;
          diagonal[index] += weight;
        };
        add(x - 1, y);
        add(x + 1, y);
        add(x, y - 1);
        add(x, y + 1);
        rhs[index] = diagonal[index] * exact[index];
        for (int edge = 0; edge < row.count; ++edge)
          rhs[index] -= row.weight[edge] * exact[row.neighbor[edge]];
        rows.push_back(row);
      }
    int iterations = 0;
    const bool solved = backend->solve(w, rows, diagonal, rhs, pressure, iterations);
    double error = 0, reference = 0;
    double gauge = 0;
    if (sealed) {
      for (int index = 0; index < n; ++index)
        gauge += pressure[index] - exact[index];
      gauge /= n;
    }
    for (int index = 0; index < n; ++index) {
      if (!active[index]) {
        okay = okay && pressure[index] == 9;
        continue;
      }
      error += std::pow(static_cast<double>(pressure[index]) - exact[index] - gauge, 2);
      reference += exact[index] * exact[index];
    }
    const auto &stats = backend->stats();
    const double relativeError = std::sqrt(error / reference);
    output << w << 'x' << h << " scene=" << scene << " solved=" << solved
           << " iterations=" << iterations << " relative_error=" << relativeError
           << " residual=" << stats.relativeResidual << " total_ms=" << stats.totalMs << '\n';
    okay = okay && solved && relativeError < .002;
    if (scene == 0) {
      PressureSolver reference, fallback;
      auto declined = createGpuPressureBackend(std::numeric_limits<std::size_t>::max());
      fallback.setBackend(declined);
      std::vector<float> cpu(n), comparison(n);
      reference.solve(w, rows, diagonal, rhs, cpu);
      fallback.solve(w, rows, diagonal, rhs, comparison);
      const bool identical = cpu == comparison && declined->stats().gpuSolves == 0;
      output << "CPU selection/reference identical=" << identical << '\n';
      okay = okay && identical;
      const auto unchanged = pressure;
      const bool rejected =
          !backend->solve(0, rows, diagonal, rhs, pressure, iterations) && pressure == unchanged;
      output << "Invalid GPU input rejected atomically=" << rejected << '\n';
      okay = okay && rejected;
    }
  }
  report = output.str();
  return okay;
}
