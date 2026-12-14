#include "zg/domain/validation.hpp"
#include "zg/domain/types.hpp"

#include <gtest/gtest.h>
#include <limits>
#include <cmath>

using namespace zg::domain;

// ── Helpers ────────────────────────────────────────────────────────────────

static constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
static constexpr double kInf = std::numeric_limits<double>::infinity();

static RobotState make_valid_robot_state() {
    RobotState s;
    s.robot_id               = RobotId{"robot-1"};
    s.monotonic_timestamp_ns = 1'000'000;
    s.x_m                    = 1.0;
    s.y_m                    = 2.0;
    s.heading_rad            = 0.0;
    s.linear_speed_mps       = 0.5;
    s.mode                   = RobotMode::NAVIGATING;
    s.health                 = RobotHealth::OK;
    s.localization_valid     = true;
    return s;
}

static Mission make_valid_mission() {
    Mission m;
    m.mission_id      = MissionId{"mission-1"};
    m.destination_id  = "ward-3";
    m.mission_type    = MissionType::SUPPLY_DELIVERY;
    m.priority        = MissionPriority::NORMAL;
    m.status          = MissionStatus::ACTIVE;
    m.authorized_zone_ids.push_back(ZoneId{"zone-a"});
    return m;
}

static Observation make_valid_observation() {
    Observation o;
    o.observation_id        = ObservationId{"obs-1"};
    o.source                = ObservationSource::SIMULATOR;
    o.capture_timestamp_ns  = 500'000;
    o.frame_sequence        = 1;
    o.confidence            = 0.9;
    o.sensor_healthy        = true;
    return o;
}

static ProposedAction make_valid_action() {
    ProposedAction a;
    a.action_id               = ActionId{"act-1"};
    a.robot_id                = RobotId{"robot-1"};
    a.mission_id              = MissionId{"mission-1"};
    a.kind                    = ActionKind::MOVE_SEGMENT;
    a.start_x_m               = 0.0;
    a.start_y_m               = 0.0;
    a.end_x_m                 = 5.0;
    a.end_y_m                 = 5.0;
    a.requested_speed_mps     = 1.0;
    a.creation_timestamp_ns   = 1'000'000;
    a.expiry_timestamp_ns     = 2'000'000;
    a.sequence                = 1;
    return a;
}

// ═══════════════════════════════════════════════════════════════════════════
// validate_robot_state
// ═══════════════════════════════════════════════════════════════════════════

TEST(ValidateRobotState, ValidInputReturnsOk) {
    const auto res = validate_robot_state(make_valid_robot_state());
    EXPECT_TRUE(res.ok()) << res.error();
}

TEST(ValidateRobotState, EmptyRobotIdFails) {
    auto s = make_valid_robot_state();
    s.robot_id = RobotId{""};
    const auto res = validate_robot_state(s);
    EXPECT_FALSE(res.ok());
}

TEST(ValidateRobotState, LeadingWhitespaceRobotIdFails) {
    auto s = make_valid_robot_state();
    s.robot_id = RobotId{" robot"};
    EXPECT_FALSE(validate_robot_state(s).ok());
}

TEST(ValidateRobotState, NanXmFails) {
    auto s = make_valid_robot_state();
    s.x_m = kNaN;
    const auto res = validate_robot_state(s);
    EXPECT_FALSE(res.ok());
}

TEST(ValidateRobotState, InfinityYmFails) {
    auto s = make_valid_robot_state();
    s.y_m = kInf;
    EXPECT_FALSE(validate_robot_state(s).ok());
}

TEST(ValidateRobotState, NegativeInfinityYmFails) {
    auto s = make_valid_robot_state();
    s.y_m = -kInf;
    EXPECT_FALSE(validate_robot_state(s).ok());
}

TEST(ValidateRobotState, NanHeadingFails) {
    auto s = make_valid_robot_state();
    s.heading_rad = kNaN;
    EXPECT_FALSE(validate_robot_state(s).ok());
}

