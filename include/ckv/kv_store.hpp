#pragma once

#include <cstddef>
#include <filesystem>

namespace ckv {

// Shared configuration across store backends (CoarseKVStore,
// ShardedKVStore, ...). Not every backend uses every field; e.g.
// CoarseKVStore ignores shard_count.
struct Config {
    std::size_t shard_count = 0;  // 0 => auto (4 x hw threads, rounded to pow2)
    bool enable_ttl = false;
    bool enable_wal = false;
    std::filesystem::path wal_path;
};

}  // namespace ckv
