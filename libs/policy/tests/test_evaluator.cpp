#include "zg/policy/evaluator.hpp"
#include "zg/policy/evaluation_context.hpp"
#include "zg/policy/policy_config.hpp"
#include "zg/domain/types.hpp"
#include "zg/domain/enums.hpp"
#include "zg/geometry/polygon.hpp"

#include <gtest/gtest.h>
#include <algorithm>
#include <limits>

// ===========================================================================
//  Test Fixtures and Helpers
// ===========================================================================

namespace {

using namespace zg::domain;
using namespace zg::policy;
using namespace zg::geometry;

// ---------------------------------------------------------------------------
// Build a minimal valid PolicyConfig for a 20x20 m map with:
//   - one RESTRICTED zone in the top-right quadrant
//   - schema_version "1.0"
// ---------------------------------------------------------------------------
PolicyConfig make_valid_config() {
    PolicyConfig cfg;
    cfg.schema_version                = "1.0";
    cfg.policy_id                     = "test-policy";
    cfg.policy_version                = "1.0.0";
    cfg.simulation_only               = true;
    cfg.max_observation_age_ms        = 250;
    cfg.minimum_observation_confidence = 0.65;
    cfg.max_linear_speed_mps          = 0.6;
    cfg.protective_radius_m           = 1.2;
    cfg.default_on_stale_observation  = "INDETERMINATE";
    cfg.policy_hash                   = "deadbeef";

    // Map: 20 m × 20 m
    cfg.map_bounds.min_x = 0.0;
    cfg.map_bounds.min_y = 0.0;
    cfg.map_bounds.max_x = 20.0;
    cfg.map_bounds.max_y = 20.0;

    // Restricted zone: top-right quadrant (10–20 x, 10–20 y)
    ZoneDefinition restricted;
    restricted.zone_id.value = "zone-restricted-01";
    restricted.kind          = ZoneKind::RESTRICTED;
    restricted.boundary.vertices = {
        {10.0, 10.0}, {20.0, 10.0}, {20.0, 20.0}, {10.0, 20.0}
    };
    cfg.zones.push_back(restricted);

    return cfg;
}

// ---------------------------------------------------------------------------
// Build a minimal valid Observation (fresh, confident, healthy, no detections)
// ---------------------------------------------------------------------------
Observation make_clear_observation(const std::string& id = "obs-01") {
    Observation obs;
    obs.observation_id.value  = id;
    obs.source                = ObservationSource::SIMULATOR;
    obs.capture_timestamp_ns  = 1'000'000'000LL;  // 1 s
    obs.frame_sequence        = 1;
    obs.confidence            = 0.95;
    obs.sensor_healthy        = true;
    return obs;
}

// ---------------------------------------------------------------------------
// Build the "clear corridor" EvaluationContext — passes all 9 rules.
//
// Segment: (1, 1) -> (5, 1)  (bottom-left, well within map, no zone)
// ---------------------------------------------------------------------------
EvaluationContext make_clear_corridor_ctx() {
    static PolicyConfig cfg = make_valid_config();

    EvaluationContext ctx;
    ctx.config = &cfg;

    // evaluation timestamp: 1.1 s (observations are 100 ms old)
    ctx.evaluation_timestamp_ns = 1'100'000'000LL;

    // Robot — healthy, localized, navigating
    ctx.robot_state.robot_id.value       = "robot-01";
    ctx.robot_state.monotonic_timestamp_ns = 1'000'000'000LL;
    ctx.robot_state.x_m                  = 1.0;
    ctx.robot_state.y_m                  = 1.0;
    ctx.robot_state.heading_rad          = 0.0;
    ctx.robot_state.linear_speed_mps     = 0.3;
    ctx.robot_state.mode                 = RobotMode::NAVIGATING;
    ctx.robot_state.health               = RobotHealth::OK;
    ctx.robot_state.localization_valid   = true;
    ctx.robot_state.mission_id           = MissionId{"mission-01"};

    // Mission — active, authorized for no restricted zones
    Mission m;
    m.mission_id.value = "mission-01";
    m.destination_id   = "ward-A";
    m.mission_type     = MissionType::SUPPLY_DELIVERY;
    m.priority         = MissionPriority::NORMAL;
    m.status           = MissionStatus::ACTIVE;
    ctx.mission        = m;

    // ProposedAction — MOVE_SEGMENT from (1,1) to (5,1), speed 0.3 m/s
    ctx.proposed_action.action_id.value      = "action-01";
    ctx.proposed_action.robot_id.value       = "robot-01";
    ctx.proposed_action.mission_id.value     = "mission-01";
    ctx.proposed_action.kind                 = ActionKind::MOVE_SEGMENT;
    ctx.proposed_action.start_x_m           = 1.0;
    ctx.proposed_action.start_y_m           = 1.0;
    ctx.proposed_action.end_x_m             = 5.0;
    ctx.proposed_action.end_y_m             = 1.0;
    ctx.proposed_action.requested_speed_mps = 0.3;
    ctx.proposed_action.creation_timestamp_ns = 900'000'000LL;
    ctx.proposed_action.expiry_timestamp_ns   = 2'000'000'000LL;  // future
    ctx.proposed_action.sequence             = 1;

    ctx.last_sequence    = 0;
    ctx.emergency_latched = false;

    // One clear observation; age = 100 ms = 100,000,000 ns (< 250 ms limit)
    ctx.observations.push_back(make_clear_observation());
    ctx.observation_ages_ns.push_back(100'000'000LL);

    return ctx;
}

}  // namespace

