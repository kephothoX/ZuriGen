#include "zg/policy/evaluator.hpp"
#include "zg/geometry/segment.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>

namespace zg::policy {

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

namespace {

// Deterministic decision-id: combine action_id and sequence number.
// This produces a stable, unique-enough string without touching the clock.
zg::domain::DecisionId make_decision_id(const EvaluationContext& ctx) {
    std::ostringstream oss;
    oss << "dec-" << ctx.proposed_action.action_id.value
        << "-seq" << ctx.proposed_action.sequence;
    return zg::domain::DecisionId{oss.str()};
}

// Collect observation IDs and their pre-computed ages into Decision fields.
void fill_observation_meta(zg::domain::Decision& d, const EvaluationContext& ctx) {
    const std::size_t n = ctx.observations.size();
    d.observation_ids.reserve(n);
    // Use whichever age vector is shorter to stay safe.
    const std::size_t age_count = ctx.observation_ages_ns.size();
    d.observation_ages_ns.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        d.observation_ids.push_back(ctx.observations[i].observation_id);
        d.observation_ages_ns.push_back(
            (i < age_count) ? ctx.observation_ages_ns[i] : -1LL);
    }
}

// Build the Segment representing the proposed movement.
zg::geometry::Segment action_segment(const EvaluationContext& ctx) {
    return zg::geometry::Segment{
        {ctx.proposed_action.start_x_m, ctx.proposed_action.start_y_m},
        {ctx.proposed_action.end_x_m,   ctx.proposed_action.end_y_m}
    };
}

}  // namespace

// ---------------------------------------------------------------------------
// make_rejection
// ---------------------------------------------------------------------------

zg::domain::Decision PolicyEvaluator::make_rejection(
    const EvaluationContext&             ctx,
    zg::domain::Verdict                  verdict,
    std::vector<zg::domain::ReasonCode>  codes,
    std::string                          explanation) const
{
    zg::domain::Decision d;
    d.decision_id            = make_decision_id(ctx);
    d.action_id              = ctx.proposed_action.action_id;
    d.robot_id               = ctx.proposed_action.robot_id;
    d.sequence               = ctx.proposed_action.sequence;
    d.verdict                = verdict;
    d.reason_codes           = std::move(codes);
    d.policy_version         = ctx.config ? ctx.config->policy_version : "";
    d.policy_hash            = ctx.config ? ctx.config->policy_hash    : "";
    d.decision_timestamp_ns  = ctx.evaluation_timestamp_ns;
    d.evaluation_duration_ns = 0;   // pure; no wall-clock measurement
    d.simulation_only        = true;
    d.plain_explanation      = std::move(explanation);
    fill_observation_meta(d, ctx);
    return d;
}

// ---------------------------------------------------------------------------
// Step 1 — Request validity (framing, protocol version, expiry, sequence)
// ---------------------------------------------------------------------------

std::optional<zg::domain::Decision> PolicyEvaluator::check_request_validity(
    const EvaluationContext& ctx) const
{
    // 1a. Config must be present
    if (ctx.config == nullptr) {
        return make_rejection(ctx,
            zg::domain::Verdict::INDETERMINATE,
            {zg::domain::ReasonCode::INVALID_REQUEST},
            "Policy configuration is null; cannot evaluate request.");
    }

    // 1b. ProposedAction must be internally valid
    if (!ctx.proposed_action.is_valid()) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::INVALID_REQUEST},
            "ProposedAction failed structural validation.");
    }

    // 1c. Protocol / schema version must be "1.0"
    if (ctx.config->schema_version != "1.0") {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::UNSUPPORTED_PROTOCOL},
            "Unsupported schema version '" + ctx.config->schema_version +
            "'; expected \"1.0\".");
    }

    // 1d. Request must not have expired (caller supplies evaluation_timestamp_ns)
    if (ctx.proposed_action.is_expired(ctx.evaluation_timestamp_ns)) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::REQUEST_EXPIRED},
            "ProposedAction expiry_timestamp_ns has passed at evaluation time.");
    }

    // 1e. Sequence must be strictly greater than last accepted sequence
    if (ctx.proposed_action.sequence <= ctx.last_sequence) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::DUPLICATE_SEQUENCE},
            "Sequence " + std::to_string(ctx.proposed_action.sequence) +
            " is not greater than last accepted sequence " +
            std::to_string(ctx.last_sequence) + ".");
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Step 2 — Robot identity and state validity
// ---------------------------------------------------------------------------