TEST(ValidateRobotState, NegativeSpeedFails) {
    auto s = make_valid_robot_state();
    s.linear_speed_mps = -0.1;
    EXPECT_FALSE(validate_robot_state(s).ok());
}

TEST(ValidateRobotState, ZeroSpeedIsValid) {
    auto s = make_valid_robot_state();
    s.linear_speed_mps = 0.0;
    EXPECT_TRUE(validate_robot_state(s).ok());
}

TEST(ValidateRobotState, NanSpeedFails) {
    auto s = make_valid_robot_state();
    s.linear_speed_mps = kNaN;
    EXPECT_FALSE(validate_robot_state(s).ok());
}

TEST(ValidateRobotState, OptionalMissionIdEmptyStringFails) {
    auto s = make_valid_robot_state();
    s.mission_id = MissionId{""};
    EXPECT_FALSE(validate_robot_state(s).ok());
}

TEST(ValidateRobotState, OptionalMissionIdAbsentIsValid) {
    auto s = make_valid_robot_state();
    s.mission_id = std::nullopt;
    EXPECT_TRUE(validate_robot_state(s).ok());
}

// ═══════════════════════════════════════════════════════════════════════════
// validate_mission
// ═══════════════════════════════════════════════════════════════════════════

TEST(ValidateMission, ValidInputReturnsOk) {
    EXPECT_TRUE(validate_mission(make_valid_mission()).ok());
}

TEST(ValidateMission, EmptyMissionIdFails) {
    auto m = make_valid_mission();
    m.mission_id = MissionId{""};
    EXPECT_FALSE(validate_mission(m).ok());
}

TEST(ValidateMission, EmptyDestinationIdFails) {
    auto m = make_valid_mission();
    m.destination_id = "";
    EXPECT_FALSE(validate_mission(m).ok());
}

TEST(ValidateMission, EmptyZoneIdInListFails) {
    auto m = make_valid_mission();
    m.authorized_zone_ids.push_back(ZoneId{""});
    EXPECT_FALSE(validate_mission(m).ok());
}

TEST(ValidateMission, NoZonesIsValid) {
    auto m = make_valid_mission();
    m.authorized_zone_ids.clear();
    EXPECT_TRUE(validate_mission(m).ok());
}

// ═══════════════════════════════════════════════════════════════════════════
// validate_observation
// ═══════════════════════════════════════════════════════════════════════════

TEST(ValidateObservation, ValidInputReturnsOk) {
    EXPECT_TRUE(validate_observation(make_valid_observation()).ok());
}

TEST(ValidateObservation, EmptyObservationIdFails) {
    auto o = make_valid_observation();
    o.observation_id = ObservationId{""};
    EXPECT_FALSE(validate_observation(o).ok());
}

TEST(ValidateObservation, ConfidenceAboveOneFails) {
    auto o = make_valid_observation();
    o.confidence = 1.1;
    EXPECT_FALSE(validate_observation(o).ok());
}

TEST(ValidateObservation, NegativeConfidenceFails) {
    auto o = make_valid_observation();
    o.confidence = -0.01;
    EXPECT_FALSE(validate_observation(o).ok());
}

TEST(ValidateObservation, ZeroConfidenceIsValid) {
    auto o = make_valid_observation();
    o.confidence = 0.0;
    EXPECT_TRUE(validate_observation(o).ok());
}

TEST(ValidateObservation, OneConfidenceIsValid) {
    auto o = make_valid_observation();
    o.confidence = 1.0;
    EXPECT_TRUE(validate_observation(o).ok());
}

TEST(ValidateObservation, DetectionWithEmptyIdFails) {
    auto o = make_valid_observation();
    Detection d;
    d.detection_id    = DetectionId{""};
    d.detection_class = DetectionClass::PERSON;
    d.confidence      = 0.8;
    o.detections.push_back(d);
    EXPECT_FALSE(validate_observation(o).ok());
}