// ===========================================================================
//  AC-01: Clear corridor, fresh observation, healthy robot, authorized mission
// ===========================================================================

TEST(PolicyEvaluator, AC01_ClearCorridorPermit) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::PERMIT);
    EXPECT_TRUE(d.permit.has_value());
    EXPECT_FALSE(d.plain_explanation.empty());
    EXPECT_EQ(d.permit->policy_hash, ctx.config->policy_hash);
    EXPECT_EQ(d.permit->sequence,    ctx.proposed_action.sequence);
    EXPECT_TRUE(d.simulation_only);
}

// ===========================================================================
//  AC-02: Segment crosses unauthorized restricted zone => REJECT
// ===========================================================================

TEST(PolicyEvaluator, AC02_RestrictedZoneReject) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();

    // Cross the restricted zone (top-right quadrant 10–20 x, 10–20 y)
    ctx.proposed_action.start_x_m = 5.0;
    ctx.proposed_action.start_y_m = 5.0;
    ctx.proposed_action.end_x_m   = 15.0;
    ctx.proposed_action.end_y_m   = 15.0;
    // Mission does NOT authorize the restricted zone

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::REJECT);
    EXPECT_FALSE(d.permit.has_value());

    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::RESTRICTED_ZONE_INTERSECTION) != rc.end());
}

// ===========================================================================
//  AC-02 negative: authorized mission may traverse restricted zone
// ===========================================================================

TEST(PolicyEvaluator, AC02_AuthorizedZonePermit) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();

    ctx.proposed_action.start_x_m = 5.0;
    ctx.proposed_action.start_y_m = 5.0;
    ctx.proposed_action.end_x_m   = 15.0;
    ctx.proposed_action.end_y_m   = 15.0;
    // Authorize the restricted zone in the mission
    ctx.mission->authorized_zone_ids.push_back(ZoneId{"zone-restricted-01"});

    const Decision d = ev.evaluate(ctx);
    EXPECT_EQ(d.verdict, Verdict::PERMIT);
    EXPECT_TRUE(d.permit.has_value());
}

// ===========================================================================
//  AC-03: Person in protective envelope => STOP_REQUESTED
// ===========================================================================

TEST(PolicyEvaluator, AC03_PersonInEnvelopeStop) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();

    // Place a person at (3, 1.5) — within 1.2 m of segment (1,1)-(5,1)
    Detection person;
    person.detection_id.value  = "det-person-01";
    person.detection_class     = DetectionClass::PERSON;
    person.map_x_m             = 3.0;
    person.map_y_m             = 1.5;    // 0.5 m from segment
    person.confidence          = 0.9;

    ctx.observations[0].detections.push_back(person);

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::STOP_REQUESTED);
    EXPECT_FALSE(d.permit.has_value());

    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE) != rc.end());
}

