#pragma once

#include "../Events/Types.h"

#include <atomic>
#include <cstdint>

namespace romp::openmp {

// Each decoder has one sequence per type. After wrap, latch at Unknown.
// IDs convey no synchronization or execution order.
template <typename Id>
class Identity {
public:
  explicit Identity(std::uint64_t first = 1) : next(first) {}

  Id allocate() {
    auto value = next.load(std::memory_order_relaxed);
    while (value && !next.compare_exchange_weak(value, value + 1, std::memory_order_relaxed)) {}
    return Id{value};
  }

private:
  std::atomic<std::uint64_t> next;
};

} // namespace romp::openmp
