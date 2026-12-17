#include "CpuParallel.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <iostream>
#include <memory>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <process.h>
#else
#include <thread>
#endif
#include <vector>

namespace {
#ifdef _WIN32
unsigned __stdcall testThread(void *context) {
  std::unique_ptr<std::function<void()>> function(static_cast<std::function<void()> *>(context));
  (*function)();
  return 0;
}
#endif
void sizesAndRanges() {
  bool called = false;
  cpuParallelFor(0, [&](std::size_t, std::size_t) { called = true; });
  assert(!called);
  for (std::size_t count :
       {std::size_t{1}, std::size_t{2047}, std::size_t{2048}, std::size_t{100003}}) {
    std::vector<std::atomic<int>> visits(count);
    for (auto &value : visits)
      value.store(0);
    std::atomic<std::size_t> calls{0};
    cpuParallelFor(count, [&](std::size_t begin, std::size_t end) {
      assert(begin < end && end <= count);
      ++calls;
      for (std::size_t i = begin; i < end; ++i)
        ++visits[i];
    });
    for (const auto &value : visits)
      assert(value.load() == 1);
    assert(calls.load() == (count < 2048 ? 1 : cpuParallelThreadCount()));
  }
}

void exceptionsAndReuse() {
  const std::size_t count = 100003;
  std::atomic<int> completed{0};
  bool caught = false;
  try {
    cpuParallelFor(count, [&](std::size_t begin, std::size_t) {
      ++completed;
      if (begin == 0)
        throw std::runtime_error("caller exception");
    });
  } catch (const std::runtime_error &error) {
    caught = std::string(error.what()) == "caller exception";
  }
  assert(caught && completed.load() == static_cast<int>(cpuParallelThreadCount()));
  caught = false;
  try {
    cpuParallelFor(count, [&](std::size_t begin, std::size_t) {
      if (begin > 0 || cpuParallelThreadCount() == 1)
        throw std::logic_error("worker exception");
    });
  } catch (const std::logic_error &error) {
    caught = std::string(error.what()) == "worker exception";
  }
  assert(caught);
  std::vector<std::size_t> values(count);
  for (int repetition = 0; repetition < 50; ++repetition) {
    cpuParallelFor(count, [&](std::size_t begin, std::size_t end) {
      for (std::size_t i = begin; i < end; ++i)
        values[i] = i + repetition;
    });
    for (std::size_t i = 0; i < count; ++i)
      assert(values[i] == i + repetition);
  }
}

void nestedAndConcurrent() {
  std::atomic<std::size_t> nested{0};
  cpuParallelFor(10000, [&](std::size_t, std::size_t) {
    cpuParallelFor(5000, [&](std::size_t begin, std::size_t end) {
      assert(begin == 0 && end == 5000);
      nested += end - begin;
    });
  });
  assert(nested.load() == 5000 * cpuParallelThreadCount());
  std::vector<std::vector<std::size_t>> output(4, std::vector<std::size_t>(50000));
#ifdef _WIN32
  std::vector<HANDLE> callers;
#else
  std::vector<std::thread> callers;
#endif
  for (std::size_t caller = 0; caller < output.size(); ++caller) {
    auto function = [&, caller] {
      for (int repetition = 0; repetition < 25; ++repetition)
        cpuParallelFor(output[caller].size(), [&](std::size_t begin, std::size_t end) {
          for (std::size_t i = begin; i < end; ++i)
            output[caller][i] = caller + i;
        });
    };
#ifdef _WIN32
    auto context = std::make_unique<std::function<void()>>(function);
    const auto handle = _beginthreadex(nullptr, 0, testThread, context.get(), 0, nullptr);
    assert(handle);
    context.release();
    callers.push_back(reinterpret_cast<HANDLE>(handle));
#else
    callers.emplace_back(function);
#endif
  }
#ifdef _WIN32
  for (auto caller : callers) {
    const auto result = WaitForSingleObject(caller, INFINITE);
    assert(result == WAIT_OBJECT_0);
    CloseHandle(caller);
  }
#else
  for (auto &caller : callers)
    caller.join();
#endif
  for (std::size_t caller = 0; caller < output.size(); ++caller)
    for (std::size_t i = 0; i < output[caller].size(); ++i)
      assert(output[caller][i] == caller + i);
}
}

int main(int argc, char **argv) {
  const auto threads = cpuParallelThreadCount();
  assert(threads >= 1 && threads <= 8);
  if (argc > 1)
    assert(threads == static_cast<std::size_t>(std::stoul(argv[1])));
  sizesAndRanges();
  exceptionsAndReuse();
  nestedAndConcurrent();
  std::cout << "CPU pool ranges, barriers, exceptions, reuse, nested and concurrent calls passed; "
               "threads="
            << threads << '\n';
}