// ===========================================================================
//  AC-04: Stale observation => INDETERMINATE (never permit)
// ===========================================================================

TEST(PolicyEvaluator, AC04_StaleObservationIndeterminate) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();

    // Age = 300 ms = 300,000,000 ns > limit of 250 ms
    ctx.observation_ages_ns[0] = 300'000'000LL;

    const Decision d = ev.evaluate(ctx);

    EXPECT_NE(d.verdict, Verdict::PERMIT);
    EXPECT_EQ(d.verdict, Verdict::INDETERMINATE);
    EXPECT_FALSE(d.permit.has_value());

    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::OBSERVATION_STALE) != rc.end());
}

// ===========================================================================
//  AC-05: Localization invalid => non-permit
// ===========================================================================

TEST(PolicyEvaluator, AC05_LocalizationInvalidReject) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.robot_state.localization_valid = false;

    const Decision d = ev.evaluate(ctx);

    EXPECT_NE(d.verdict, Verdict::PERMIT);
    EXPECT_FALSE(d.permit.has_value());

    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::LOCALIZATION_INVALID) != rc.end());
}

// ===========================================================================
//  AC-06: Mission cancelled => REJECT
// ===========================================================================

TEST(PolicyEvaluator, AC06_MissionCancelledReject) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.mission->status = MissionStatus::CANCELLED;

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::REJECT);
    EXPECT_FALSE(d.permit.has_value());

    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::MISSION_NOT_ACTIVE) != rc.end());
}

// ===========================================================================
//  AC-07: Emergency asserted => STOP_REQUESTED; permit is nullopt
// ===========================================================================

TEST(PolicyEvaluator, AC07_EmergencyLatchedStop) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.emergency_latched = true;

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::STOP_REQUESTED);
    EXPECT_FALSE(d.permit.has_value());

    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::EMERGENCY_LATCHED) != rc.end());
}

// ===========================================================================
//  Rule precedence: emergency beats restricted zone
// ===========================================================================

TEST(PolicyEvaluator, Precedence_EmergencyBeatsRestrictedZone) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();

    // Both conditions: emergency latched AND restricted zone crossed
    ctx.emergency_latched         = true;
    ctx.proposed_action.start_x_m = 5.0;
    ctx.proposed_action.start_y_m = 5.0;
    ctx.proposed_action.end_x_m   = 15.0;
    ctx.proposed_action.end_y_m   = 15.0;

    const Decision d = ev.evaluate(ctx);

    // Emergency (step 3) must fire before restricted zone (step 7)
    EXPECT_EQ(d.verdict, Verdict::STOP_REQUESTED);
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::EMERGENCY_LATCHED) != rc.end());
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::RESTRICTED_ZONE_INTERSECTION) == rc.end());
}

// ===========================================================================
//  Rule precedence: emergency beats stale observation
// ===========================================================================

TEST(PolicyEvaluator, Precedence_EmergencyBeatsStaleObs) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();

    ctx.emergency_latched          = true;
    ctx.observation_ages_ns[0]     = 500'000'000LL;  // stale

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::STOP_REQUESTED);
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::EMERGENCY_LATCHED) != rc.end());
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::OBSERVATION_STALE) == rc.end());
}

// ===========================================================================
//  Duplicate sequence => REJECT + DUPLICATE_SEQUENCE
// ===========================================================================

TEST(PolicyEvaluator, DuplicateSequenceReject) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    // last_sequence == sequence (not strictly greater)
    ctx.last_sequence                    = 1;
    ctx.proposed_action.sequence         = 1;

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::REJECT);
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::DUPLICATE_SEQUENCE) != rc.end());
}

// ===========================================================================
//  Expired request => REJECT + REQUEST_EXPIRED
// ===========================================================================

