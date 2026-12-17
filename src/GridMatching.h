#pragma once
#include <algorithm>
#include <cstddef>
#include <limits>
#include <vector>

template <class Targets>
std::vector<int> matchGridSlots(const Targets &targets, std::vector<int> &owner,
                                std::size_t &visits) {
  std::vector<int> assigned(targets.size(), -1);
  for (std::size_t cell = 0; cell < targets.size(); ++cell)
    for (std::size_t edge = 0; edge < targets[cell].count; ++edge) {
      const int candidate = targets[cell].candidates[edge];
      ++visits;
      if (owner[candidate] != -1)
        continue;
      owner[candidate] = static_cast<int>(cell);
      assigned[cell] = candidate;
      break;
    }
  std::vector<int> level(targets.size()), via(targets.size());
  std::vector<std::size_t> nextEdge(targets.size()), queue, path;
  queue.reserve(targets.size());
  path.reserve(targets.size());

  for (;;) {
    std::fill(level.begin(), level.end(), -1);
    queue.clear();
    for (std::size_t cell = 0; cell < targets.size(); ++cell)
      if (assigned[cell] < 0) {
        level[cell] = 0;
        queue.push_back(cell);
      }
    int shortest = std::numeric_limits<int>::max();
    for (std::size_t head = 0; head < queue.size(); ++head) {
      const auto cell = queue[head];
      if (level[cell] >= shortest)
        continue;
      for (std::size_t edge = 0; edge < targets[cell].count; ++edge) {
        const int candidate = targets[cell].candidates[edge];
        ++visits;
        const int other = owner[candidate];
        if (other == -2)
          continue;
        if (other < 0)
          shortest = level[cell] + 1;
        else if (level[other] < 0) {
          level[other] = level[cell] + 1;
          queue.push_back(other);
        }
      }
    }
    if (shortest == std::numeric_limits<int>::max())
      break;
    std::fill(nextEdge.begin(), nextEdge.end(), 0);
    for (std::size_t root = 0; root < targets.size(); ++root) {
      if (assigned[root] >= 0 || level[root] != 0)
        continue;
      path.clear();
      path.push_back(root);
      while (!path.empty()) {
        const auto cell = path.back();
        bool advanced = false, found = false;
        while (nextEdge[cell] < targets[cell].count) {
          const int candidate = targets[cell].candidates[nextEdge[cell]++];
          ++visits;
          const int other = owner[candidate];
          if (other == -1 && level[cell] + 1 == shortest) {
            int destination = candidate;
            for (auto at = path.rbegin(); at != path.rend(); ++at) {
              owner[destination] = static_cast<int>(*at);
              assigned[*at] = destination;
              destination = via[*at];
            }
            found = true;
            break;
          }
          if (other >= 0 && level[other] == level[cell] + 1 && level[other] < shortest) {
            via[other] = candidate;
            path.push_back(static_cast<std::size_t>(other));
            advanced = true;
            break;
          }
        }
        if (found)
          break;
        if (!advanced) {
          level[cell] = -1;
          path.pop_back();
        }
      }
    }
  }
  return assigned;
}
