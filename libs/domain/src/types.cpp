#include "zg/domain/types.hpp"
#include "zg/domain/ids.hpp"

#include <cmath>

namespace zg::domain {

// ── RobotState ─────────────────────────────────────────────────────────────

bool RobotState::is_valid() const {
    return is_valid_id(robot_id.value)
        && std::isfinite(x_m)
        && std::isfinite(y_m)
        && std::isfinite(heading_rad)
        && std::isfinite(linear_speed_mps)
        && linear_speed_mps >= 0.0
        && (!mission_id.has_value() || is_valid_id(mission_id->value));
}

// ── Mission ────────────────────────────────────────────────────────────────

bool Mission::is_valid() const {
    if (!is_valid_id(mission_id.value)) return false;
    if (destination_id.empty())         return false;
    for (const auto& z : authorized_zone_ids) {
        if (!is_valid_id(z.value)) return false;
    }
    return true;
}

bool Mission::is_active() const {
    return status == MissionStatus::ACTIVE;
}

// ── Detection ──────────────────────────────────────────────────────────────

bool Detection::is_valid() const {
    if (!is_valid_id(detection_id.value)) return false;
    if (confidence < 0.0 || confidence > 1.0) return false;
    // Map coordinates must be finite when present
    if (map_x_m.has_value() && !std::isfinite(*map_x_m)) return false;
    if (map_y_m.has_value() && !std::isfinite(*map_y_m)) return false;
    // Both coordinates must be present or both absent
    if (map_x_m.has_value() != map_y_m.has_value()) return false;
    return true;
}

// ── Observation ────────────────────────────────────────────────────────────

bool Observation::is_valid() const {
    if (!is_valid_id(observation_id.value)) return false;
    if (confidence < 0.0 || confidence > 1.0) return false;
    for (const auto& d : detections) {
        if (!d.is_valid()) return false;
    }
    return true;
}

int64_t Observation::age_ns(int64_t now_ns) const {
    return now_ns - capture_timestamp_ns;
}

// ── ProposedAction ─────────────────────────────────────────────────────────

bool ProposedAction::is_valid() const {
    if (!is_valid_id(action_id.value))  return false;
    if (!is_valid_id(robot_id.value))   return false;
    if (!is_valid_id(mission_id.value)) return false;
    if (!std::isfinite(start_x_m))      return false;
    if (!std::isfinite(start_y_m))      return false;
    if (!std::isfinite(end_x_m))        return false;
    if (!std::isfinite(end_y_m))        return false;
    if (!std::isfinite(requested_speed_mps))  return false;
    if (requested_speed_mps < 0.0)      return false;
    if (expiry_timestamp_ns <= creation_timestamp_ns) return false;
    return true;
}

bool ProposedAction::is_expired(int64_t now_ns) const {
    return now_ns >= expiry_timestamp_ns;
}

// ── Permit ─────────────────────────────────────────────────────────────────

bool Permit::is_current(const ProposedAction& action,
                        const std::string&    ph,
                        int64_t               now_ns) const {
    return action_id  == action.action_id
        && robot_id   == action.robot_id
        && sequence   == action.sequence
        && policy_hash == ph
        && now_ns < expiry_ns;
}

// ── Decision ───────────────────────────────────────────────────────────────

bool Decision::is_valid() const {
    if (!is_valid_id(decision_id.value)) return false;
    if (!is_valid_id(action_id.value))   return false;
    if (!is_valid_id(robot_id.value))    return false;
    // observation_ids and observation_ages_ns must have the same length
    if (observation_ids.size() != observation_ages_ns.size()) return false;
    // A PERMIT verdict must have a permit attached; other verdicts must not
    if (verdict == Verdict::PERMIT && !permit.has_value())    return false;
    if (verdict != Verdict::PERMIT &&  permit.has_value())    return false;
    return true;
}

} // namespace zg::domain