TEST(PolicyEvaluator, ExpiredRequestReject) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    // Set creation in past, expiry also in past but > creation, eval_time > expiry
    ctx.proposed_action.creation_timestamp_ns = 500'000'000LL;  // 0.5 s
    ctx.proposed_action.expiry_timestamp_ns   = 800'000'000LL;  // 0.8 s
    // evaluation_timestamp_ns = 1'100'000'000LL (1.1 s) > expiry (0.8 s)
    // is_valid(): expiry (0.8s) > creation (0.5s) => OK
    // is_expired(1.1s): 1.1s >= 0.8s => true => REQUEST_EXPIRED

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::REJECT);
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::REQUEST_EXPIRED) != rc.end());
}

// ===========================================================================
//  DEGRADED health => non-permit (defaults to REJECT)
// ===========================================================================

TEST(PolicyEvaluator, DegradedHealthNonPermit) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.robot_state.health = RobotHealth::DEGRADED;

    const Decision d = ev.evaluate(ctx);

    EXPECT_NE(d.verdict, Verdict::PERMIT);
    EXPECT_FALSE(d.permit.has_value());
    // DEGRADED is handled as ROBOT_FAULT
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::ROBOT_FAULT) != rc.end());
}

// ===========================================================================
//  Speed exceeded => REJECT + SPEED_LIMIT_EXCEEDED
// ===========================================================================

TEST(PolicyEvaluator, SpeedExceededReject) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.proposed_action.requested_speed_mps = 1.5;  // > 0.6 m/s limit

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::REJECT);
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::SPEED_LIMIT_EXCEEDED) != rc.end());
}

// ===========================================================================
//  INDETERMINATE is never PERMIT
// ===========================================================================

TEST(PolicyEvaluator, IndeterminateIsNeverPermit) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    // Force INDETERMINATE by making observation stale
    ctx.observation_ages_ns[0] = 999'000'000LL;

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::INDETERMINATE);
    EXPECT_NE(d.verdict, Verdict::PERMIT);
    EXPECT_FALSE(d.permit.has_value());
}

// ===========================================================================
//  Missing mission => REJECT + MISSION_NOT_ACTIVE
// ===========================================================================

TEST(PolicyEvaluator, MissingMissionReject) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.mission = std::nullopt;

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::REJECT);
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::MISSION_NOT_ACTIVE) != rc.end());
}

// ===========================================================================
//  Determinism: same inputs => same verdict and reason codes
// ===========================================================================

TEST(PolicyEvaluator, Determinism_SameInputsSameOutput) {
    PolicyEvaluator ev;
    const EvaluationContext ctx = make_clear_corridor_ctx();

    const Decision d1 = ev.evaluate(ctx);
    const Decision d2 = ev.evaluate(ctx);

    EXPECT_EQ(d1.verdict, d2.verdict);
    EXPECT_EQ(d1.reason_codes, d2.reason_codes);
    EXPECT_EQ(d1.policy_hash, d2.policy_hash);
}

// ===========================================================================
//  Null config => INDETERMINATE + INVALID_REQUEST (not PERMIT)
// ===========================================================================

TEST(PolicyEvaluator, NullConfigIndeterminate) {
    PolicyEvaluator ev;
    // Build a minimal context with null config
    EvaluationContext ctx;
    ctx.config = nullptr;

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::INDETERMINATE);
    EXPECT_FALSE(d.permit.has_value());
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::INVALID_REQUEST) != rc.end());
}

// ===========================================================================
//  Low confidence observation => INDETERMINATE (never PERMIT)
// ===========================================================================

TEST(PolicyEvaluator, LowConfidenceObservationIndeterminate) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.observations[0].confidence = 0.50;  // < 0.65 minimum

    const Decision d = ev.evaluate(ctx);

    EXPECT_NE(d.verdict, Verdict::PERMIT);
    EXPECT_EQ(d.verdict, Verdict::INDETERMINATE);
    EXPECT_FALSE(d.permit.has_value());
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::OBSERVATION_LOW_CONFIDENCE) != rc.end());
}

// ===========================================================================
//  Missing observations => INDETERMINATE (never PERMIT)
// ===========================================================================

