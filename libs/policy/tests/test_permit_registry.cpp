#include "zg/policy/permit_registry.hpp"
#include "zg/domain/types.hpp"
#include "zg/domain/enums.hpp"

#include <gtest/gtest.h>

// ===========================================================================
//  Helpers
// ===========================================================================

namespace {

using namespace zg::domain;
using namespace zg::policy;

// Build a minimal valid Permit for the given robot/action/sequence.
Permit make_permit(const std::string& robot   = "robot-01",
                   const std::string& action  = "action-01",
                   int64_t            seq     = 1,
                   const std::string& hash    = "abc123",
                   int64_t            expiry  = 2'000'000'000LL)
{
    Permit p;
    p.robot_id.value  = robot;
    p.action_id.value = action;
    p.sequence        = seq;
    p.policy_hash     = hash;
    p.expiry_ns       = expiry;
    return p;
}

// Build a minimal valid ProposedAction matching the permit above.
ProposedAction make_action(const std::string& robot   = "robot-01",
                            const std::string& action  = "action-01",
                            int64_t            seq     = 1)
{
    ProposedAction a;
    a.robot_id.value       = robot;
    a.action_id.value      = action;
    a.mission_id.value     = "mission-01";
    a.kind                 = ActionKind::MOVE_SEGMENT;
    a.start_x_m            = 0.0;
    a.start_y_m            = 0.0;
    a.end_x_m              = 1.0;
    a.end_y_m              = 0.0;
    a.requested_speed_mps  = 0.3;
    a.creation_timestamp_ns = 500'000'000LL;
    a.expiry_timestamp_ns   = 2'000'000'000LL;
    a.sequence             = seq;
    return a;
}

}  // namespace

// ===========================================================================
//  store + get round trip
// ===========================================================================

TEST(PermitRegistry, StoreAndGetRoundTrip) {
    PermitRegistry reg;
    const Permit p = make_permit();

    reg.store(p);

    const auto retrieved = reg.get(RobotId{"robot-01"});
    ASSERT_TRUE(retrieved.has_value());
    EXPECT_EQ(retrieved->action_id.value, p.action_id.value);
    EXPECT_EQ(retrieved->robot_id.value,  p.robot_id.value);
    EXPECT_EQ(retrieved->sequence,        p.sequence);
    EXPECT_EQ(retrieved->policy_hash,     p.policy_hash);
    EXPECT_EQ(retrieved->expiry_ns,       p.expiry_ns);
}

// ===========================================================================
//  get returns nullopt when no permit stored
// ===========================================================================

TEST(PermitRegistry, GetUnknownRobotReturnsNullopt) {
    PermitRegistry reg;
    EXPECT_FALSE(reg.get(RobotId{"no-such-robot"}).has_value());
}

// ===========================================================================
//  store overwrites existing permit for the same robot
// ===========================================================================

TEST(PermitRegistry, StoreOverwritesExistingPermit) {
    PermitRegistry reg;

    reg.store(make_permit("robot-01", "action-01", 1, "hash-v1"));
    reg.store(make_permit("robot-01", "action-02", 2, "hash-v2"));

    const auto retrieved = reg.get(RobotId{"robot-01"});
    ASSERT_TRUE(retrieved.has_value());
    EXPECT_EQ(retrieved->action_id.value, "action-02");
    EXPECT_EQ(retrieved->sequence,        2);
    EXPECT_EQ(retrieved->policy_hash,     "hash-v2");
}

// ===========================================================================
//  invalidate removes the permit for a specific robot
// ===========================================================================

TEST(PermitRegistry, InvalidateRemovesPermit) {
    PermitRegistry reg;
    reg.store(make_permit("robot-01"));

    reg.invalidate(RobotId{"robot-01"});

    EXPECT_FALSE(reg.get(RobotId{"robot-01"}).has_value());
}

// ===========================================================================
//  invalidate on unknown robot is a no-op (does not throw)
// ===========================================================================

TEST(PermitRegistry, InvalidateUnknownRobotIsNoOp) {
    PermitRegistry reg;
    EXPECT_NO_THROW(reg.invalidate(RobotId{"ghost"}));
    EXPECT_EQ(reg.size(), 0u);
}

// ===========================================================================
//  invalidate_all removes all permits
// ===========================================================================

TEST(PermitRegistry, InvalidateAllClearsEverything) {
    PermitRegistry reg;
    reg.store(make_permit("robot-01", "action-01"));
    reg.store(make_permit("robot-02", "action-02"));
    reg.store(make_permit("robot-03", "action-03"));

    EXPECT_EQ(reg.size(), 3u);
    reg.invalidate_all();
    EXPECT_EQ(reg.size(), 0u);

    EXPECT_FALSE(reg.get(RobotId{"robot-01"}).has_value());
    EXPECT_FALSE(reg.get(RobotId{"robot-02"}).has_value());
    EXPECT_FALSE(reg.get(RobotId{"robot-03"}).has_value());
}

// ===========================================================================
//  has_valid_permit: valid, non-expired permit returns true
// ===========================================================================

TEST(PermitRegistry, HasValidPermitReturnsTrueForMatch) {
    PermitRegistry reg;
    reg.store(make_permit("robot-01", "action-01", 1, "abc123", 2'000'000'000LL));

    const auto action = make_action("robot-01", "action-01", 1);
    // now_ns = 1 s < expiry 2 s
    EXPECT_TRUE(reg.has_valid_permit(action, "abc123", 1'000'000'000LL));
}

// ===========================================================================
//  has_valid_permit: expired permit returns false
// ===========================================================================

TEST(PermitRegistry, HasValidPermitReturnsFalseWhenExpired) {
    PermitRegistry reg;
    // expiry = 500 ms
    reg.store(make_permit("robot-01", "action-01", 1, "abc123", 500'000'000LL));

    const auto action = make_action("robot-01", "action-01", 1);
    // now_ns = 1 s > expiry 0.5 s
    EXPECT_FALSE(reg.has_valid_permit(action, "abc123", 1'000'000'000LL));
}

// ===========================================================================
//  has_valid_permit: wrong policy hash returns false
// ===========================================================================

TEST(PermitRegistry, HasValidPermitReturnsFalseForWrongPolicyHash) {
    PermitRegistry reg;
    reg.store(make_permit("robot-01", "action-01", 1, "correct-hash", 2'000'000'000LL));

    const auto action = make_action("robot-01", "action-01", 1);
    EXPECT_FALSE(reg.has_valid_permit(action, "wrong-hash", 1'000'000'000LL));
}

// ===========================================================================
//  has_valid_permit: sequence mismatch returns false
// ===========================================================================

TEST(PermitRegistry, HasValidPermitReturnsFalseForSequenceMismatch) {
    PermitRegistry reg;
    // stored: seq=1
    reg.store(make_permit("robot-01", "action-01", 1, "abc123", 2'000'000'000LL));

    // query: seq=2
    const auto action = make_action("robot-01", "action-01", 2);
    EXPECT_FALSE(reg.has_valid_permit(action, "abc123", 1'000'000'000LL));
}

// ===========================================================================
//  has_valid_permit: action_id mismatch returns false
// ===========================================================================

TEST(PermitRegistry, HasValidPermitReturnsFalseForActionIdMismatch) {
    PermitRegistry reg;
    reg.store(make_permit("robot-01", "action-01", 1, "abc123", 2'000'000'000LL));

    const auto action = make_action("robot-01", "action-99", 1);
    EXPECT_FALSE(reg.has_valid_permit(action, "abc123", 1'000'000'000LL));
}

// ===========================================================================
//  has_valid_permit: no stored permit at all returns false
// ===========================================================================

TEST(PermitRegistry, HasValidPermitReturnsFalseWhenNoPermitStored) {
    PermitRegistry reg;
    const auto action = make_action();
    EXPECT_FALSE(reg.has_valid_permit(action, "abc123", 1'000'000'000LL));
}

// ===========================================================================
//  has_valid_permit: false after invalidate
// ===========================================================================

TEST(PermitRegistry, HasValidPermitFalseAfterInvalidate) {
    PermitRegistry reg;
    reg.store(make_permit("robot-01", "action-01", 1, "abc123", 2'000'000'000LL));

    reg.invalidate(RobotId{"robot-01"});

    const auto action = make_action("robot-01", "action-01", 1);
    EXPECT_FALSE(reg.has_valid_permit(action, "abc123", 1'000'000'000LL));
}

// ===========================================================================
//  has_valid_permit: false after invalidate_all (emergency scenario)
// ===========================================================================

TEST(PermitRegistry, HasValidPermitFalseAfterInvalidateAll) {
    PermitRegistry reg;
    reg.store(make_permit("robot-01", "action-01", 1, "abc123", 2'000'000'000LL));
    reg.store(make_permit("robot-02", "action-02", 1, "abc123", 2'000'000'000LL));

    // Emergency: invalidate all outstanding permits
    reg.invalidate_all();

    EXPECT_FALSE(reg.has_valid_permit(
        make_action("robot-01", "action-01", 1), "abc123", 1'000'000'000LL));
    EXPECT_FALSE(reg.has_valid_permit(
        make_action("robot-02", "action-02", 1), "abc123", 1'000'000'000LL));
}

// ===========================================================================
//  Multiple robots: each keeps its own permit independently
// ===========================================================================

TEST(PermitRegistry, MultipleRobotsIndependent) {
    PermitRegistry reg;
    reg.store(make_permit("robot-01", "action-A", 10, "hash-A", 3'000'000'000LL));
    reg.store(make_permit("robot-02", "action-B", 20, "hash-B", 3'000'000'000LL));

    // Both should be retrievable
    const auto p1 = reg.get(RobotId{"robot-01"});
    const auto p2 = reg.get(RobotId{"robot-02"});

    ASSERT_TRUE(p1.has_value());
    ASSERT_TRUE(p2.has_value());

    EXPECT_EQ(p1->action_id.value, "action-A");
    EXPECT_EQ(p2->action_id.value, "action-B");

    // Invalidating robot-01 must not affect robot-02
    reg.invalidate(RobotId{"robot-01"});
    EXPECT_FALSE(reg.get(RobotId{"robot-01"}).has_value());
    EXPECT_TRUE(reg.get(RobotId{"robot-02"}).has_value());
}

// ===========================================================================
//  At-expiry boundary: permit expired exactly at now_ns (now >= expiry => expired)
// ===========================================================================

TEST(PermitRegistry, PermitExpiredAtExactBoundary) {
    PermitRegistry reg;
    // expiry = 1,000,000,000 ns
    reg.store(make_permit("robot-01", "action-01", 1, "abc123", 1'000'000'000LL));

    const auto action = make_action("robot-01", "action-01", 1);
    // is_current uses now_ns < expiry_ns, so now == expiry means expired
    EXPECT_FALSE(reg.has_valid_permit(action, "abc123", 1'000'000'000LL));
}
