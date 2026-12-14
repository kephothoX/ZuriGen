// ---------------------------------------------------------------------------
// Lab 03 -- the deterministic policy supervisor.
//
// The evaluator is a pure function:
//
//     Decision = PolicyEvaluator::evaluate(EvaluationContext)
//
// Everything it needs (robot state, mission, proposed action, observations
// with their ages, current time, policy limits) is in the context.  It never
// reads a clock, a file or a sensor.  That is what makes it testable,
// replayable and identical on the host and on QNX.
//
// This program builds contexts by hand and shows each rule firing.
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"

#include "zg/policy/demo_policy.hpp"
#include "zg/policy/evaluator.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

using namespace zg::domain;
using zg::policy::EvaluationContext;
using zg::policy::PolicyEvaluator;

namespace {

constexpr int64_t kNow = 10'000'000'000;   // "now" = 10 s on the monotonic clock

const zg::policy::PolicyConfig kPolicy = zg::policy::make_demo_policy();   // 20 x 20 m map

/// A healthy robot at (2, 10) asking to drive 0.5 m east at 0.4 m/s,
/// with one fresh, confident, empty observation.  Every rule passes.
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
    ctx.observation_ages_ns.push_back(0);   // the caller computes ages, not the evaluator
    return ctx;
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

bool has_reason(const Decision& d, ReasonCode code) {
    return std::find(d.reason_codes.begin(), d.reason_codes.end(), code) != d.reason_codes.end();
}

/// Evaluate and check verdict + first reason code; print the explanation.
Decision expect(const char* what, const EvaluationContext& ctx, Verdict verdict,
                std::optional<ReasonCode> reason = std::nullopt) {
    const Decision d = PolicyEvaluator{}.evaluate(ctx);
    const bool ok = d.verdict == verdict && (!reason || has_reason(d, *reason));
    lab::check(what, ok, std::string(to_string(d.verdict)) +
                         (d.reason_codes.empty() ? "" : " " + std::string(to_string(d.reason_codes[0]))));
    std::printf("       why: %s\n", d.plain_explanation.c_str());
    return d;
}

}  // namespace

int main() {
    const PolicyEvaluator evaluator;

    lab::step("Step 1: the baseline passes every rule");
    const Decision permit = expect("clear corridor", baseline(), Verdict::PERMIT);
    lab::check("a PERMIT carries a permit bound to action, robot, sequence and policy hash",
               permit.permit && permit.permit->action_id.value == "act-1" &&
               permit.permit->robot_id.value == "robot-01" && permit.permit->sequence == 1 &&
               permit.permit->policy_hash == kPolicy.policy_hash);

    lab::step("Step 2: one change at a time, each rule fires");
    {
        auto ctx = baseline();
        add_person(ctx, 2.6, 10.5);   // 0.5 m from the segment, radius is 1.2 m
        expect("person inside the protective envelope", ctx, Verdict::STOP_REQUESTED,
               ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE);
    }
    {
        auto ctx = baseline();
        add_person(ctx, 2.6, 12.0);   // 2 m away: outside the envelope
        expect("person outside the envelope", ctx, Verdict::PERMIT);
    }
    {
        auto ctx = baseline();
        ctx.proposed_action.start_x_m = 13.5; ctx.proposed_action.start_y_m = 4.0;
        ctx.proposed_action.end_x_m   = 14.0; ctx.proposed_action.end_y_m   = 4.0;   // touches x = 14
        ctx.robot_state.x_m = 13.5; ctx.robot_state.y_m = 4.0;
        expect("segment touching the restricted zone boundary", ctx, Verdict::REJECT,
               ReasonCode::RESTRICTED_ZONE_INTERSECTION);
    }
    {
        auto ctx = baseline();
        ctx.observation_ages_ns[0] = 400'000'000;   // 400 ms > 250 ms limit
        expect("stale observation", ctx, Verdict::INDETERMINATE, ReasonCode::OBSERVATION_STALE);
    }
    {
        auto ctx = baseline();
        ctx.observations.clear();
        ctx.observation_ages_ns.clear();
        expect("no observation at all", ctx, Verdict::INDETERMINATE, ReasonCode::OBSERVATION_MISSING);
    }
    {
        // Seen, but not placed on the map: the envelope rule could not measure
        // its distance, so the policy refuses rather than ignore it.
        auto ctx = baseline();
        Detection unplaced;
        unplaced.detection_id.value = "det-unplaced";
        unplaced.detection_class    = DetectionClass::PERSON;
        unplaced.confidence         = 0.9;   // no map_x_m / map_y_m
        ctx.observations[0].detections.push_back(unplaced);
        expect("person without a map position", ctx, Verdict::INDETERMINATE,
               ReasonCode::DETECTION_UNLOCALIZED);
    }
    {
        auto ctx = baseline();
        ctx.proposed_action.requested_speed_mps = 0.9;
        expect("over the speed limit", ctx, Verdict::REJECT, ReasonCode::SPEED_LIMIT_EXCEEDED);
    }
    {
        auto ctx = baseline();
        ctx.proposed_action.sequence = 0;   // not greater than last_sequence (0)
        expect("replayed sequence number", ctx, Verdict::REJECT, ReasonCode::DUPLICATE_SEQUENCE);
    }
    {
        auto ctx = baseline();
        ctx.proposed_action.end_x_m = std::nan("");
        expect("non-finite coordinate", ctx, Verdict::REJECT, ReasonCode::INVALID_REQUEST);
    }

    lab::step("Step 3: rule ORDER matters");
    {
        auto ctx = baseline();
        ctx.emergency_latched = true;
        add_person(ctx, 2.6, 10.5);
        ctx.proposed_action.requested_speed_mps = 0.9;
        const Decision d = expect("emergency + person + speed: the emergency rule wins", ctx,
                                  Verdict::STOP_REQUESTED, ReasonCode::EMERGENCY_LATCHED);
        lab::check("only the first failing rule is reported", d.reason_codes.size() == 1);
    }

    lab::step("Step 4: determinism -- same input, same output");
    {
        auto ctx = baseline();
        add_person(ctx, 2.6, 10.5);
        const Decision a = evaluator.evaluate(ctx);
        const Decision b = evaluator.evaluate(ctx);
        lab::check("verdict, reason codes and decision id are identical",
                   a.verdict == b.verdict && a.reason_codes == b.reason_codes &&
                   a.decision_id.value == b.decision_id.value);
    }

    return lab::finish("LAB03");
}
