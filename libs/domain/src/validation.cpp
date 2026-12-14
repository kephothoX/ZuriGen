#include "zg/domain/validation.hpp"
#include "zg/domain/ids.hpp"

#include <cmath>
#include <sstream>

namespace zg::domain {

// ── RobotState ─────────────────────────────────────────────────────────────

VoidResult validate_robot_state(const RobotState& s) {
    if (!is_valid_id(s.robot_id.value)) {
        return VoidResult::failure("robot_id is empty or has leading/trailing whitespace");
    }
    if (!std::isfinite(s.x_m)) {
        return VoidResult::failure("x_m is not finite (NaN or Inf)");
    }
    if (!std::isfinite(s.y_m)) {
        return VoidResult::failure("y_m is not finite (NaN or Inf)");
    }
    if (!std::isfinite(s.heading_rad)) {
        return VoidResult::failure("heading_rad is not finite (NaN or Inf)");
    }
    if (!std::isfinite(s.linear_speed_mps)) {
        return VoidResult::failure("linear_speed_mps is not finite (NaN or Inf)");
    }
    if (s.linear_speed_mps < 0.0) {
        return VoidResult::failure("linear_speed_mps must be >= 0");
    }
    if (s.mission_id.has_value() && !is_valid_id(s.mission_id->value)) {
        return VoidResult::failure("mission_id is present but empty or has whitespace");
    }
    return ok_void();
}

// ── Mission ────────────────────────────────────────────────────────────────

VoidResult validate_mission(const Mission& m) {
    if (!is_valid_id(m.mission_id.value)) {
        return VoidResult::failure("mission_id is empty or has leading/trailing whitespace");
    }
    if (m.destination_id.empty()) {
        return VoidResult::failure("destination_id must not be empty");
    }
    for (std::size_t i = 0; i < m.authorized_zone_ids.size(); ++i) {
        if (!is_valid_id(m.authorized_zone_ids[i].value)) {
            std::ostringstream oss;
            oss << "authorized_zone_ids[" << i << "] is empty or has leading/trailing whitespace";
            return VoidResult::failure(oss.str());
        }
    }
    return ok_void();
}

// ── Observation ────────────────────────────────────────────────────────────

VoidResult validate_observation(const Observation& o) {
    if (!is_valid_id(o.observation_id.value)) {
        return VoidResult::failure("observation_id is empty or has leading/trailing whitespace");
    }
    if (o.confidence < 0.0 || o.confidence > 1.0) {
        return VoidResult::failure("observation confidence must be in [0, 1]");
    }
    for (std::size_t i = 0; i < o.detections.size(); ++i) {
        const auto& d = o.detections[i];
        if (!is_valid_id(d.detection_id.value)) {
            std::ostringstream oss;
            oss << "detections[" << i << "].detection_id is empty or has whitespace";
            return VoidResult::failure(oss.str());
        }
        if (d.confidence < 0.0 || d.confidence > 1.0) {
            std::ostringstream oss;
            oss << "detections[" << i << "].confidence must be in [0, 1]";
            return VoidResult::failure(oss.str());
        }
        if (d.map_x_m.has_value() && !std::isfinite(*d.map_x_m)) {
            std::ostringstream oss;
            oss << "detections[" << i << "].map_x_m is not finite";
            return VoidResult::failure(oss.str());
        }
        if (d.map_y_m.has_value() && !std::isfinite(*d.map_y_m)) {
            std::ostringstream oss;
            oss << "detections[" << i << "].map_y_m is not finite";
            return VoidResult::failure(oss.str());
        }
        if (d.map_x_m.has_value() != d.map_y_m.has_value()) {
            std::ostringstream oss;
            oss << "detections[" << i
                << "] must have both map_x_m and map_y_m present, or neither";
            return VoidResult::failure(oss.str());
        }
    }
    return ok_void();
}

// ── ProposedAction ─────────────────────────────────────────────────────────

VoidResult validate_proposed_action(const ProposedAction& a) {
    if (!is_valid_id(a.action_id.value)) {
        return VoidResult::failure("action_id is empty or has leading/trailing whitespace");
    }
    if (!is_valid_id(a.robot_id.value)) {
        return VoidResult::failure("robot_id is empty or has leading/trailing whitespace");
    }
    if (!is_valid_id(a.mission_id.value)) {
        return VoidResult::failure("mission_id is empty or has leading/trailing whitespace");
    }
    if (!std::isfinite(a.start_x_m)) {
        return VoidResult::failure("start_x_m is not finite (NaN or Inf)");
    }
    if (!std::isfinite(a.start_y_m)) {
        return VoidResult::failure("start_y_m is not finite (NaN or Inf)");
    }
    if (!std::isfinite(a.end_x_m)) {
        return VoidResult::failure("end_x_m is not finite (NaN or Inf)");
    }
    if (!std::isfinite(a.end_y_m)) {
        return VoidResult::failure("end_y_m is not finite (NaN or Inf)");
    }
    if (!std::isfinite(a.requested_speed_mps)) {
        return VoidResult::failure("requested_speed_mps is not finite (NaN or Inf)");
    }
    if (a.requested_speed_mps < 0.0) {
        return VoidResult::failure("requested_speed_mps must be >= 0");
    }
    if (a.expiry_timestamp_ns <= a.creation_timestamp_ns) {
        return VoidResult::failure(
            "expiry_timestamp_ns must be strictly greater than creation_timestamp_ns");
    }
    return ok_void();
}

} // namespace zg::domain