std::optional<zg::domain::Decision> PolicyEvaluator::check_robot_state(
    const EvaluationContext& ctx) const
{
    if (!ctx.robot_state.is_valid()) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::INVALID_REQUEST},
            "RobotState failed structural validation (non-finite coordinates, "
            "empty robot_id, or negative speed).");
    }

    if (!ctx.robot_state.localization_valid) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::LOCALIZATION_INVALID},
            "Robot localization is invalid; movement cannot be authorized.");
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Step 3 — Emergency latch, fault, and paused state
// ---------------------------------------------------------------------------

std::optional<zg::domain::Decision> PolicyEvaluator::check_emergency_and_fault(
    const EvaluationContext& ctx) const
{
    // Emergency latch takes absolute priority (FR-009, AC-07)
    if (ctx.emergency_latched) {
        return make_rejection(ctx,
            zg::domain::Verdict::STOP_REQUESTED,
            {zg::domain::ReasonCode::EMERGENCY_LATCHED},
            "Emergency latch is active; all movement is prohibited until "
            "an explicit operator reset.");
    }

    // Robot health FAULT
    if (ctx.robot_state.health == zg::domain::RobotHealth::FAULT) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::ROBOT_FAULT},
            "Robot health is FAULT; movement rejected.");
    }

    // Disqualifying robot modes
    if (ctx.robot_state.mode == zg::domain::RobotMode::E_STOP ||
        ctx.robot_state.mode == zg::domain::RobotMode::FAULT  ||
        ctx.robot_state.mode == zg::domain::RobotMode::PAUSED) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::ROBOT_FAULT},
            "Robot mode is " +
            std::string(zg::domain::to_string(ctx.robot_state.mode)) +
            "; movement rejected.");
    }

    // DEGRADED health defaults to non-permit
    if (ctx.robot_state.health == zg::domain::RobotHealth::DEGRADED) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::ROBOT_FAULT},
            "Robot health is DEGRADED; default policy is non-permit.");
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Step 4 — Mission existence, status, and destination
// ---------------------------------------------------------------------------

std::optional<zg::domain::Decision> PolicyEvaluator::check_mission(
    const EvaluationContext& ctx) const
{
    if (!ctx.mission.has_value()) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::MISSION_NOT_ACTIVE},
            "No mission is attached to this evaluation context.");
    }

    const auto& m = *ctx.mission;

    if (!m.is_active()) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::MISSION_NOT_ACTIVE},
            "Mission status is " +
            std::string(zg::domain::to_string(m.status)) +
            "; only ACTIVE missions authorize movement.");
    }

    if (m.destination_id.empty()) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::DESTINATION_UNKNOWN},
            "Mission has no destination_id; movement cannot be directed.");
    }

    // The robot's current mission_id must match the supplied mission
    if (!ctx.robot_state.mission_id.has_value() ||
        ctx.robot_state.mission_id->value != m.mission_id.value) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::MISSION_NOT_ACTIVE},
            "Robot's mission_id '" +
            (ctx.robot_state.mission_id.has_value()
                ? ctx.robot_state.mission_id->value : "<none>") +
            "' does not match supplied mission '" + m.mission_id.value +
            "'.");
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Step 5 — Observation presence, freshness, and confidence
// ---------------------------------------------------------------------------

