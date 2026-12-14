#include "zg/simulator/simulator.hpp"
#include "zg/geometry/segment.hpp"
#include "zg/policy/evaluation_context.hpp"

#include <cmath>
#include <sstream>
#include <string>

namespace zg::simulator {

// ── Constants ─────────────────────────────────────────────────────────────────

static constexpr int64_t kStepNs         = Simulator::kStepDurationNs;
static constexpr int64_t kPermitWindowNs = 500'000'000LL; // 500 ms expiry window
static constexpr double  kStepSizeM      = 0.5;           // metres per step
static constexpr double  kRequestSpeedMps = 0.4;          // below 0.6 m/s limit

// How old a "stale" timestamp is made — must exceed max_observation_age_ms (250 ms)
static constexpr int64_t kStaleOffsetNs  = 400'000'000LL; // 400 ms

// ── Constructor ───────────────────────────────────────────────────────────────

Simulator::Simulator(HospitalMap map, zg::policy::PolicyConfig policy_config)
    : map_(std::move(map))
    , policy_config_(std::move(policy_config))
{
}

// ── load_scenario ─────────────────────────────────────────────────────────────

bool Simulator::load_scenario(const ScenarioConfig& scenario) {
    reset();

    // Resolve start point
    auto start_opt = map_.find_point(scenario.start_point_id);
    if (!start_opt.has_value()) return false;

    // Resolve destination point
    auto dest_opt = map_.find_point(scenario.destination_point_id);
    if (!dest_opt.has_value()) return false;

    destination_pos_ = dest_opt->position;

    // ── Robot state ──────────────────────────────────────────────────────────
    state_.robot.robot_id              = { robot_id_ };
    state_.robot.x_m                   = start_opt->position.x;
    state_.robot.y_m                   = start_opt->position.y;
    state_.robot.heading_rad           = 0.0;
    state_.robot.linear_speed_mps      = 0.0;
    state_.robot.mode                  = zg::domain::RobotMode::IDLE;
    state_.robot.health                = zg::domain::RobotHealth::OK;
    state_.robot.localization_valid    = true;
    state_.robot.monotonic_timestamp_ns = 0;

    // ── Mission ──────────────────────────────────────────────────────────────
    zg::domain::Mission mission;
    mission.mission_id      = { "mission-" + scenario.scenario_id };
    mission.destination_id  = scenario.destination_point_id;
    mission.mission_type    = zg::domain::MissionType::SUPPLY_DELIVERY;
    mission.priority        = scenario.priority;
    mission.status          = zg::domain::MissionStatus::ACTIVE;

    // Authorize the public-corridor zone
    mission.authorized_zone_ids.push_back({ "public-corridor" });

    state_.mission             = mission;
    state_.robot.mission_id    = mission.mission_id;

    state_.scenario_id  = scenario.scenario_id;
    state_.status       = SimStatus::RUNNING;

    log_event("SCENARIO_LOADED: " + scenario.scenario_id);
    return true;
}

// ── generate_observations ─────────────────────────────────────────────────────

std::vector<zg::domain::Observation> Simulator::generate_observations() const {
    const int64_t capture_ns = stale_observation_requested_
        ? (state_.sim_time_ns - kStaleOffsetNs)
        : state_.sim_time_ns;

    zg::domain::Observation obs;
    obs.observation_id       = { "obs-" + std::to_string(state_.step_count) };
    obs.source               = zg::domain::ObservationSource::SIMULATOR;
    obs.capture_timestamp_ns = capture_ns;
    obs.frame_sequence       = state_.step_count;
    obs.sensor_healthy       = true;
    obs.confidence           = 0.95;

    int64_t det_idx = 0;
    for (const auto& actor : state_.actors) {
        if (!actor.active) continue;

        zg::domain::Detection det;
        det.detection_id    = { "det-" + std::to_string(state_.step_count)
                                + "-" + std::to_string(det_idx++) };
        det.detection_class = actor.detection_class;
        det.map_x_m         = actor.position.x;
        det.map_y_m         = actor.position.y;
        det.confidence      = 0.95;

        obs.detections.push_back(std::move(det));
    }

    return { obs };
}

// ── build_proposed_action ─────────────────────────────────────────────────────

zg::domain::ProposedAction Simulator::build_proposed_action() const {
    // Compute one step of 0.5 m toward destination
    const double dx   = destination_pos_.x - state_.robot.x_m;
    const double dy   = destination_pos_.y - state_.robot.y_m;
    const double dist = std::hypot(dx, dy);

    double end_x = destination_pos_.x;
    double end_y = destination_pos_.y;
    if (dist > kStepSizeM) {
        end_x = state_.robot.x_m + (dx / dist) * kStepSizeM;
        end_y = state_.robot.y_m + (dy / dist) * kStepSizeM;
    }

    const std::string scenario_id =
        state_.scenario_id.value_or("unknown");

    // The sequence is the NEXT value: last_sequence + 1.
    // The action_id is derived from the sequence so the same logical action
    // can be proposed again on the following step (two-phase permit gate).
    const int64_t next_seq = state_.last_sequence + 1;

    zg::domain::ProposedAction action;
    action.action_id             = { "act-" + scenario_id
                                     + "-seq" + std::to_string(next_seq) };
    action.robot_id              = state_.robot.robot_id;
    action.mission_id            = state_.mission
                                     ? state_.mission->mission_id
                                     : zg::domain::MissionId{"mission-?"};
    action.kind                  = zg::domain::ActionKind::MOVE_SEGMENT;
    action.start_x_m             = state_.robot.x_m;
    action.start_y_m             = state_.robot.y_m;
    action.end_x_m               = end_x;
    action.end_y_m               = end_y;
    action.requested_speed_mps   = kRequestSpeedMps;
    action.creation_timestamp_ns = state_.sim_time_ns;
    action.expiry_timestamp_ns   = state_.sim_time_ns + kPermitWindowNs;
    action.sequence              = next_seq;

    return action;
}

// ── advance_robot_position ────────────────────────────────────────────────────

void Simulator::advance_robot_position(const zg::domain::ProposedAction& action) {
    const double dx   = action.end_x_m - action.start_x_m;
    const double dy   = action.end_y_m - action.start_y_m;
    const double dist = std::hypot(dx, dy);

    state_.robot.x_m = action.end_x_m;
    state_.robot.y_m = action.end_y_m;

    if (dist > 1.0e-9) {
        state_.robot.heading_rad = std::atan2(dy, dx);
    }

    state_.robot.linear_speed_mps       = action.requested_speed_mps;
    state_.robot.mode                   = zg::domain::RobotMode::NAVIGATING;
    state_.robot.monotonic_timestamp_ns = state_.sim_time_ns;
}

// ── has_reached_destination ───────────────────────────────────────────────────

bool Simulator::has_reached_destination() const {
    const double dx = destination_pos_.x - state_.robot.x_m;
    const double dy = destination_pos_.y - state_.robot.y_m;
    return std::hypot(dx, dy) <= kStepSizeM;
}

// ── log_event ─────────────────────────────────────────────────────────────────

void Simulator::log_event(std::string msg) {
    state_.event_log.push_back(std::move(msg));
}

// ── fire_evidence_callback ────────────────────────────────────────────────────

void Simulator::fire_evidence_callback(
    const zg::domain::ProposedAction& action,
    const zg::domain::Decision&       decision)
{
    if (!evidence_cb_) return;

    std::ostringstream oss;
    oss << "{"
        << "\"step\":" << state_.step_count << ","
        << "\"action_id\":\"" << action.action_id.value << "\","
        << "\"sequence\":" << action.sequence << ","
        << "\"verdict\":\"" << zg::domain::to_string(decision.verdict) << "\","
        << "\"simulation_only\":true"
        << "}";
    evidence_cb_(oss.str());
}

// ── step ──────────────────────────────────────────────────────────────────────

bool Simulator::step() {
    if (state_.status != SimStatus::RUNNING) return false;

    // Advance simulated clock
    state_.sim_time_ns += kStepNs;
    state_.robot.monotonic_timestamp_ns = state_.sim_time_ns;

    // 1. Gather observations: simulated actors, or whatever an external
    //    adapter submitted for this step (possibly nothing -> fail closed).
    std::vector<zg::domain::Observation> observations;
    if (observation_mode_ == ObservationMode::EXTERNAL) {
        observations.swap(external_observations_);   // consume
    } else {
        observations = generate_observations();
    }
    state_.observations = observations;

    // Reset stale flag after one step (single-use)
    stale_observation_requested_ = false;

    // 2. Build proposed action
    const auto action = build_proposed_action();

    // Update sequence counter (will be accepted if permit goes through)
    // Note: we increment after building (action.sequence == state_.last_sequence + 1)

    // 3. Build EvaluationContext
    zg::policy::EvaluationContext ctx;
    ctx.proposed_action        = action;
    ctx.robot_state            = state_.robot;
    ctx.mission                = state_.mission;
    ctx.observations           = observations;
    ctx.evaluation_timestamp_ns = state_.sim_time_ns;
    ctx.emergency_latched      = state_.emergency_active;
    ctx.config                 = &policy_config_;

    // Supply last accepted sequence (-1 if none yet)
    ctx.last_sequence = state_.last_accepted_sequence.has_value()
                        ? *state_.last_accepted_sequence
                        : -1LL;

    // Pre-compute observation ages
    ctx.observation_ages_ns.reserve(observations.size());
    for (const auto& obs : observations) {
        ctx.observation_ages_ns.push_back(obs.age_ns(state_.sim_time_ns));
    }

    // 4. Evaluate policy
    auto decision = evaluator_.evaluate(ctx);
    if (state_.site_stop_active) {
        decision.verdict = zg::domain::Verdict::STOP_REQUESTED;
        decision.permit.reset();
        decision.reason_codes.push_back(zg::domain::ReasonCode::SITE_STOP_ACTIVE);
        decision.plain_explanation = "Site-wide STOP: every robot is stopped.";
    }
    state_.last_decision      = decision;
    state_.last_action        = action;
    state_.last_step_executed = false;

    // 5. Single-permit gate
    if (decision.verdict == zg::domain::Verdict::PERMIT) {
        if (permit_registry_.has_valid_permit(
                action, policy_config_.policy_hash, state_.sim_time_ns)) {
            // Execute: a matching permit was stored from the previous step
            advance_robot_position(action);
            state_.last_step_executed     = true;
            state_.last_accepted_sequence = action.sequence;
            // Advance last_sequence ONLY on execution so the next step
            // proposes a new action (new seq) for the next segment.
            state_.last_sequence = action.sequence;
            log_event("EXECUTED: " + action.action_id.value);
        } else {
            // First time: store the permit so it can be used next step
            // Do NOT advance last_sequence — same action will be re-proposed.
            if (decision.permit.has_value()) {
                permit_registry_.store(*decision.permit);
            }
            log_event("PERMIT_ISSUED: " + action.action_id.value);
        }
    } else {
        // Non-permit: invalidate any stored permit for this robot
        // Advance last_sequence so the evaluator's duplicate-sequence check passes.
        permit_registry_.invalidate(action.robot_id);
        state_.last_sequence = action.sequence;
        log_event("NOT_EXECUTED: " + std::string(zg::domain::to_string(decision.verdict)));
    }

    // Emergency clears all permits
    if (state_.emergency_active) {
        permit_registry_.invalidate_all();
    }

    // 6. Fire evidence callback
    fire_evidence_callback(action, decision);

    // 7. Advance step counter
    ++state_.step_count;

    // 8. Check termination
    if (has_reached_destination()) {
        state_.status = SimStatus::COMPLETED;
        log_event("SCENARIO_COMPLETED");
    }

    return state_.status == SimStatus::RUNNING;
}

// ── Lifecycle ─────────────────────────────────────────────────────────────────

void Simulator::pause() {
    if (state_.status == SimStatus::RUNNING) {
        state_.status = SimStatus::PAUSED;
    }
}

void Simulator::resume() {
    if (state_.status == SimStatus::PAUSED) {
        state_.status = SimStatus::RUNNING;
    }
}

void Simulator::reset() {
    state_ = SimState{};
    stale_observation_requested_ = false;
    external_observations_.clear();   // mode is kept; pending data is not
    next_actor_id_ = 0;
    destination_pos_ = {};
    permit_registry_.invalidate_all();
}

// ── Fault injection ───────────────────────────────────────────────────────────

void Simulator::inject_person(double x, double y) {
    Actor a;
    a.actor_id       = "actor-person-" + std::to_string(next_actor_id_++);
    a.detection_class = zg::domain::DetectionClass::PERSON;
    a.position        = { x, y };
    a.active          = true;
    state_.actors.push_back(std::move(a));
    log_event("FAULT: person injected at (" + std::to_string(x) + "," + std::to_string(y) + ")");
}

void Simulator::inject_obstacle(double x, double y) {
    Actor a;
    a.actor_id       = "actor-obstacle-" + std::to_string(next_actor_id_++);
    a.detection_class = zg::domain::DetectionClass::STATIC_OBSTACLE;
    a.position        = { x, y };
    a.active          = true;
    state_.actors.push_back(std::move(a));
    log_event("FAULT: obstacle injected at (" + std::to_string(x) + "," + std::to_string(y) + ")");
}

void Simulator::trigger_emergency() {
    state_.emergency_active  = true;
    state_.robot.mode        = zg::domain::RobotMode::E_STOP;
    state_.robot.linear_speed_mps = 0.0;
    permit_registry_.invalidate_all();
    log_event("FAULT: emergency triggered");
}

void Simulator::clear_emergency() {
    state_.emergency_active = false;
    state_.robot.mode       = zg::domain::RobotMode::IDLE;
    log_event("FAULT: emergency cleared");
}

void Simulator::set_site_stop(bool active) {
    state_.site_stop_active = active;
    if (active) permit_registry_.invalidate_all();
    log_event(active ? "FAULT: site-wide STOP" : "FAULT: site-wide STOP lifted");
}
void Simulator::make_observation_stale() {
    stale_observation_requested_ = true;
    log_event("FAULT: stale observation requested");
}

void Simulator::set_localization_invalid() {
    state_.robot.localization_valid = false;
    state_.robot.mode               = zg::domain::RobotMode::FAULT;
    log_event("FAULT: localization invalid");
}

// ── External observations ─────────────────────────────────────────────────────
void Simulator::set_observation_mode(ObservationMode mode) {
    observation_mode_ = mode;
    external_observations_.clear();
    log_event(mode == ObservationMode::EXTERNAL ? "OBSERVATIONS: external adapter"
                                                : "OBSERVATIONS: simulated actors");
}

Simulator::ObservationMode Simulator::observation_mode() const { return observation_mode_; }

void Simulator::submit_observation(zg::domain::Observation observation) {
    // Bounded: an adapter that floods the simulator cannot grow memory.
    constexpr std::size_t kMaxPending = 16;
    if (external_observations_.size() >= kMaxPending) {
        external_observations_.erase(external_observations_.begin());
    }
    external_observations_.push_back(std::move(observation));
}

// ── State access ──────────────────────────────────────────────────────────────

const SimState& Simulator::state() const { return state_; }
const HospitalMap& Simulator::map()  const { return map_; }

void Simulator::set_evidence_callback(EvidenceCallback cb) {
    evidence_cb_ = std::move(cb);
}

} // namespace zg::simulator