TEST(PolicyEvaluator, MissingObservationsIndeterminate) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.observations.clear();
    ctx.observation_ages_ns.clear();

    const Decision d = ev.evaluate(ctx);

    EXPECT_NE(d.verdict, Verdict::PERMIT);
    EXPECT_FALSE(d.permit.has_value());
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::OBSERVATION_MISSING) != rc.end());
}

// ===========================================================================
//  Obstacle (not person) in protective envelope => STOP_REQUESTED
// ===========================================================================

TEST(PolicyEvaluator, ObstacleInEnvelopeStop) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();

    Detection cart;
    cart.detection_id.value = "det-cart-01";
    cart.detection_class    = DetectionClass::CART;
    cart.map_x_m            = 3.0;
    cart.map_y_m            = 1.1;   // well within 1.2 m radius
    cart.confidence         = 0.9;

    ctx.observations[0].detections.push_back(cart);

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::STOP_REQUESTED);
    EXPECT_FALSE(d.permit.has_value());
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::OBSTACLE_IN_PROTECTIVE_ENVELOPE) != rc.end());
}

// ===========================================================================
//  Segment out of map bounds => REJECT + OUT_OF_MAP_BOUNDS
// ===========================================================================

TEST(PolicyEvaluator, OutOfMapBoundsReject) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.proposed_action.end_x_m = 25.0;  // map goes 0–20 m

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::REJECT);
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::OUT_OF_MAP_BOUNDS) != rc.end());
}

// ===========================================================================
//  Unsupported protocol version => REJECT + UNSUPPORTED_PROTOCOL
// ===========================================================================

TEST(PolicyEvaluator, UnsupportedProtocolReject) {
    static PolicyConfig bad_cfg = make_valid_config();
    bad_cfg.schema_version = "2.0";

    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.config = &bad_cfg;

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::REJECT);
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::UNSUPPORTED_PROTOCOL) != rc.end());
}

// ===========================================================================
//  E_STOP mode => REJECT (before mission/obs checks)
// ===========================================================================

TEST(PolicyEvaluator, EStopModeReject) {
    PolicyEvaluator ev;
    auto ctx = make_clear_corridor_ctx();
    ctx.robot_state.mode = RobotMode::E_STOP;

    const Decision d = ev.evaluate(ctx);

    EXPECT_EQ(d.verdict, Verdict::REJECT);
    const auto& rc = d.reason_codes;
    EXPECT_TRUE(std::find(rc.begin(), rc.end(),
        ReasonCode::ROBOT_FAULT) != rc.end());
}

// ===========================================================================
//  Permit fields are fully populated on PERMIT verdict
// ===========================================================================

TEST(PolicyEvaluator, PermitFieldsFullyPopulated) {
    PolicyEvaluator ev;
    const auto ctx = make_clear_corridor_ctx();
    const Decision d = ev.evaluate(ctx);

    ASSERT_EQ(d.verdict, Verdict::PERMIT);
    ASSERT_TRUE(d.permit.has_value());

    const Permit& p = *d.permit;
    EXPECT_EQ(p.action_id.value,  ctx.proposed_action.action_id.value);
    EXPECT_EQ(p.robot_id.value,   ctx.proposed_action.robot_id.value);
    EXPECT_EQ(p.sequence,         ctx.proposed_action.sequence);
    EXPECT_EQ(p.policy_hash,      ctx.config->policy_hash);
    EXPECT_EQ(p.expiry_ns,        ctx.proposed_action.expiry_timestamp_ns);
    EXPECT_TRUE(d.simulation_only);
    EXPECT_FALSE(d.plain_explanation.empty());
    EXPECT_EQ(d.observation_ids.size(), ctx.observations.size());
    EXPECT_EQ(d.observation_ages_ns.size(), ctx.observations.size());
}

// ===========================================================================
//  DETECTION_UNLOCALIZED: a detection without a usable map position must
//  fail closed.  Previously the envelope rule skipped it, so a person who
//  was seen but not placed could not stop the robot.
// ===========================================================================

