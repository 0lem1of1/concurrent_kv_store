#pragma once

#include <ckv/kv_store.hpp>
#include <ckv/stats.hpp>

#include <atomic>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ckv {

// Single-lock reference implementation: one std::shared_mutex guards one
// std::unordered_map. Deliberately unoptimized — this is the correctness
// oracle that ShardedKVStore (Phase 2) is differential-tested against, so
// keep it simple and obviously correct rather than fast.
template <typename K, typename V, typename Hash = std::hash<K>>
class CoarseKVStore {
public:
    explicit CoarseKVStore(Config cfg = {}) : config_(std::move(cfg)) {}

    bool put(const K& key, V value) {
        std::unique_lock lock(mutex_);
        auto [it, inserted] = map_.insert_or_assign(key, std::move(value));
        (void)it;
        put_count_.fetch_add(1, std::memory_order_relaxed);
        return inserted;
    }

    std::optional<V> get(const K& key) const {
        std::shared_lock lock(mutex_);
        get_count_.fetch_add(1, std::memory_order_relaxed);
        auto it = map_.find(key);
        if (it == map_.end()) {
            miss_count_.fetch_add(1, std::memory_order_relaxed);
            return std::nullopt;
        }
        hit_count_.fetch_add(1, std::memory_order_relaxed);
        return it->second;
    }

    bool erase(const K& key) {
        std::unique_lock lock(mutex_);
        erase_count_.fetch_add(1, std::memory_order_relaxed);
        return map_.erase(key) != 0;
    }

    bool contains(const K& key) const {
        std::shared_lock lock(mutex_);
        return map_.find(key) != map_.end();
    }

    // fn: (std::optional<V>&) -> void. Called with the current value (or
    // nullopt if absent) while holding the exclusive lock. Leaving the
    // optional engaged upserts; clearing it erases the key.
    template <typename F>
    void update(const K& key, F&& fn) {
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
        std::unique_lock lock(mutex_);
        return map_.try_emplace(key, std::move(value)).second;
    }

    bool compare_and_swap(const K& key, const V& expected, V desired) {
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

    // fn: (const K&, const V&) -> void, called for a consistent
    // point-in-time copy of each entry while holding the shared lock.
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

    Stats stats() const {
        Stats s;
        s.get_count = get_count_.load(std::memory_order_relaxed);
        s.put_count = put_count_.load(std::memory_order_relaxed);
        s.erase_count = erase_count_.load(std::memory_order_relaxed);
        s.hit_count = hit_count_.load(std::memory_order_relaxed);
        s.miss_count = miss_count_.load(std::memory_order_relaxed);
        return s;
    }

private:
    Config config_;
    mutable std::shared_mutex mutex_;
    std::unordered_map<K, V, Hash> map_;

    mutable std::atomic<std::size_t> get_count_{0};
    mutable std::atomic<std::size_t> put_count_{0};
    mutable std::atomic<std::size_t> erase_count_{0};
    mutable std::atomic<std::size_t> hit_count_{0};
    mutable std::atomic<std::size_t> miss_count_{0};
};

}  // namespace ckv
