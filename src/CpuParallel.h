#pragma once

#include <cstddef>
#include <functional>

std::size_t cpuParallelThreadCount();
void cpuParallelFor(std::size_t count, const std::function<void(std::size_t, std::size_t)> &range);
