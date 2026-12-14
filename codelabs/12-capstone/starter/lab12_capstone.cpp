// ---------------------------------------------------------------------------
// Lab 12 (STARTER) -- the capstone: add one safety rule end to end.  Complete the TODO in Step 11.
//
// New rule: "ward entrance" speed limit.  The existing policy has one global speed limit
// (0.6 m/s).  This lab adds an area with a lower limit (0.3 m/s) and shows the rule firing, in the
// right place in the rule order.  The shipped libs/ are NOT changed: the rule lives in this file.
// The README (steps 10-14) shows how the same rule is applied for real, on a copy of the repo.
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"
#include "zg/geometry/polygon.hpp"
#include "zg/geometry/segment.hpp"
#include "zg/policy/demo_policy.hpp"
#include "zg/policy/evaluator.hpp"
#include <algorithm>
#include <string>
using namespace zg::domain;
using zg::policy::EvaluationContext;
using zg::policy::PolicyEvaluator;
namespace {
constexpr int64_t kNow = 10'000'000'000;   // "now" = 10 s on the monotonic clock
const zg::policy::PolicyConfig kPolicy = zg::policy::make_demo_policy();   // 20 x 20 m map, global limit 0.6 m/s

/// The new concept: an area with its own, lower speed limit.  In the real change (README step 13)
/// this becomes a field on zg::policy::ZoneDefinition and a rule in libs/policy; here it lives in the lab.
struct SlowZone {
    std::string         zone_id;
    zg::geometry::Polygon boundary;
    double              max_speed_mps;
};

/// The ward entrance: a 4 m square in the middle of the corridor, 0.3 m/s inside it.
const SlowZone kWardEntrance{"ward-entrance", {{{8.0, 8.0}, {12.0, 8.0}, {12.0, 12.0}, {8.0, 12.0}}}, 0.3};

/// A decision as the lab sees it: the verdict, plus the first reason as text, because the lab's new
/// reason code (ZONE_SPEED_LIMIT_EXCEEDED) does not exist in the real ReasonCode enum.
struct LabDecision {
    Verdict     verdict;
    std::string reason;
};

/// A healthy robot at (2, 10) asking to drive 0.5 m east at 0.4 m/s, with one fresh, confident,
/// empty observation.  Every existing rule passes.  (Same context you built in lab 03.)
EvaluationContext baseline() {
    EvaluationContext ctx;
    ctx.config                  = &kPolicy;
    ctx.evaluation_timestamp_ns = kNow;
    ctx.last_sequence           = 0;
    ctx.robot_state.robot_id.value         = "robot-01";
    ctx.robot_state.monotonic_timestamp_ns = kNow;
    ctx.robot_state.x_m                    = 2.0;
    ctx.robot_state.y_m                    = 10.0;
    ctx.robot_state.mode                   = RobotMode::NAVIGATING;
    ctx.robot_state.health                 = RobotHealth::OK;
    ctx.robot_state.localization_valid     = true;
    ctx.robot_state.mission_id             = MissionId{"mission-1"};
    Mission mission;
    mission.mission_id.value = "mission-1";
    mission.destination_id   = "delivery-station";
    mission.status           = MissionStatus::ACTIVE;
    ctx.mission              = mission;
    auto& a = ctx.proposed_action;
    a.action_id.value        = "act-1";
    a.robot_id.value         = "robot-01";
    a.mission_id.value       = "mission-1";
    a.start_x_m = 2.0; a.start_y_m = 10.0;
    a.end_x_m   = 2.5; a.end_y_m   = 10.0;
    a.requested_speed_mps    = 0.4;
    a.sequence               = 1;
    a.creation_timestamp_ns  = kNow;
    a.expiry_timestamp_ns    = kNow + 2'000'000'000;
    Observation obs;
    obs.observation_id.value = "obs-1";
    obs.source               = ObservationSource::SIMULATOR;
    obs.capture_timestamp_ns = kNow;
    obs.confidence           = 0.95;
    obs.sensor_healthy       = true;
    ctx.observations.push_back(obs);
    ctx.observation_ages_ns.push_back(0);
    return ctx;
}

/// Move the proposed segment to run east from (x, 10) to (x + 0.5, 10) at the given speed.
void move_to(EvaluationContext& ctx, double x, double speed_mps) {
    ctx.robot_state.x_m               = x;
    ctx.proposed_action.start_x_m     = x;
    ctx.proposed_action.end_x_m       = x + 0.5;
    ctx.proposed_action.requested_speed_mps = speed_mps;
}

void add_person(EvaluationContext& ctx, double x, double y) {
    Detection d;
    d.detection_id.value = "det-person";
    d.detection_class    = DetectionClass::PERSON;
    d.map_x_m            = x;
    d.map_y_m            = y;
    d.confidence         = 0.9;
    ctx.observations[0].detections.push_back(d);
}

/// Apply the existing evaluator first.  Only if it would PERMIT does the new rule get a say: that puts
/// the rule after every existing rule, next to the global speed check, as in the real change.
LabDecision evaluate_with_zone_limit(const EvaluationContext& ctx, const SlowZone& zone);

LabDecision wrap(const Decision& d) {
    return {d.verdict, d.reason_codes.empty() ? std::string("NONE") : std::string(to_string(d.reason_codes[0]))};
}
/// TODO (Step 11): write the rule.  Return true when the proposed segment touches the zone AND asks for
/// more than the zone's limit (zone.max_speed_mps).
///   * Build a zg::geometry::Segment from ctx.proposed_action (start_x_m/start_y_m to end_x_m/end_y_m).
///   * zg::geometry::segment_intersects_polygon(segment, zone.boundary) already counts boundary contact
///     as inside; that is the convention the restricted zones use.
///   * A speed exactly equal to the limit is allowed: compare with "greater than".
bool violates_zone_speed(const EvaluationContext& ctx, const SlowZone& zone) {
    (void)ctx; (void)zone;
    return false;
}
LabDecision evaluate_with_zone_limit(const EvaluationContext& ctx, const SlowZone& zone) {
    const Decision base = PolicyEvaluator{}.evaluate(ctx);
    if (base.verdict != Verdict::PERMIT) return wrap(base);             // an existing rule already refused
    if (violates_zone_speed(ctx, zone)) return {Verdict::REJECT, "ZONE_SPEED_LIMIT_EXCEEDED"};
    return wrap(base);
}

void expect(const char* what, const EvaluationContext& ctx, Verdict verdict, const char* reason) {
    const LabDecision d = evaluate_with_zone_limit(ctx, kWardEntrance);
    lab::check(what, d.verdict == verdict && d.reason == reason,
               std::string(to_string(d.verdict)) + " " + d.reason);
}
}  // namespace

