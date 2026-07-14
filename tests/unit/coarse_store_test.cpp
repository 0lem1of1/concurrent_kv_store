#include <ckv/coarse_store.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>

namespace {

using ckv::CoarseKVStore;

using StringStore = CoarseKVStore<std::string, int>;

TEST(CoarseKVStore, GetOnEmptyStoreReturnsNullopt) {
    StringStore store;
    EXPECT_EQ(store.get("missing"), std::nullopt);
}

TEST(CoarseKVStore, PutThenGetRoundTrips) {
    StringStore store;
    EXPECT_TRUE(store.put("a", 1));
    ASSERT_TRUE(store.get("a").has_value());
    EXPECT_EQ(*store.get("a"), 1);
}

TEST(CoarseKVStore, PutReturnsFalseOnOverwrite) {
    StringStore store;
    EXPECT_TRUE(store.put("a", 1));
    EXPECT_FALSE(store.put("a", 2));
    EXPECT_EQ(*store.get("a"), 2);
}

TEST(CoarseKVStore, EraseMissingKeyReturnsFalse) {
    StringStore store;
    EXPECT_FALSE(store.erase("missing"));
}

TEST(CoarseKVStore, EraseExistingKeyReturnsTrueAndRemoves) {
    StringStore store;
    store.put("a", 1);
    EXPECT_TRUE(store.erase("a"));
    EXPECT_FALSE(store.contains("a"));
    EXPECT_FALSE(store.erase("a"));
}

TEST(CoarseKVStore, Contains) {
    StringStore store;
    EXPECT_FALSE(store.contains("a"));
    store.put("a", 1);
    EXPECT_TRUE(store.contains("a"));
}

TEST(CoarseKVStore, PutIfAbsentInsertsOnlyWhenMissing) {
    StringStore store;
    EXPECT_TRUE(store.put_if_absent("a", 1));
    EXPECT_EQ(*store.get("a"), 1);
    EXPECT_FALSE(store.put_if_absent("a", 2));
    EXPECT_EQ(*store.get("a"), 1);
}

TEST(CoarseKVStore, CompareAndSwapSucceedsWhenExpectedMatches) {
    StringStore store;
    store.put("a", 1);
    EXPECT_TRUE(store.compare_and_swap("a", 1, 2));
    EXPECT_EQ(*store.get("a"), 2);
}

TEST(CoarseKVStore, CompareAndSwapFailsWhenExpectedMismatches) {
    StringStore store;
    store.put("a", 1);
    EXPECT_FALSE(store.compare_and_swap("a", 99, 2));
    EXPECT_EQ(*store.get("a"), 1);
}

TEST(CoarseKVStore, CompareAndSwapFailsOnMissingKey) {
    StringStore store;
    EXPECT_FALSE(store.compare_and_swap("missing", 1, 2));
}

TEST(CoarseKVStore, UpdateInsertsWhenCallbackEngagesOptional) {
    StringStore store;
    store.update("a", [](std::optional<int>& v) { v = 42; });
    EXPECT_EQ(*store.get("a"), 42);
}

TEST(CoarseKVStore, UpdateModifiesExistingValue) {
    StringStore store;
    store.put("a", 1);
    store.update("a", [](std::optional<int>& v) { *v += 1; });
    EXPECT_EQ(*store.get("a"), 2);
}

TEST(CoarseKVStore, UpdateErasesWhenCallbackClearsOptional) {
    StringStore store;
    store.put("a", 1);
    store.update("a", [](std::optional<int>& v) { v.reset(); });
    EXPECT_FALSE(store.contains("a"));
}

TEST(CoarseKVStore, UpdateOnMissingKeyThatStaysEmptyIsNoop) {
    StringStore store;
    store.update("a", [](std::optional<int>&) {});
    EXPECT_FALSE(store.contains("a"));
}

TEST(CoarseKVStore, SizeTracksEntries) {
    StringStore store;
    EXPECT_EQ(store.size(), 0u);
    store.put("a", 1);
    store.put("b", 2);
    EXPECT_EQ(store.size(), 2u);
    store.erase("a");
    EXPECT_EQ(store.size(), 1u);
}

TEST(CoarseKVStore, SnapshotReturnsAllEntries) {
    StringStore store;
    store.put("a", 1);
    store.put("b", 2);
    auto snap = store.snapshot();
    EXPECT_EQ(snap.size(), 2u);
    std::sort(snap.begin(), snap.end());
    EXPECT_EQ(snap[0], (std::pair<std::string, int>{"a", 1}));
    EXPECT_EQ(snap[1], (std::pair<std::string, int>{"b", 2}));
}

TEST(CoarseKVStore, ForEachVisitsAllEntries) {
    StringStore store;
    store.put("a", 1);
    store.put("b", 2);
    int sum = 0;
    store.for_each([&sum](const std::string&, int v) { sum += v; });
    EXPECT_EQ(sum, 3);
}

TEST(CoarseKVStore, StatsCountOperations) {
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
