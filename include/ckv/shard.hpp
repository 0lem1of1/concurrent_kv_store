#pragma once

#include <atomic>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ckv {

// Deliberately not std::hardware_destructive_interference_size: its value
// can vary with -mtune/-mcpu, so two translation units built with
// different flags could disagree on Shard's layout (ODR violation) --
// exactly what GCC's -Werror=interference-size warns about. 64 bytes
// covers every mainstream x86_64/ARM64 target we build for.
inline constexpr std::size_t kCacheLineSize = 64;

// One partition of a ShardedKVStore: an independently-locked hash map.
// Aligned to the destructive-interference size so two adjacent shards'
// mutexes never share a cache line -- without this, writes to shard N's
// lock would bounce shard N+1's cache line between cores even though the
// two shards are logically unrelated (false sharing).
//
// Deliberately not reused by CoarseKVStore: the coarse store is the
// correctness oracle for differential testing, so it must be an
// independent implementation rather than "ShardedKVStore with one shard"
// -- a bug shared by both would be invisible to the differential test.
template <typename K, typename V, typename Hash = std::hash<K>>
class alignas(kCacheLineSize) Shard {
public:
    bool put(const K& key, V value) {
        count_op();
        std::unique_lock lock(mutex_);
        return map_.insert_or_assign(key, std::move(value)).second;
    }

    std::optional<V> get(const K& key) const {
        count_op();
        std::shared_lock lock(mutex_);
        auto it = map_.find(key);
        if (it == map_.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    bool erase(const K& key) {
        count_op();
        std::unique_lock lock(mutex_);
        return map_.erase(key) != 0;
    }

    bool contains(const K& key) const {
        count_op();
        std::shared_lock lock(mutex_);
        return map_.find(key) != map_.end();
    }

    template <typename F>
    void update(const K& key, F&& fn) {
        count_op();
        std::unique_lock lock(mutex_);
        auto it = map_.find(key);
        std::optional<V> cur;
        if (it != map_.end()) {
            cur = std::move(it->second);
        }
        fn(cur);
        if (cur.has_value()) {
            map_.insert_or_assign(key, std::move(*cur));
        } else if (it != map_.end()) {
            map_.erase(it);
        }
    }

    bool put_if_absent(const K& key, V value) {
        count_op();
        std::unique_lock lock(mutex_);
        return map_.try_emplace(key, std::move(value)).second;
    }

    bool compare_and_swap(const K& key, const V& expected, V desired) {
        count_op();
        std::unique_lock lock(mutex_);
        auto it = map_.find(key);
        if (it == map_.end() || !(it->second == expected)) {
            return false;
        }
        it->second = std::move(desired);
        return true;
    }

    std::vector<std::pair<K, V>> snapshot() const {
        std::shared_lock lock(mutex_);
        std::vector<std::pair<K, V>> out;
        out.reserve(map_.size());
        for (const auto& [k, v] : map_) {
            out.emplace_back(k, v);
        }
        return out;
    }

    template <typename F>
    void for_each(F&& fn) const {
        std::shared_lock lock(mutex_);
        for (const auto& [k, v] : map_) {
            fn(k, v);
        }
    }

    std::size_t size() const {
        std::shared_lock lock(mutex_);
        return map_.size();
    }

    // Count of key-routed operations (put/get/erase/contains/update/
    // put_if_absent/compare_and_swap) this shard has served. Used by
    // ShardedKVStore::shard_op_counts() to detect hot-shard contention
    // under skewed (e.g. Zipfian) key distributions -- see bench/.
    std::size_t op_count() const { return op_count_.load(std::memory_order_relaxed); }

private:
    void count_op() const { op_count_.fetch_add(1, std::memory_order_relaxed); }

    mutable std::shared_mutex mutex_;
    std::unordered_map<K, V, Hash> map_;
    mutable std::atomic<std::size_t> op_count_{0};
};

}  // namespace ckv