std::optional<zg::domain::Decision> PolicyEvaluator::check_observations(
    const EvaluationContext& ctx) const
{
    // Determine the stale-observation policy
    const bool stop_on_stale =
        (ctx.config->default_on_stale_observation == "STOP_REQUESTED");
    const zg::domain::Verdict stale_verdict =
        stop_on_stale ? zg::domain::Verdict::STOP_REQUESTED
                      : zg::domain::Verdict::INDETERMINATE;

    if (ctx.observations.empty()) {
        return make_rejection(ctx,
            stale_verdict,
            {zg::domain::ReasonCode::OBSERVATION_MISSING},
            "No observations supplied; cannot infer corridor is clear.");
    }

    const int64_t max_age_ns =
        ctx.config->max_observation_age_ms * 1'000'000LL;

    for (std::size_t i = 0; i < ctx.observations.size(); ++i) {
        const auto& obs = ctx.observations[i];

        // Sensor must be healthy
        if (!obs.sensor_healthy) {
            return make_rejection(ctx,
                stale_verdict,
                {zg::domain::ReasonCode::OBSERVATION_MISSING},
                "Observation '" + obs.observation_id.value +
                "' has an unhealthy sensor.");
        }

        // Age check using pre-computed ages supplied by the caller
        if (i < ctx.observation_ages_ns.size()) {
            const int64_t age = ctx.observation_ages_ns[i];
            if (age > max_age_ns) {
                return make_rejection(ctx,
                    stale_verdict,
                    {zg::domain::ReasonCode::OBSERVATION_STALE},
                    "Observation '" + obs.observation_id.value +
                    "' is stale: age " + std::to_string(age) +
                    " ns exceeds limit " + std::to_string(max_age_ns) +
                    " ns.");
            }
        }

        // Confidence check
        if (obs.confidence < ctx.config->minimum_observation_confidence) {
            return make_rejection(ctx,
                stale_verdict,
                {zg::domain::ReasonCode::OBSERVATION_LOW_CONFIDENCE},
                "Observation '" + obs.observation_id.value +
                "' confidence " + std::to_string(obs.confidence) +
                " is below minimum " +
                std::to_string(ctx.config->minimum_observation_confidence) +
                ".");
        }

        // Every detection must be placeable on the map.  The envelope rule
        // (step 8) can only measure distances to known positions, so a
        // detection without a finite map position would otherwise be skipped
        // silently -- a person who is seen but not located must never be
        // treated as absent.
        for (const auto& det : obs.detections) {
            const bool localized = det.map_x_m.has_value() && det.map_y_m.has_value() &&
                                   std::isfinite(*det.map_x_m) && std::isfinite(*det.map_y_m);
            if (!localized) {
                return make_rejection(ctx,
                    stale_verdict,
                    {zg::domain::ReasonCode::DETECTION_UNLOCALIZED},
                    "Detection '" + det.detection_id.value + "' (class: " +
                    std::string(zg::domain::to_string(det.detection_class)) +
                    ") in observation '" + obs.observation_id.value +
                    "' has no usable map position; it cannot be ruled out of the "
                    "proposed segment.");
            }
        }
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Step 6 — Map bounds
// ---------------------------------------------------------------------------

std::optional<zg::domain::Decision> PolicyEvaluator::check_map_and_zones(
    const EvaluationContext& ctx) const
{
    const auto seg = action_segment(ctx);

    if (!ctx.config->map_bounds.segment_within_bounds(seg)) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::OUT_OF_MAP_BOUNDS},
            "Proposed segment extends outside navigable map bounds.");
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Step 7 — Restricted-zone segment intersection
// ---------------------------------------------------------------------------

std::optional<zg::domain::Decision> PolicyEvaluator::check_restricted_zones(
    const EvaluationContext& ctx) const
{
    const auto seg = action_segment(ctx);
    const auto& authorized = ctx.mission->authorized_zone_ids;

    for (const auto& zone : ctx.config->zones) {
        if (zone.kind != ZoneKind::RESTRICTED &&
            zone.kind != ZoneKind::TEMPORARY_CLOSURE) {
            continue;
        }

        if (!zg::geometry::segment_intersects_polygon(seg, zone.boundary)) {
            continue;
        }

        // Does the mission authorize this zone?
        const bool authorized_zone = std::any_of(
            authorized.begin(), authorized.end(),
            [&](const zg::domain::ZoneId& zid) {
                return zid.value == zone.zone_id.value;
            });

        if (!authorized_zone) {
            return make_rejection(ctx,
                zg::domain::Verdict::REJECT,
                {zg::domain::ReasonCode::RESTRICTED_ZONE_INTERSECTION,
                 zg::domain::ReasonCode::ZONE_UNAUTHORIZED},
                "Proposed segment intersects restricted zone '" +
                zone.zone_id.value +
                "' which is not authorized by the active mission.");
        }
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Step 8 — Protective-envelope intersection
// ---------------------------------------------------------------------------

std::optional<zg::domain::Decision> PolicyEvaluator::check_protective_envelope(
    const EvaluationContext& ctx) const
{
    const auto    seg    = action_segment(ctx);
    const double  radius = ctx.config->protective_radius_m;

    for (const auto& obs : ctx.observations) {
        for (const auto& det : obs.detections) {
            // Only map-space positions are authoritative
            if (!det.map_x_m.has_value() || !det.map_y_m.has_value()) {
                continue;
            }

            const zg::geometry::Point2D pos{*det.map_x_m, *det.map_y_m};

            if (!zg::geometry::segment_within_radius(seg, pos, radius)) {
                continue;
            }

            if (det.detection_class == zg::domain::DetectionClass::PERSON) {
                return make_rejection(ctx,
                    zg::domain::Verdict::STOP_REQUESTED,
                    {zg::domain::ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE},
                    "Person detection '" + det.detection_id.value +
                    "' is within protective radius " +
                    std::to_string(radius) + " m of proposed segment.");
            }

            // CART, STATIC_OBSTACLE, DOORWAY_BLOCKED
            return make_rejection(ctx,
                zg::domain::Verdict::STOP_REQUESTED,
                {zg::domain::ReasonCode::OBSTACLE_IN_PROTECTIVE_ENVELOPE},
                "Obstacle detection '" + det.detection_id.value +
                "' (class: " +
                std::string(zg::domain::to_string(det.detection_class)) +
                ") is within protective radius " +
                std::to_string(radius) + " m of proposed segment.");
        }
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Step 9 — Speed threshold
// ---------------------------------------------------------------------------

std::optional<zg::domain::Decision> PolicyEvaluator::check_speed(
    const EvaluationContext& ctx) const
{
    if (ctx.proposed_action.requested_speed_mps >
            ctx.config->max_linear_speed_mps) {
        return make_rejection(ctx,
            zg::domain::Verdict::REJECT,
            {zg::domain::ReasonCode::SPEED_LIMIT_EXCEEDED},
            "Requested speed " +
            std::to_string(ctx.proposed_action.requested_speed_mps) +
            " m/s exceeds policy limit " +
            std::to_string(ctx.config->max_linear_speed_mps) +
            " m/s.");
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Step 10 — Issue permit
// ---------------------------------------------------------------------------

zg::domain::Decision PolicyEvaluator::issue_permit(
    const EvaluationContext& ctx) const
{
    zg::domain::Permit permit;
    permit.action_id   = ctx.proposed_action.action_id;
    permit.robot_id    = ctx.proposed_action.robot_id;
    permit.sequence    = ctx.proposed_action.sequence;
    permit.policy_hash = ctx.config->policy_hash;
    permit.expiry_ns   = ctx.proposed_action.expiry_timestamp_ns;

    zg::domain::Decision d;
    d.decision_id            = make_decision_id(ctx);
    d.action_id              = ctx.proposed_action.action_id;
    d.robot_id               = ctx.proposed_action.robot_id;
    d.sequence               = ctx.proposed_action.sequence;
    d.verdict                = zg::domain::Verdict::PERMIT;
    d.policy_version         = ctx.config->policy_version;
    d.policy_hash            = ctx.config->policy_hash;
    d.decision_timestamp_ns  = ctx.evaluation_timestamp_ns;
    d.evaluation_duration_ns = 0;
    d.simulation_only        = true;
    d.permit                 = permit;
    d.plain_explanation      =
        "PERMIT issued for action '" +
        ctx.proposed_action.action_id.value +
        "' seq=" + std::to_string(ctx.proposed_action.sequence) +
        ". All 9 pre-checks passed: request valid, robot healthy and "
        "localized, no emergency, mission active, observations fresh and "
        "confident, within map bounds, no restricted-zone intersection, "
        "no persons or obstacles in protective envelope, speed within limit.";

    fill_observation_meta(d, ctx);
    return d;
}

// ---------------------------------------------------------------------------
// Main entry point
// ---------------------------------------------------------------------------

zg::domain::Decision PolicyEvaluator::evaluate(const EvaluationContext& ctx) const
{
    // Rules are evaluated in a fixed order; the first failing rule decides.
    // A non-nullopt result short-circuits the chain.

    if (auto d = check_request_validity(ctx))   return *d;
    if (auto d = check_robot_state(ctx))         return *d;
    if (auto d = check_emergency_and_fault(ctx)) return *d;
    if (auto d = check_mission(ctx))             return *d;
    if (auto d = check_observations(ctx))        return *d;
    if (auto d = check_map_and_zones(ctx))       return *d;
    if (auto d = check_restricted_zones(ctx))    return *d;
    if (auto d = check_protective_envelope(ctx)) return *d;
    if (auto d = check_speed(ctx))               return *d;

    return issue_permit(ctx);
}

}  // namespace zg::policy