int main() {
    lab::step("Step 10: the existing policy knows nothing about the ward entrance");
    {
        auto ctx = baseline();
        move_to(ctx, 9.0, 0.4);   // inside the zone, below the global limit of 0.6 m/s
        const Decision d = PolicyEvaluator{}.evaluate(ctx);
        lab::check("the unchanged evaluator permits 0.4 m/s inside the ward entrance",
                   d.verdict == Verdict::PERMIT, std::string(to_string(d.verdict)));
    }
    lab::step("Step 11: the new rule");
    {
        auto ctx = baseline();
        move_to(ctx, 2.0, 0.4);
        expect("outside the zone at 0.4 m/s: PERMIT", ctx, Verdict::PERMIT, "NONE");
    }
    {
        auto ctx = baseline();
        move_to(ctx, 9.0, 0.4);
        expect("inside the zone at 0.4 m/s: REJECT", ctx, Verdict::REJECT, "ZONE_SPEED_LIMIT_EXCEEDED");
    }
    {
        auto ctx = baseline();
        move_to(ctx, 9.0, 0.3);
        expect("inside the zone at exactly 0.3 m/s: PERMIT", ctx, Verdict::PERMIT, "NONE");
    }
    {
        auto ctx = baseline();
        move_to(ctx, 9.0, 0.25);
        expect("inside the zone at 0.25 m/s: PERMIT", ctx, Verdict::PERMIT, "NONE");
    }
    {
        auto ctx = baseline();
        move_to(ctx, 7.5, 0.4);   // ends exactly on the zone edge at x = 8
        expect("a segment that only touches the zone edge: REJECT", ctx, Verdict::REJECT,
               "ZONE_SPEED_LIMIT_EXCEEDED");
    }
    {
        auto ctx = baseline();
        move_to(ctx, 4.0, 0.55);
        expect("outside the zone at 0.55 m/s (under the global 0.6): PERMIT", ctx, Verdict::PERMIT, "NONE");
    }
    lab::step("Step 12: rule order, the existing rules still win");
    {
        auto ctx = baseline();
        move_to(ctx, 9.0, 0.9);
        expect("inside the zone at 0.9 m/s: the global limit is reported first", ctx, Verdict::REJECT,
               "SPEED_LIMIT_EXCEEDED");
    }
    {
        auto ctx = baseline();
        move_to(ctx, 9.0, 0.4);
        add_person(ctx, 9.3, 10.5);
        expect("inside the zone with a person nearby: the person rule is reported first", ctx,
               Verdict::STOP_REQUESTED, "PERSON_IN_PROTECTIVE_ENVELOPE");
    }
    lab::step("Step 13: determinism");
    {
        auto ctx = baseline();
        move_to(ctx, 9.0, 0.4);
        const LabDecision a = evaluate_with_zone_limit(ctx, kWardEntrance);
        const LabDecision b = evaluate_with_zone_limit(ctx, kWardEntrance);
        lab::check("same input, same verdict and reason", a.verdict == b.verdict && a.reason == b.reason);
    }
    return lab::finish("LAB12");
}