namespace {

Detection unplaced(DetectionClass cls) {
    Detection d;
    d.detection_id.value = "det-unplaced";
    d.detection_class    = cls;
    d.confidence         = 0.9;   // no map_x_m / map_y_m
    return d;
}

bool has_code(const Decision& d, ReasonCode code) {
    return std::find(d.reason_codes.begin(), d.reason_codes.end(), code) != d.reason_codes.end();
}

}  // namespace

TEST(PolicyEvaluator, UnlocalizedPersonIsIndeterminateNotPermit) {
    auto ctx = make_clear_corridor_ctx();
    ctx.observations[0].detections.push_back(unplaced(DetectionClass::PERSON));
    const Decision d = PolicyEvaluator{}.evaluate(ctx);
    EXPECT_EQ(d.verdict, Verdict::INDETERMINATE);
    EXPECT_TRUE(has_code(d, ReasonCode::DETECTION_UNLOCALIZED));
    EXPECT_FALSE(d.permit.has_value());
}

TEST(PolicyEvaluator, PartialOrNonFinitePositionIsUnlocalized) {
    auto only_x = unplaced(DetectionClass::CART);
    only_x.map_x_m = 3.0;                         // y missing
    auto nan_y = unplaced(DetectionClass::PERSON);
    nan_y.map_x_m = 3.0;
    nan_y.map_y_m = std::numeric_limits<double>::quiet_NaN();
    auto inf_x = unplaced(DetectionClass::STATIC_OBSTACLE);
    inf_x.map_x_m = std::numeric_limits<double>::infinity();
    inf_x.map_y_m = 1.0;

    for (const auto& det : {only_x, nan_y, inf_x}) {
        auto ctx = make_clear_corridor_ctx();
        ctx.observations[0].detections.push_back(det);
        const Decision d = PolicyEvaluator{}.evaluate(ctx);
        EXPECT_EQ(d.verdict, Verdict::INDETERMINATE) << to_string(det.detection_class);
        EXPECT_TRUE(has_code(d, ReasonCode::DETECTION_UNLOCALIZED));
    }
}

TEST(PolicyEvaluator, UnlocalizedDetectionUsesConfiguredStopResponse) {
    auto ctx = make_clear_corridor_ctx();
    PolicyConfig stop_cfg = *ctx.config;
    stop_cfg.default_on_stale_observation = "STOP_REQUESTED";
    ctx.config = &stop_cfg;
    ctx.observations[0].detections.push_back(unplaced(DetectionClass::PERSON));
    const Decision d = PolicyEvaluator{}.evaluate(ctx);
    EXPECT_EQ(d.verdict, Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has_code(d, ReasonCode::DETECTION_UNLOCALIZED));
}

TEST(PolicyEvaluator, UnlocalizedFarAwayClassStillFailsClosed) {
    // Without a position we cannot know it is far away, whatever its class.
    auto ctx = make_clear_corridor_ctx();
    ctx.observations[0].detections.push_back(unplaced(DetectionClass::DOORWAY_BLOCKED));
    EXPECT_NE(PolicyEvaluator{}.evaluate(ctx).verdict, Verdict::PERMIT);
}

TEST(PolicyEvaluator, Precedence_EmergencyBeatsUnlocalizedDetection) {
    auto ctx = make_clear_corridor_ctx();
    ctx.emergency_latched = true;
    ctx.observations[0].detections.push_back(unplaced(DetectionClass::PERSON));
    const Decision d = PolicyEvaluator{}.evaluate(ctx);
    EXPECT_EQ(d.verdict, Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has_code(d, ReasonCode::EMERGENCY_LATCHED));
}

TEST(PolicyEvaluator, LocalizedDetectionsAreUnaffected) {
    auto ctx = make_clear_corridor_ctx();
    Detection far_person = unplaced(DetectionClass::PERSON);
    far_person.map_x_m = 3.0;
    far_person.map_y_m = 8.0;   // well outside the 1.2 m envelope
    ctx.observations[0].detections.push_back(far_person);
    EXPECT_EQ(PolicyEvaluator{}.evaluate(ctx).verdict, Verdict::PERMIT);
}
