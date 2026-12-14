// CRITICAL: Tests that the simulator NEVER advances without a valid permit

#include <gtest/gtest.h>
#include "zg/simulator/robot_sim.hpp"
#include "zg/simulator/hospital_map.hpp"

// ── Helpers ──────────────────────────────────────────────────────────────────

static constexpr const char* kPolicyHash = "aabbccdd1122334455667788990011223344556677889900aabbccdd11223344";
static constexpr int64_t     kNowNs      = 1'000'000'000LL;  // 1 s

static zg::domain::ProposedAction make_action(
    const std::string& action_id,
    const std::string& robot_id,
    int64_t            sequence,
    zg::geometry::Point2D from = { 1.0, 5.0 },
    zg::geometry::Point2D to   = { 9.0, 5.0 })
{
    zg::domain::ProposedAction a;
    a.action_id               = { action_id };
    a.robot_id                = { robot_id };
    a.mission_id              = { "mission-0" };
    a.kind                    = zg::domain::ActionKind::MOVE_SEGMENT;
    a.start_x_m               = from.x;
    a.start_y_m               = from.y;
    a.end_x_m                 = to.x;
    a.end_y_m                 = to.y;
    a.requested_speed_mps     = 0.5;
    a.sequence                = sequence;
    a.creation_timestamp_ns   = kNowNs;
    a.expiry_timestamp_ns     = kNowNs + 2'000'000'000LL;
    return a;
}

static zg::domain::Permit make_permit(
    const std::string& action_id,
    const std::string& robot_id,
    int64_t            sequence,
    const std::string& policy_hash = kPolicyHash,
    int64_t            expiry_ns   = kNowNs + 1'500'000'000LL)
{
    zg::domain::Permit p;
    p.action_id  = { action_id };
    p.robot_id   = { robot_id };
    p.sequence   = sequence;
    p.policy_hash = policy_hash;
    p.expiry_ns  = expiry_ns;
    return p;
}

// ── Tests ─────────────────────────────────────────────────────────────────────

TEST(SimPermitGate, CorrectPermitAdvances) {
    zg::simulator::RobotSimulator sim(
        { "robot-01" }, { 1.0, 5.0 }, kPolicyHash);

    auto action = make_action("act-1", "robot-01", 1);
    auto permit = make_permit("act-1", "robot-01", 1);

    const double x_before = sim.state().x_m;
    const double y_before = sim.state().y_m;

    bool ok = sim.execute_if_permitted(action, permit, kNowNs);

    EXPECT_TRUE(ok);
    // Position must have advanced to the action end point
    EXPECT_DOUBLE_EQ(sim.state().x_m, 9.0);
    EXPECT_DOUBLE_EQ(sim.state().y_m, 5.0);
    // Position changed
    EXPECT_NE(sim.state().x_m, x_before);
}

TEST(SimPermitGate, WrongActionIdBlocks) {
    zg::simulator::RobotSimulator sim(
        { "robot-01" }, { 1.0, 5.0 }, kPolicyHash);

    auto action = make_action("act-correct", "robot-01", 1);
    // Permit refers to a DIFFERENT action_id
    auto permit = make_permit("act-WRONG", "robot-01", 1);

    const double x_before = sim.state().x_m;

    bool ok = sim.execute_if_permitted(action, permit, kNowNs);

    EXPECT_FALSE(ok);
    EXPECT_DOUBLE_EQ(sim.state().x_m, x_before);  // position unchanged
}

TEST(SimPermitGate, WrongSequenceBlocks) {
    zg::simulator::RobotSimulator sim(
        { "robot-01" }, { 1.0, 5.0 }, kPolicyHash);

    auto action = make_action("act-1", "robot-01", 42);
    // Permit has wrong sequence
    auto permit = make_permit("act-1", "robot-01", 99 /*wrong*/);

    const double x_before = sim.state().x_m;

    bool ok = sim.execute_if_permitted(action, permit, kNowNs);

    EXPECT_FALSE(ok);
    EXPECT_DOUBLE_EQ(sim.state().x_m, x_before);
}

TEST(SimPermitGate, ExpiredPermitBlocks) {
    zg::simulator::RobotSimulator sim(
        { "robot-01" }, { 1.0, 5.0 }, kPolicyHash);

    auto action = make_action("act-1", "robot-01", 1);
    // Permit expired 1 ns before now
    auto permit = make_permit("act-1", "robot-01", 1,
                              kPolicyHash, kNowNs - 1LL /*expired*/);

    const double x_before = sim.state().x_m;

    bool ok = sim.execute_if_permitted(action, permit, kNowNs);

    EXPECT_FALSE(ok);
    EXPECT_DOUBLE_EQ(sim.state().x_m, x_before);
}

TEST(SimPermitGate, EmergencyBetweenPermitAndExecution) {
    zg::simulator::RobotSimulator sim(
        { "robot-01" }, { 1.0, 5.0 }, kPolicyHash);

    auto action = make_action("act-1", "robot-01", 1);
    auto permit = make_permit("act-1", "robot-01", 1);

    // Emergency asserted BEFORE execution attempt
    sim.assert_emergency();

    EXPECT_EQ(sim.state().mode, zg::domain::RobotMode::E_STOP);

    const double x_before = sim.state().x_m;

    bool ok = sim.execute_if_permitted(action, permit, kNowNs);

    EXPECT_FALSE(ok);
    EXPECT_DOUBLE_EQ(sim.state().x_m, x_before);  // position unchanged
    EXPECT_EQ(sim.state().mode, zg::domain::RobotMode::E_STOP);
}

TEST(SimPermitGate, WrongPolicyHashBlocks) {
    // Simulator stores "correct-hash"; permit carries "wrong-hash"
    zg::simulator::RobotSimulator sim(
        { "robot-01" }, { 1.0, 5.0 }, "correct-hash");

    auto action = make_action("act-1", "robot-01", 1);
    auto permit = make_permit("act-1", "robot-01", 1, "wrong-hash");

    const double x_before = sim.state().x_m;

    bool ok = sim.execute_if_permitted(action, permit, kNowNs);

    EXPECT_FALSE(ok);
    EXPECT_DOUBLE_EQ(sim.state().x_m, x_before);
}

TEST(SimPermitGate, WrongRobotIdBlocks) {
    zg::simulator::RobotSimulator sim(
        { "robot-01" }, { 1.0, 5.0 }, kPolicyHash);

    auto action = make_action("act-1", "robot-01", 1);
    // Permit is issued for a different robot
    auto permit = make_permit("act-1", "robot-99" /*wrong*/, 1);

    const double x_before = sim.state().x_m;

    bool ok = sim.execute_if_permitted(action, permit, kNowNs);

    EXPECT_FALSE(ok);
    EXPECT_DOUBLE_EQ(sim.state().x_m, x_before);
}
