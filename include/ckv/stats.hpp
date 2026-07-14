#pragma once

#include <cstddef>

namespace ckv {

// Snapshot of store activity counters. Returned by value from
// KVStore::stats(); internal counters use memory_order_relaxed since
// these are advisory, not correctness-critical.
struct Stats {
    std::size_t get_count = 0;
    std::size_t put_count = 0;
    std::size_t erase_count = 0;
    std::size_t hit_count = 0;
    std::size_t miss_count = 0;
};

}  // namespace ckv
