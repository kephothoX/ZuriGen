#pragma once

#include <string_view>

namespace zg::domain {

// ── Robot ──────────────────────────────────────────────────────────────────

enum class RobotMode   { IDLE, NAVIGATING, DELIVERING, PAUSED, FAULT, E_STOP };
enum class RobotHealth { OK, DEGRADED, FAULT };

// ── Mission ────────────────────────────────────────────────────────────────

enum class MissionType     { SUPPLY_DELIVERY };
enum class MissionPriority { NORMAL, URGENT };
enum class MissionStatus   { PENDING, ACTIVE, PAUSED, COMPLETE, CANCELLED };

// ── Action ─────────────────────────────────────────────────────────────────

enum class ActionKind { MOVE_SEGMENT, WAIT, STOP };

// ── Observation ────────────────────────────────────────────────────────────

enum class ObservationSource { SIMULATOR, OPENCV, MANUAL_INJECTION };
enum class DetectionClass    { PERSON, CART, STATIC_OBSTACLE, DOORWAY_BLOCKED };

// ── Decision ───────────────────────────────────────────────────────────────

enum class Verdict {
    PERMIT,
    REJECT,
    STOP_REQUESTED,
    INDETERMINATE,
};

/// Stable reason codes.  Spelling is part of the evidence format and must never change;
enum class ReasonCode {
    INVALID_REQUEST,
    UNSUPPORTED_PROTOCOL,
    REQUEST_EXPIRED,
    DUPLICATE_SEQUENCE,
    EMERGENCY_LATCHED,
    ROBOT_FAULT,
    LOCALIZATION_INVALID,
    MISSION_NOT_ACTIVE,
    DESTINATION_UNKNOWN,
    ZONE_UNAUTHORIZED,
    RESTRICTED_ZONE_INTERSECTION,
    PERSON_IN_PROTECTIVE_ENVELOPE,
    OBSTACLE_IN_PROTECTIVE_ENVELOPE,
    OBSERVATION_MISSING,
    OBSERVATION_STALE,
    OBSERVATION_LOW_CONFIDENCE,
    SPEED_LIMIT_EXCEEDED,
    OUT_OF_MAP_BOUNDS,
    PERMIT_EXPIRED,
    TARGET_SERVICE_UNAVAILABLE,
    DETECTION_UNLOCALIZED,   ///< a detection has no usable map position (appended: values above are unchanged)
    SITE_STOP_ACTIVE,        ///< the site-wide STOP is in force: every robot is stopped (appended)
};

// ── String conversion ──────────────────────────────────────────────────────
// Used for JSON serialisation and human-readable output.  Returns a stable
// compile-time string; UB if the value is out of range (cast from integer).

[[nodiscard]] std::string_view to_string(RobotMode v);
[[nodiscard]] std::string_view to_string(RobotHealth v);
[[nodiscard]] std::string_view to_string(MissionType v);
[[nodiscard]] std::string_view to_string(MissionPriority v);
[[nodiscard]] std::string_view to_string(MissionStatus v);
[[nodiscard]] std::string_view to_string(ActionKind v);
[[nodiscard]] std::string_view to_string(ObservationSource v);
[[nodiscard]] std::string_view to_string(DetectionClass v);
[[nodiscard]] std::string_view to_string(Verdict v);
[[nodiscard]] std::string_view to_string(ReasonCode v);

} // namespace zg::domain
