#include "zg/domain/ids.hpp"

#include <gtest/gtest.h>

using zg::domain::is_valid_id;

// ── Empty string ───────────────────────────────────────────────────────────

TEST(IsValidId, EmptyStringIsInvalid) {
    EXPECT_FALSE(is_valid_id(""));
}

// ── Whitespace-only ────────────────────────────────────────────────────────

TEST(IsValidId, WhitespaceOnlyIsInvalid) {
    EXPECT_FALSE(is_valid_id(" "));
    EXPECT_FALSE(is_valid_id("\t"));
    EXPECT_FALSE(is_valid_id("   "));
}

// ── Leading whitespace ─────────────────────────────────────────────────────

TEST(IsValidId, LeadingSpaceIsInvalid) {
    EXPECT_FALSE(is_valid_id(" robot-1"));
}

TEST(IsValidId, LeadingTabIsInvalid) {
    EXPECT_FALSE(is_valid_id("\trobot-1"));
}

// ── Trailing whitespace ────────────────────────────────────────────────────

TEST(IsValidId, TrailingSpaceIsInvalid) {
    EXPECT_FALSE(is_valid_id("robot-1 "));
}

TEST(IsValidId, TrailingTabIsInvalid) {
    EXPECT_FALSE(is_valid_id("robot-1\t"));
}

// ── Valid IDs ──────────────────────────────────────────────────────────────

TEST(IsValidId, SimpleAlphanumericIsValid) {
    EXPECT_TRUE(is_valid_id("robot-1"));
}

TEST(IsValidId, UuidLikeIsValid) {
    EXPECT_TRUE(is_valid_id("550e8400-e29b-41d4-a716-446655440000"));
}

TEST(IsValidId, SingleCharIsValid) {
    EXPECT_TRUE(is_valid_id("x"));
}

TEST(IsValidId, SpaceInMiddleIsValid) {
    // Embedded whitespace is allowed; only leading/trailing is rejected.
    EXPECT_TRUE(is_valid_id("robot 1"));
}

// ── Strongly-typed ID equality ─────────────────────────────────────────────

TEST(RobotId, EqualityWorks) {
    const zg::domain::RobotId a{"r1"};
    const zg::domain::RobotId b{"r1"};
    const zg::domain::RobotId c{"r2"};
    EXPECT_EQ(a, b);
    EXPECT_NE(a, c);
}

TEST(MissionId, EqualityWorks) {
    const zg::domain::MissionId a{"m1"};
    const zg::domain::MissionId b{"m1"};
    EXPECT_EQ(a, b);
}
