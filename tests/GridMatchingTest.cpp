#include "GridMatching.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>

namespace {
struct Target {
  std::vector<int> candidates;
  std::size_t count = 0;
};
Target target(std::initializer_list<int> slots) { return {slots, slots.size()}; }
int maximum(const std::vector<Target> &targets, std::size_t row, unsigned used) {
  if (row == targets.size())
    return 0;
  int best = maximum(targets, row + 1, used);
  for (int slot : targets[row].candidates)
    if (!(used & (1u << slot)))
      best = std::max(best, 1 + maximum(targets, row + 1, used | (1u << slot)));
  return best;
}
void verify(const std::vector<Target> &targets, int slots, unsigned reserved = 0) {
  std::vector<int> owner(slots, -1);
  for (int slot = 0; slot < slots; ++slot)
    if (reserved & (1u << slot))
      owner[slot] = -2;
  std::size_t visits = 0;
  const auto assigned = matchGridSlots(targets, owner, visits);
  int matched = 0;
  for (std::size_t row = 0; row < targets.size(); ++row)
    if (assigned[row] >= 0) {
      const int slot = assigned[row];
      ++matched;
      assert(!(reserved & (1u << slot)) && owner[slot] == static_cast<int>(row));
      assert(std::find(targets[row].candidates.begin(), targets[row].candidates.end(), slot) !=
             targets[row].candidates.end());
    }
  assert(matched == maximum(targets, 0, reserved));
}
}
int main() {
  verify({target({0, 1}), target({0})}, 2);
  verify({target({0, 1}), target({0}), target({})}, 2, 1);
  std::uint32_t state = 719;
  auto random = [&]() {
    state = state * 1664525u + 1013904223u;
    return state;
  };
  for (int scene = 0; scene < 1000; ++scene) {
    std::vector<Target> targets(1 + random() % 6);
    for (auto &row : targets) {
      for (int slot = 0; slot < 7; ++slot)
        if (random() % 3 == 0)
          row.candidates.push_back(slot);
      row.count = row.candidates.size();
    }
    verify(targets, 7, scene % 5 == 0 ? 1u : 0u);
  }
  constexpr int count = 4096;
  std::vector<Target> chain(count);
  for (int row = 0; row < count - 1; ++row)
    chain[row] = target({row, row + 1});
  chain.back() = target({0});
  std::vector<int> owner(count, -1);
  std::size_t visits = 0;
  const auto assigned = matchGridSlots(chain, owner, visits);
  for (int row = 0; row < count; ++row)
    assert(assigned[row] >= 0 && owner[assigned[row]] == row);
  assert(visits < count * 12);
  std::vector<Target> crowded(1000);
  for (auto &row : crowded) {
    for (int slot = 0; slot < 25; ++slot)
      row.candidates.push_back(slot);
    row.count = 25;
  }
  owner.assign(25, -1);
  visits = 0;
  const auto packed = matchGridSlots(crowded, owner, visits);
  assert(std::count_if(packed.begin(), packed.end(), [](int slot) { return slot >= 0; }) == 25);
  assert(visits < 60000);
  std::cout << "Grid matching: exact cardinality, reserved slots, long paths and crowded capacity "
               "passed\n";
}
