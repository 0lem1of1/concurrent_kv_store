#include <ckv/sharded_store.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>

namespace {

using ckv::Config;
using ckv::ShardedKVStore;

using StringStore = ShardedKVStore<std::string, int>;

TEST(ShardedKVStore, DefaultShardCountIsPowerOfTwo) {
    StringStore store;
    std::size_t n = store.shard_count();
    EXPECT_GT(n, 0u);
    EXPECT_EQ(n & (n - 1), 0u);
}

TEST(ShardedKVStore, ExplicitShardCountRoundsUpToPowerOfTwo) {
    Config cfg;
    cfg.shard_count = 5;
    StringStore store(cfg);
    EXPECT_EQ(store.shard_count(), 8u);
}

TEST(ShardedKVStore, ExplicitPowerOfTwoShardCountIsUnchanged) {
    Config cfg;
    cfg.shard_count = 16;
    StringStore store(cfg);
    EXPECT_EQ(store.shard_count(), 16u);
}

TEST(ShardedKVStore, PutThenGetRoundTrips) {
    StringStore store;
    EXPECT_TRUE(store.put("a", 1));
    ASSERT_TRUE(store.get("a").has_value());
    EXPECT_EQ(*store.get("a"), 1);
}

TEST(ShardedKVStore, EraseRemovesKey) {
    StringStore store;
    store.put("a", 1);
    EXPECT_TRUE(store.erase("a"));
    EXPECT_FALSE(store.contains("a"));
}

TEST(ShardedKVStore, KeysDistributeAcrossShards) {
    Config cfg;
    cfg.shard_count = 8;
    StringStore store(cfg);
    for (int i = 0; i < 200; ++i) {
        store.put("key" + std::to_string(i), i);
    }
    EXPECT_EQ(store.size(), 200u);
}

TEST(ShardedKVStore, SnapshotReturnsAllEntriesAcrossShards) {
    Config cfg;
    cfg.shard_count = 8;
    StringStore store(cfg);
    for (int i = 0; i < 50; ++i) {
        store.put("key" + std::to_string(i), i);
    }
    auto snap = store.snapshot();
    EXPECT_EQ(snap.size(), 50u);
}

TEST(ShardedKVStore, ForEachVisitsAllEntriesAcrossShards) {
    Config cfg;
    cfg.shard_count = 8;
    StringStore store(cfg);
    for (int i = 0; i < 50; ++i) {
        store.put("key" + std::to_string(i), i);
    }
    int sum = 0;
    store.for_each([&sum](const std::string&, int v) { sum += v; });
    EXPECT_EQ(sum, 50 * 49 / 2);
}

TEST(ShardedKVStore, SizeSumsAcrossShards) {
    Config cfg;
    cfg.shard_count = 8;
    StringStore store(cfg);
    EXPECT_EQ(store.size(), 0u);
    for (int i = 0; i < 30; ++i) {
        store.put("key" + std::to_string(i), i);
    }
    EXPECT_EQ(store.size(), 30u);
    store.erase("key0");
    EXPECT_EQ(store.size(), 29u);
}

TEST(ShardedKVStore, StatsCountOperations) {
    StringStore store;
    store.put("a", 1);
    store.get("a");
    store.get("missing");
    store.erase("a");

    auto s = store.stats();
    EXPECT_EQ(s.put_count, 1u);
    EXPECT_EQ(s.get_count, 2u);
    EXPECT_EQ(s.erase_count, 1u);
    EXPECT_EQ(s.hit_count, 1u);
    EXPECT_EQ(s.miss_count, 1u);
}

}  // namespace
