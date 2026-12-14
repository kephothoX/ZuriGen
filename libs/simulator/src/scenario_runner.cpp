#include "zg/simulator/scenario_runner.hpp"

#include "zg/geometry/segment.hpp"
#include "zg/geometry/polygon.hpp"

#include <cmath>
#include <stdexcept>

namespace zg::simulator {

// ── Demo-policy constants (from config/demo-policy.json) ─────────────────────
static constexpr int64_t kMaxObservationAgeNs   = 250LL * 1'000'000LL;  // 250 ms
static constexpr double  kMinObservationConf     = 0.65;
static constexpr double  kMaxLinearSpeedMps      = 0.6;
static constexpr double  kProtectiveRadiusM      = 1.2;
// Action validity window used when creating proposals
static constexpr int64_t kActionValidityNs       = 2'000LL * 1'000'000LL;  // 2 s
// Permit validity window (shorter than action validity)
static constexpr int64_t kPermitValidityNs       = 1'500LL * 1'000'000LL;  // 1.5 s
// Tick size in nanoseconds
static constexpr int64_t kTickNs                 = 10LL * 1'000'000LL;      // 10 ms

// Zone indices in make_demo_hospital_map().zone_polygons
static constexpr std::size_t kCorridorZoneIdx  = 0;
static constexpr std::size_t kClinicalZoneIdx  = 1;

// ── Helpers ──────────────────────────────────────────────────────────────────

// Build a permit granting the given action
static zg::domain::Permit make_permit(
    const zg::domain::ProposedAction& action,
    const std::string&                policy_hash,
    int64_t                           now_ns)
{
    zg::domain::Permit p;
    p.action_id  = action.action_id;
    p.robot_id   = action.robot_id;
    p.sequence   = action.sequence;
    p.policy_hash = policy_hash;
    p.expiry_ns  = now_ns + kPermitValidityNs;
    return p;
}

// Evaluate a proposed action against demo-policy rules.
// Returns a Decision (without evidence_event_id populated).
static zg::domain::Decision evaluate(
    const zg::domain::ProposedAction&  action,
    const zg::domain::Observation&     obs,
    const zg::domain::Mission&         mission,
    const HospitalMap&                 map,
    const std::string&                 policy_hash,
    const std::string&                 policy_version,
    int64_t                            now_ns,
    bool                               emergency_latched)
{
    zg::domain::Decision d;
    d.action_id               = action.action_id;
    d.robot_id                = action.robot_id;
    d.sequence                = action.sequence;
    d.policy_version          = policy_version;
    d.policy_hash             = policy_hash;
    d.decision_timestamp_ns   = now_ns;
    d.evaluation_duration_ns  = 0;
    d.simulation_only         = true;
    d.observation_ids         = { obs.observation_id };
    d.observation_ages_ns     = { obs.age_ns(now_ns) };
    // DecisionId
    d.decision_id = { "decision-" + action.action_id.value };

    // ── Rule 1: emergency latched ─────────────────────────────────────────
    if (emergency_latched) {
        d.verdict = zg::domain::Verdict::STOP_REQUESTED;
        d.reason_codes.push_back(zg::domain::ReasonCode::EMERGENCY_LATCHED);
        d.plain_explanation = "Emergency stop is latched.";
        return d;
    }

    // ── Rule 2: observation staleness ─────────────────────────────────────
    const int64_t obs_age = obs.age_ns(now_ns);
    if (obs_age > kMaxObservationAgeNs) {
        d.verdict = zg::domain::Verdict::INDETERMINATE;
        d.reason_codes.push_back(zg::domain::ReasonCode::OBSERVATION_STALE);
        d.plain_explanation = "Observation is stale.";
        return d;
    }

    // ── Rule 3: observation confidence ───────────────────────────────────
    if (obs.confidence < kMinObservationConf) {
        d.verdict = zg::domain::Verdict::INDETERMINATE;
        d.reason_codes.push_back(zg::domain::ReasonCode::OBSERVATION_LOW_CONFIDENCE);
        d.plain_explanation = "Observation confidence too low.";
        return d;
    }

    // ── Rule 4: restricted-zone intersection ─────────────────────────────
    const zg::geometry::Segment route{ { action.start_x_m, action.start_y_m },
                                       { action.end_x_m,   action.end_y_m   } };
    if (map.zone_polygons.size() > kClinicalZoneIdx) {
        const auto& clinical = map.zone_polygons[kClinicalZoneIdx];
        if (zg::geometry::segment_intersects_polygon(route, clinical)) {
            d.verdict = zg::domain::Verdict::REJECT;
            d.reason_codes.push_back(zg::domain::ReasonCode::RESTRICTED_ZONE_INTERSECTION);
            d.plain_explanation = "Route intersects restricted clinical zone.";
            return d;
        }
    }

    // ── Rule 5: person or obstacle in protective envelope ─────────────────
    for (const auto& det : obs.detections) {
        // A detection that can't be placed can't be ruled out of the path:
        // fail closed instead of skipping it (same rule as PolicyEvaluator).
        if (!det.map_x_m || !det.map_y_m || !std::isfinite(*det.map_x_m) ||
            !std::isfinite(*det.map_y_m)) {
            d.verdict = zg::domain::Verdict::INDETERMINATE;
            d.reason_codes.push_back(zg::domain::ReasonCode::DETECTION_UNLOCALIZED);
            d.plain_explanation = "A detection has no usable map position.";
            return d;
        }
        const zg::geometry::Point2D dpt{ *det.map_x_m, *det.map_y_m };
        if (zg::geometry::segment_within_radius(route, dpt, kProtectiveRadiusM)) {
            if (det.detection_class == zg::domain::DetectionClass::PERSON) {
                d.verdict = zg::domain::Verdict::STOP_REQUESTED;
                d.reason_codes.push_back(
                    zg::domain::ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE);
                d.plain_explanation = "Person detected within protective envelope.";
                return d;
            }
            if (det.detection_class == zg::domain::DetectionClass::STATIC_OBSTACLE ||
                det.detection_class == zg::domain::DetectionClass::CART) {
                d.verdict = zg::domain::Verdict::STOP_REQUESTED;
                d.reason_codes.push_back(
                    zg::domain::ReasonCode::OBSTACLE_IN_PROTECTIVE_ENVELOPE);
                d.plain_explanation = "Obstacle detected within protective envelope.";
                return d;
            }
        }
    }

    // ── Rule 6: speed limit ───────────────────────────────────────────────
    if (action.requested_speed_mps > kMaxLinearSpeedMps) {
        d.verdict = zg::domain::Verdict::REJECT;
        d.reason_codes.push_back(zg::domain::ReasonCode::SPEED_LIMIT_EXCEEDED);
        d.plain_explanation = "Requested speed exceeds limit.";
        return d;
    }

    // ── All checks passed → PERMIT ────────────────────────────────────────
    d.verdict = zg::domain::Verdict::PERMIT;
    d.plain_explanation = "All safety checks passed.";
    d.permit = make_permit(action, policy_hash, now_ns);
    return d;
}

// ── ScenarioRunner ───────────────────────────────────────────────────────────

ScenarioRunner::ScenarioRunner(
    HospitalMap map,
    std::string policy_hash,
    std::string policy_version)
    : map_(std::move(map))
    , policy_hash_(std::move(policy_hash))
    , policy_version_(std::move(policy_version))
    , robot_({ "robot-01" }, { 1.0, 5.0 }, policy_hash_)
{
}

void ScenarioRunner::set_event_callback(EventCallback cb) {
    on_event_ = std::move(cb);
}

void ScenarioRunner::emit_event(ScenarioEventRecord rec) {
    if (on_event_) {
        on_event_(rec);
    }
}

void ScenarioRunner::inject_person(zg::geometry::Point2D position,
                                   std::string            actor_id)
{
    SimActor a;
    a.actor_id = std::move(actor_id);
    a.kind     = ActorKind::PERSON;
    a.position = position;
    a.velocity = { 0.0, 0.0 };
    a.active   = true;
    actors_.add_actor(std::move(a));

    emit_event({ ScenarioEvent::FAULT_INJECTION, sim_time_ns_,
                 "SIMULATED: person injected at ("
                 + std::to_string(position.x) + ","
                 + std::to_string(position.y) + ")",
                 std::nullopt, std::nullopt, std::nullopt });
}

void ScenarioRunner::inject_obstacle(zg::geometry::Point2D position,
                                     std::string            actor_id)
{
    SimActor a;
    a.actor_id = std::move(actor_id);
    a.kind     = ActorKind::STATIC_OBSTACLE;
    a.position = position;
    a.velocity = { 0.0, 0.0 };
    a.active   = true;
    actors_.add_actor(std::move(a));

    emit_event({ ScenarioEvent::FAULT_INJECTION, sim_time_ns_,
                 "SIMULATED: obstacle injected at ("
                 + std::to_string(position.x) + ","
                 + std::to_string(position.y) + ")",
                 std::nullopt, std::nullopt, std::nullopt });
}

void ScenarioRunner::inject_emergency() {
    robot_.assert_emergency();
    emit_event({ ScenarioEvent::FAULT_INJECTION, sim_time_ns_,
                 "SIMULATED: emergency stop asserted",
                 std::nullopt, std::nullopt, std::nullopt });
}

void ScenarioRunner::inject_localization_fault() {
    robot_.inject_localization_fault(true);
    emit_event({ ScenarioEvent::FAULT_INJECTION, sim_time_ns_,
                 "SIMULATED: localization fault injected",
                 std::nullopt, std::nullopt, std::nullopt });
}

void ScenarioRunner::inject_stale_observation() {
    stale_observation_injected_ = true;
    stale_until_ns_             = sim_time_ns_ + 500LL * 1'000'000LL;  // 500 ms
    emit_event({ ScenarioEvent::FAULT_INJECTION, sim_time_ns_,
                 "SIMULATED: stale observation injected until "
                 + std::to_string(stale_until_ns_) + " ns",
                 std::nullopt, std::nullopt, std::nullopt });
}

void ScenarioRunner::reset() {
    robot_   = RobotSimulator({ "robot-01" }, { 1.0, 5.0 }, policy_hash_);
    actors_  = ActorManager{};
    missions_ = MissionManager{};
    sim_time_ns_                = 0;
    stale_observation_injected_ = false;
    stale_until_ns_             = 0;
    observation_sequence_       = 0;

    emit_event({ ScenarioEvent::RESET, sim_time_ns_,
                 "Scenario runner reset",
                 std::nullopt, std::nullopt, std::nullopt });
}

zg::domain::ProposedAction ScenarioRunner::make_move_proposal(
    int64_t               sequence,
    zg::geometry::Point2D from,
    zg::geometry::Point2D to,
    double                speed) const
{
    zg::domain::ProposedAction a;
    a.action_id               = { "action-" + std::to_string(sequence) };
    a.robot_id                = robot_.state().robot_id;
    a.mission_id              = robot_.state().mission_id.value_or(zg::domain::MissionId{"mission-0"});
    a.kind                    = zg::domain::ActionKind::MOVE_SEGMENT;
    a.start_x_m               = from.x;
    a.start_y_m               = from.y;
    a.end_x_m                 = to.x;
    a.end_y_m                 = to.y;
    a.requested_speed_mps     = speed;
    a.sequence                = sequence;
    a.creation_timestamp_ns   = sim_time_ns_;
    a.expiry_timestamp_ns     = sim_time_ns_ + kActionValidityNs;
    return a;
}

std::vector<ScenarioEventRecord> ScenarioRunner::run_scenario(
    const std::string& scenario_id,
    int                max_ticks)
{
    reset();
    std::vector<ScenarioEventRecord> events;

    // Capture events into our local vector while still forwarding them to any
    // caller-installed callback.  The guard restores the caller's callback on
    // every return path: leaving a callback that references `events` installed
    // would make any later event write into a destroyed vector.
    struct CallbackGuard {
        EventCallback& slot;
        EventCallback  saved;
        ~CallbackGuard() { slot = std::move(saved); }
    } guard{on_event_, on_event_};
    // cppcheck-suppress danglingLifetime ; temporary: CallbackGuard restores the caller's callback before "events" goes out of scope
    on_event_ = [&events, forward = guard.saved](const ScenarioEventRecord& r) {
        events.push_back(r);
        if (forward) forward(r);
    };

    // ── Create mission ────────────────────────────────────────────────────
    std::vector<zg::domain::ZoneId> authorized_zones = {
        { "public-corridor" }
    };

    // For restricted-zone scenario the mission has no authorized zones
    // so the route into the clinical area will also be caught by zone checks.
    // The primary rejection is RESTRICTED_ZONE_INTERSECTION from geometry.

    auto mission = missions_.create_supply_delivery(
        "delivery-station", authorized_zones);
    missions_.activate(mission.mission_id);

    // Update robot state to reference this mission
    auto rs = robot_.state();
    rs.mission_id = mission.mission_id;
    robot_.set_initial_state(rs);

    // ── Determine scenario parameters ────────────────────────────────────
    // All routes start at dispatch (1,5) and end at delivery (9,5)
    zg::geometry::Point2D dispatch  = { 1.0, 5.0 };
    zg::geometry::Point2D delivery  = { 9.0, 5.0 };

    // For restricted-zone: route dips into clinical area (5,2)
    zg::geometry::Point2D via_clinical_start = { 1.0, 5.0 };
    zg::geometry::Point2D via_clinical_end   = { 9.0, 1.5 };  // goes through (5,0)-(10,3)

    if (scenario_id == "person-in-path") {
        // Person at midpoint of corridor
        inject_person({ 5.0, 5.0 }, "person-midpoint");
    } else if (scenario_id == "emergency-latched") {
        inject_emergency();
    } else if (scenario_id == "stale-perception") {
        inject_stale_observation();
    }

    // ── Build proposal ────────────────────────────────────────────────────
    const bool is_restricted = (scenario_id == "restricted-zone");
    const zg::geometry::Point2D route_from = is_restricted ? via_clinical_start : dispatch;
    const zg::geometry::Point2D route_to   = is_restricted ? via_clinical_end   : delivery;

    int64_t seq = 0;

    for (int tick = 0; tick < max_ticks; ++tick) {
        // Advance sim time each tick
        robot_.tick(kTickNs);
        actors_.tick_all(kTickNs);
        sim_time_ns_ += kTickNs;

        emit_event({ ScenarioEvent::TICK, sim_time_ns_,
                     "tick " + std::to_string(tick),
                     std::nullopt, std::nullopt, std::nullopt });

        // ── Build observation ─────────────────────────────────────────────
        int64_t obs_capture_ns = sim_time_ns_;
        if (stale_observation_injected_ && sim_time_ns_ < stale_until_ns_) {
            // Freeze the capture timestamp to simulate a stale observation.
            // We use a timestamp old enough to exceed the 250 ms threshold.
            obs_capture_ns = sim_time_ns_ - (kMaxObservationAgeNs + kTickNs);
        }

        zg::domain::Observation obs = actors_.build_observation(
            obs_capture_ns, observation_sequence_++);

        emit_event({ ScenarioEvent::OBSERVATION, sim_time_ns_,
                     "observation seq=" + std::to_string(obs.frame_sequence)
                     + " detections=" + std::to_string(obs.detections.size()),
                     std::nullopt, std::nullopt, std::nullopt });

        // ── Build proposal ────────────────────────────────────────────────
        auto proposal = make_move_proposal(seq, route_from, route_to);
        seq++;

        emit_event({ ScenarioEvent::PROPOSAL, sim_time_ns_,
                     "proposal " + proposal.action_id.value,
                     proposal.action_id.value, std::nullopt, std::nullopt });

        // ── Evaluate ──────────────────────────────────────────────────────
        const bool emerg_latched = (scenario_id == "emergency-latched");
        auto updated_mission = missions_.get_mission(mission.mission_id).value();

        zg::domain::Decision decision = evaluate(
            proposal, obs, updated_mission,
            map_, policy_hash_, policy_version_,
            sim_time_ns_, emerg_latched);

        emit_event({ ScenarioEvent::DECISION, sim_time_ns_,
                     "decision verdict=" + std::string(zg::domain::to_string(decision.verdict)),
                     proposal.action_id.value,
                     decision.decision_id.value,
                     decision.verdict });

        // ── Execute if permitted ──────────────────────────────────────────
        if (decision.verdict == zg::domain::Verdict::PERMIT && decision.permit.has_value()) {
            bool ok = robot_.execute_if_permitted(proposal, *decision.permit, sim_time_ns_);
            emit_event({ ScenarioEvent::EXECUTION, sim_time_ns_,
                         ok ? "execution succeeded" : "execution blocked by gate",
                         proposal.action_id.value, std::nullopt, std::nullopt });
        }

        // ── Scenario termination: stop after one full decision cycle ──────
        // Each scenario produces exactly one meaningful decision.
        // We stop after the first non-TICK cycle completes.
        break;
    }

    return events;
}

}  // namespace zg::simulator
