#include <ckv/coarse_store.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

using ckv::CoarseKVStore;

// N writers hammer a "churn" key range while M readers continuously verify
// that a disjoint set of "stable" keys — inserted before the threads start
// and never erased — remain gettable with their original value throughout.
// This is the invariant from PROJECT_PLAN.md §7.2: "a key inserted and
// never erased must remain gettable."
TEST(CoarseKVStoreStress, StableKeysSurviveConcurrentChurn) {
    using Store = CoarseKVStore<int, int>;
    Store store;

    constexpr int kStableKeys = 64;
    constexpr int kChurnKeyBase = 1000;
    constexpr int kChurnKeyCount = 64;
    constexpr int kWriterIterations = 3000;
    constexpr int kReaderIterations = 500;
    const unsigned writer_count = std::min(4u, std::max(2u, std::thread::hardware_concurrency() / 4));
    const unsigned reader_count = std::min(4u, std::max(2u, std::thread::hardware_concurrency() / 4));

    for (int k = 0; k < kStableKeys; ++k) {
        ASSERT_TRUE(store.put_if_absent(k, k * 10));
    }

    std::atomic<bool> invariant_violated{false};

    std::vector<std::thread> writers;
    for (unsigned t = 0; t < writer_count; ++t) {
        writers.emplace_back([&, t] {
            std::mt19937 rng(t + 1);
            std::uniform_int_distribution<int> key_dist(kChurnKeyBase,
                                                          kChurnKeyBase + kChurnKeyCount - 1);
            std::uniform_int_distribution<int> op_dist(0, 2);
            for (int i = 0; i < kWriterIterations; ++i) {
                int key = key_dist(rng);
                switch (op_dist(rng)) {
                    case 0:
                        store.put(key, i);
                        break;
                    case 1:
                        store.erase(key);
                        break;
                    default:
                        store.update(key, [](std::optional<int>& v) { v = v.value_or(0) + 1; });
                        break;
                }
            }
        });
    }

    std::vector<std::thread> readers;
    for (unsigned t = 0; t < reader_count; ++t) {
        readers.emplace_back([&, t] {
            std::mt19937 rng(t + 100);
            std::uniform_int_distribution<int> churn_dist(kChurnKeyBase,
                                                            kChurnKeyBase + kChurnKeyCount - 1);
            for (int iter = 0; iter < kReaderIterations; ++iter) {
                for (int k = 0; k < kStableKeys; ++k) {
                    auto v = store.get(k);
                    if (!v.has_value() || *v != k * 10) {
                        invariant_violated.store(true, std::memory_order_relaxed);
                    }
                }
                store.get(churn_dist(rng));
                store.contains(churn_dist(rng));
            }
        });
    }

    for (auto& w : writers) {
        w.join();
    }
    for (auto& r : readers) {
        r.join();
    }

    EXPECT_FALSE(invariant_violated.load());
    for (int k = 0; k < kStableKeys; ++k) {
        auto v = store.get(k);
        ASSERT_TRUE(v.has_value());
        EXPECT_EQ(*v, k * 10);
    }
}

// update() holds the shard's exclusive lock across the whole callback, so
// a read-modify-write counter increment via update() must never lose an
// update, unlike a naive get()-then-put(). This is the concurrency
// property update() exists for (PROJECT_PLAN.md §3, §5).
TEST(CoarseKVStoreStress, ConcurrentIncrementViaUpdateLosesNoUpdates) {
    using Store = CoarseKVStore<std::string, int>;
    Store store;
    store.put("counter", 0);

    constexpr int kIterationsPerThread = 4000;
    const unsigned thread_count = std::min(8u, std::max(2u, std::thread::hardware_concurrency()));

    std::vector<std::thread> threads;
    for (unsigned t = 0; t < thread_count; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < kIterationsPerThread; ++i) {
                store.update("counter", [](std::optional<int>& v) { *v += 1; });
            }
        });
    }
    for (auto& th : threads) {
        th.join();
    }

    EXPECT_EQ(*store.get("counter"),
              static_cast<int>(thread_count) * kIterationsPerThread);
}

}  // namespace