TEST(ValidateObservation, DetectionWithNanMapXFails) {
    auto o = make_valid_observation();
    Detection d;
    d.detection_id    = DetectionId{"det-1"};
    d.detection_class = DetectionClass::PERSON;
    d.confidence      = 0.8;
    d.map_x_m         = kNaN;
    d.map_y_m         = 1.0;
    o.detections.push_back(d);
    EXPECT_FALSE(validate_observation(o).ok());
}

TEST(ValidateObservation, DetectionWithOnlyMapXFails) {
    // Both map_x_m and map_y_m must be present together.
    auto o = make_valid_observation();
    Detection d;
    d.detection_id    = DetectionId{"det-1"};
    d.detection_class = DetectionClass::PERSON;
    d.confidence      = 0.5;
    d.map_x_m         = 1.0;
    // map_y_m deliberately absent
    o.detections.push_back(d);
    EXPECT_FALSE(validate_observation(o).ok());
}

TEST(ValidateObservation, DetectionWithBothMapCoordsIsValid) {
    auto o = make_valid_observation();
    Detection d;
    d.detection_id    = DetectionId{"det-1"};
    d.detection_class = DetectionClass::PERSON;
    d.confidence      = 0.75;
    d.map_x_m         = 2.5;
    d.map_y_m         = 3.5;
    o.detections.push_back(d);
    EXPECT_TRUE(validate_observation(o).ok());
}

// ═══════════════════════════════════════════════════════════════════════════
// validate_proposed_action
// ═══════════════════════════════════════════════════════════════════════════

TEST(ValidateProposedAction, ValidInputReturnsOk) {
    EXPECT_TRUE(validate_proposed_action(make_valid_action()).ok());
}

TEST(ValidateProposedAction, EmptyActionIdFails) {
    auto a = make_valid_action();
    a.action_id = ActionId{""};
    EXPECT_FALSE(validate_proposed_action(a).ok());
}

TEST(ValidateProposedAction, EmptyRobotIdFails) {
    auto a = make_valid_action();
    a.robot_id = RobotId{""};
    EXPECT_FALSE(validate_proposed_action(a).ok());
}

TEST(ValidateProposedAction, EmptyMissionIdFails) {
    auto a = make_valid_action();
    a.mission_id = MissionId{""};
    EXPECT_FALSE(validate_proposed_action(a).ok());
}

TEST(ValidateProposedAction, NanStartXFails) {
    auto a = make_valid_action();
    a.start_x_m = kNaN;
    EXPECT_FALSE(validate_proposed_action(a).ok());
}

TEST(ValidateProposedAction, InfinityEndYFails) {
    auto a = make_valid_action();
    a.end_y_m = kInf;
    EXPECT_FALSE(validate_proposed_action(a).ok());
}

TEST(ValidateProposedAction, NegativeSpeedFails) {
    auto a = make_valid_action();
    a.requested_speed_mps = -1.0;
    EXPECT_FALSE(validate_proposed_action(a).ok());
}

TEST(ValidateProposedAction, ExpiryEqualCreationFails) {
    auto a = make_valid_action();
    a.expiry_timestamp_ns = a.creation_timestamp_ns;
    EXPECT_FALSE(validate_proposed_action(a).ok());
}

TEST(ValidateProposedAction, ExpiryLessThanCreationFails) {
    auto a = make_valid_action();
    a.expiry_timestamp_ns = a.creation_timestamp_ns - 1;
    EXPECT_FALSE(validate_proposed_action(a).ok());
}

TEST(ValidateProposedAction, ZeroSpeedIsValid) {
    auto a = make_valid_action();
    a.requested_speed_mps = 0.0;
    EXPECT_TRUE(validate_proposed_action(a).ok());
}

TEST(ValidateProposedAction, NanSpeedFails) {
    auto a = make_valid_action();
    a.requested_speed_mps = kNaN;
    EXPECT_FALSE(validate_proposed_action(a).ok());
}
