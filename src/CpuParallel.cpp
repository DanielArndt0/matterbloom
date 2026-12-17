#include "CpuParallel.h"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <exception>
#include <memory>
#include <mutex>
#include <system_error>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <process.h>
#else
#include <condition_variable>
#include <thread>
#endif
#include <vector>

namespace {
#ifdef _WIN32
class CpuMutex {
  SRWLOCK lock_ = SRWLOCK_INIT;

public:
  void lock() { AcquireSRWLockExclusive(&lock_); }
  void unlock() { ReleaseSRWLockExclusive(&lock_); }
  bool try_lock() { return TryAcquireSRWLockExclusive(&lock_) != 0; }
  SRWLOCK *native() { return &lock_; }
};

class CpuCondition {
  CONDITION_VARIABLE condition_ = CONDITION_VARIABLE_INIT;

public:
  template <class Predicate> void wait(std::unique_lock<CpuMutex> &lock, Predicate predicate) {
    while (!predicate())
      SleepConditionVariableSRW(&condition_, lock.mutex()->native(), INFINITE, 0);
  }
  void notify_one() { WakeConditionVariable(&condition_); }
  void notify_all() { WakeAllConditionVariable(&condition_); }
};

class CpuThread {
  HANDLE handle_ = nullptr;
  static unsigned __stdcall entry(void *context) {
    std::unique_ptr<std::function<void()>> function(static_cast<std::function<void()> *>(context));
    (*function)();
    return 0;
  }

public:
  explicit CpuThread(std::function<void()> function) {
    auto task = std::make_unique<std::function<void()>>(std::move(function));
    const auto handle = _beginthreadex(nullptr, 0, entry, task.get(), 0, nullptr);
    if (!handle)
      throw std::system_error(errno, std::generic_category());
    handle_ = reinterpret_cast<HANDLE>(handle);
    task.release();
  }
  CpuThread(CpuThread &&other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
  CpuThread(const CpuThread &) = delete;
  CpuThread &operator=(const CpuThread &) = delete;
  ~CpuThread() {
    if (handle_)
      join();
  }
  void join() {
    WaitForSingleObject(handle_, INFINITE);
    CloseHandle(handle_);
    handle_ = nullptr;
  }
  static unsigned hardwareConcurrency() {
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    return info.dwNumberOfProcessors;
  }
};
#else
using CpuMutex = std::mutex;
using CpuCondition = std::condition_variable;
class CpuThread : public std::thread {
public:
  using std::thread::thread;
  static unsigned hardwareConcurrency() { return std::thread::hardware_concurrency(); }
};
#endif

thread_local bool executing = false;

struct Execution {
  bool previous = executing;
  Execution() { executing = true; }
  ~Execution() { executing = previous; }
};

std::size_t configuredThreads() {
  const auto hardware = std::max(1u, CpuThread::hardwareConcurrency());
  const auto fallback = std::min(4u, hardware);
  const char *value = std::getenv("MATTERBLOOM_CPU_THREADS");
  if (!value || !*value)
    return fallback;
  char *end = nullptr;
  errno = 0;
  const long parsed = std::strtol(value, &end, 10);
  if (errno == ERANGE || end == value || *end)
    return fallback;
  return static_cast<std::size_t>(std::clamp(parsed, 1L, 8L));
}

class CpuPool {
  CpuMutex calls_, state_;
  CpuCondition ready_, completed_;
  std::vector<CpuThread> workers_;
  std::vector<std::exception_ptr> errors_;
  const std::function<void(std::size_t, std::size_t)> *task_ = nullptr;
  std::size_t threads_ = configuredThreads(), generation_ = 0, count_ = 0, remaining_ = 0;
  bool stopping_ = false;

  std::size_t boundary(std::size_t lane) const {
    return (count_ / threads_) * lane + std::min(lane, count_ % threads_);
  }

  void execute(std::size_t lane) noexcept {
    Execution execution;
    try {
      (*task_)(boundary(lane), boundary(lane + 1));
    } catch (...) {
      errors_[lane] = std::current_exception();
    }
  }

  void worker(std::size_t lane) {
    std::unique_lock<CpuMutex> lock(state_);
    std::size_t observed = 0;
    for (;;) {
      ready_.wait(lock, [&] { return stopping_ || generation_ != observed; });
      if (stopping_)
        return;
      observed = generation_;
      lock.unlock();
      execute(lane);
      lock.lock();
      if (--remaining_ == 0)
        completed_.notify_one();
    }
  }

public:
  CpuPool() {
    errors_.resize(threads_);
    try {
      workers_.reserve(threads_ - 1);
      for (std::size_t lane = 1; lane < threads_; ++lane)
        workers_.emplace_back([this, lane] { worker(lane); });
    } catch (...) {
      {
        std::lock_guard<CpuMutex> lock(state_);
        stopping_ = true;
      }
      ready_.notify_all();
      for (auto &worker : workers_)
        worker.join();
      workers_.clear();
      threads_ = 1;
      errors_.resize(1);
      stopping_ = false;
    }
  }

  ~CpuPool() {
    {
      std::lock_guard<CpuMutex> lock(state_);
      stopping_ = true;
    }
    ready_.notify_all();
    for (auto &worker : workers_)
      worker.join();
  }

  std::size_t threadCount() const { return threads_; }

  void run(std::size_t count, const std::function<void(std::size_t, std::size_t)> &task) {
    std::unique_lock<CpuMutex> call(calls_, std::try_to_lock);
    if (!call.owns_lock() || threads_ == 1) {
      Execution execution;
      task(0, count);
      return;
    }
    {
      std::lock_guard<CpuMutex> lock(state_);
      count_ = count;
      task_ = &task;
      std::fill(errors_.begin(), errors_.end(), std::exception_ptr{});
      remaining_ = workers_.size();
      ++generation_;
    }
    ready_.notify_all();
    execute(0);
    {
      std::unique_lock<CpuMutex> lock(state_);
      completed_.wait(lock, [&] { return remaining_ == 0; });
      task_ = nullptr;
    }
    for (const auto &error : errors_)
      if (error)
        std::rethrow_exception(error);
  }
};

CpuPool &pool() {
  static CpuPool instance;
  return instance;
}
}

std::size_t cpuParallelThreadCount() { return pool().threadCount(); }

void cpuParallelFor(std::size_t count, const std::function<void(std::size_t, std::size_t)> &range) {
  if (count == 0)
    return;
  if (count < 2048 || executing) {
    Execution execution;
    range(0, count);
    return;
  }
  pool().run(count, range);
}
