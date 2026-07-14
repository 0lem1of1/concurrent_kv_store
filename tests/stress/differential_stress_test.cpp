#include <ckv/coarse_store.hpp>
#include <ckv/sharded_store.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <random>
#include <thread>
#include <vector>

namespace {

using ckv::CoarseKVStore;
using ckv::ShardedKVStore;

// Differential testing: CoarseKVStore is the correctness oracle
// (PROJECT_PLAN.md Phase 1). Applying the identical operation stream to
// both it and ShardedKVStore must always produce the same final state --
// any divergence means the sharded implementation has a bug.

enum class OpKind { Put, Erase, Update, PutIfAbsent, Cas };
enum class UpdateKind { Increment, SetValue, Clear };

struct Op {
    OpKind kind;
    int key;
    int value = 0;      // Put / PutIfAbsent / Cas.desired / Update.SetValue
    int expected = 0;   // Cas
    UpdateKind update_kind = UpdateKind::Increment;
};

std::vector<Op> generate_ops(unsigned seed, int count, int key_space, int value_space) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> key_dist(0, key_space - 1);
    std::uniform_int_distribution<int> value_dist(0, value_space - 1);
    std::uniform_int_distribution<int> kind_dist(0, 4);
    std::uniform_int_distribution<int> update_kind_dist(0, 2);

    std::vector<Op> ops;
    ops.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        ops.push_back(Op{
            .kind = static_cast<OpKind>(kind_dist(rng)),
            .key = key_dist(rng),
            .value = value_dist(rng),
            .expected = value_dist(rng),
            .update_kind = static_cast<UpdateKind>(update_kind_dist(rng)),
        });
    }
    return ops;
}

template <typename Store>
void apply_op(Store& store, const Op& op) {
    switch (op.kind) {
        case OpKind::Put:
            store.put(op.key, op.value);
            break;
        case OpKind::Erase:
            store.erase(op.key);
            break;
        case OpKind::Update:
            store.update(op.key, [&op](std::optional<int>& v) {
                switch (op.update_kind) {
                    case UpdateKind::Increment:
                        v = v.value_or(0) + 1;
                        break;
                    case UpdateKind::SetValue:
                        v = op.value;
                        break;
                    case UpdateKind::Clear:
                        v.reset();
                        break;
                }
            });
            break;
        case OpKind::PutIfAbsent:
            store.put_if_absent(op.key, op.value);
            break;
        case OpKind::Cas:
            store.compare_and_swap(op.key, op.expected, op.value);
            break;
    }
}

template <typename Store>
std::vector<std::pair<int, int>> sorted_snapshot(const Store& store) {
    auto snap = store.snapshot();
    std::sort(snap.begin(), snap.end());
    return snap;
}

TEST(DifferentialStress, RandomOpStreamReplayMatchesFinalState) {
    CoarseKVStore<int, int> coarse;
    ShardedKVStore<int, int> sharded;

    auto ops = generate_ops(/*seed=*/42, /*count=*/20000, /*key_space=*/200, /*value_space=*/10);
    for (const auto& op : ops) {
        apply_op(coarse, op);
        apply_op(sharded, op);
    }

    EXPECT_EQ(sorted_snapshot(coarse), sorted_snapshot(sharded));
}

// Each thread owns a disjoint key range, so per-key history is identical
// regardless of scheduling across threads -- the two stores must still
// converge to the same final state even though this runs concurrently
// against both (unlike the single-threaded replay above, this also
// exercises CoarseKVStore's and ShardedKVStore's own thread-safety).
TEST(DifferentialStress, ConcurrentDisjointKeyRangesMatchFinalState) {
    CoarseKVStore<int, int> coarse;
    ShardedKVStore<int, int> sharded;

    constexpr int kThreads = 8;
    constexpr int kKeysPerThread = 50;
    constexpr int kOpsPerThread = 2000;

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t] {
            int key_base = t * kKeysPerThread;
            auto ops = generate_ops(static_cast<unsigned>(1000 + t), kOpsPerThread, kKeysPerThread, 10);
            for (auto op : ops) {
                op.key += key_base;
                apply_op(coarse, op);
                apply_op(sharded, op);
            }
        });
    }
    for (auto& th : threads) {
        th.join();
    }

    EXPECT_EQ(sorted_snapshot(coarse), sorted_snapshot(sharded));
}

}  // namespace
