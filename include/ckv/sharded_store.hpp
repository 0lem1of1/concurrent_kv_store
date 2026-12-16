#pragma once

#include <ckv/kv_store.hpp>
#include <ckv/shard.hpp>
#include <ckv/stats.hpp>

#include <atomic>
#include <bit>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace ckv {

// Production store: keys are routed to one of N independently-locked
// Shards, so operations on different shards never contend. N is always a
// power of two, so shard selection is `hash(key) & (N - 1)` -- a bitwise
// AND -- rather than `hash(key) % N`, which needs an integer division on
// every single operation.
//
// No operation ever holds more than one shard's lock at a time (including
// snapshot()/for_each(), which lock shards one at a time in index order),
// so this store cannot deadlock against itself.
template <typename K, typename V, typename Hash = std::hash<K>>
class ShardedKVStore {
public:
    explicit ShardedKVStore(Config cfg = {})
        : config_(cfg), shards_(resolve_shard_count(cfg.shard_count)) {}

    bool put(const K& key, V value) {
        put_count_.fetch_add(1, std::memory_order_relaxed);
        return shard_for(key).put(key, std::move(value));
    }

    std::optional<V> get(const K& key) const {
        get_count_.fetch_add(1, std::memory_order_relaxed);
        auto result = shard_for(key).get(key);
        if (result.has_value()) {
            hit_count_.fetch_add(1, std::memory_order_relaxed);
        } else {
            miss_count_.fetch_add(1, std::memory_order_relaxed);
        }
        return result;
    }

    bool erase(const K& key) {
        erase_count_.fetch_add(1, std::memory_order_relaxed);
        return shard_for(key).erase(key);
    }

    bool contains(const K& key) const { return shard_for(key).contains(key); }

    template <typename F>
    void update(const K& key, F&& fn) {
        shard_for(key).update(key, std::forward<F>(fn));
    }

    bool put_if_absent(const K& key, V value) {
        return shard_for(key).put_if_absent(key, std::move(value));
    }

    bool compare_and_swap(const K& key, const V& expected, V desired) {
        return shard_for(key).compare_and_swap(key, expected, std::move(desired));
    }

    // Consistency model: each shard is copied out under its own lock, one
    // shard at a time. There is no global freeze, so the result can mix
    // per-shard states that never coexisted store-wide ("globally
    // fuzzy") -- but each individual shard's contribution is an atomic,
    // consistent copy ("per-shard atomic"). Same trade-off applies to
    // for_each() below.
    std::vector<std::pair<K, V>> snapshot() const {
        std::vector<std::pair<K, V>> out;
        for (const auto& shard : shards_) {
            auto part = shard.snapshot();
            out.insert(out.end(), std::make_move_iterator(part.begin()),
                       std::make_move_iterator(part.end()));
        }
        return out;
    }

    template <typename F>
    void for_each(F&& fn) const {
        for (const auto& shard : shards_) {
            shard.for_each(fn);
        }
    }

    // Sum over shards: a moment-in-time approximation under concurrent
    // writers, not a linearizable count. See PROJECT_PLAN.md Sec 4 Phase 2.
    std::size_t size() const {
        std::size_t total = 0;
        for (const auto& shard : shards_) {
            total += shard.size();
        }
        return total;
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

    // Per-shard operation counts, in shard-index order. A skewed
    // distribution here (a few shards far above the mean) means the key
    // distribution is hammering a small number of shards -- the "hot-key
    // contention" scenario the Zipfian benchmarks are designed to expose.
    std::vector<std::size_t> shard_op_counts() const {
        std::vector<std::size_t> counts;
        counts.reserve(shards_.size());
        for (const auto& shard : shards_) {
            counts.push_back(shard.op_count());
        }
        return counts;
    }

    std::size_t shard_count() const { return shards_.size(); }

private:
    static std::size_t resolve_shard_count(std::size_t requested) {
        std::size_t n = requested;
        if (n == 0) {
            unsigned hw = std::thread::hardware_concurrency();
            n = static_cast<std::size_t>(hw == 0 ? 1u : hw) * 4;
        }
        return std::bit_ceil(n);
    }

    Shard<K, V, Hash>& shard_for(const K& key) {
        return shards_[Hash{}(key) & (shards_.size() - 1)];
    }
    const Shard<K, V, Hash>& shard_for(const K& key) const {
        return shards_[Hash{}(key) & (shards_.size() - 1)];
    }

    Config config_;
    std::vector<Shard<K, V, Hash>> shards_;

    mutable std::atomic<std::size_t> get_count_{0};
    mutable std::atomic<std::size_t> put_count_{0};
    mutable std::atomic<std::size_t> erase_count_{0};
    mutable std::atomic<std::size_t> hit_count_{0};
    mutable std::atomic<std::size_t> miss_count_{0};
};

}  // namespace ckv
