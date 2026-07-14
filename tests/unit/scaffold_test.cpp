// Proves the build/test/sanitizer pipeline works end to end.
// Delete once real ckv unit tests (Phase 1) land in this directory.
#include <gtest/gtest.h>

TEST(Scaffolding, BuildsAndRuns) {
    EXPECT_EQ(1 + 1, 2);
}
