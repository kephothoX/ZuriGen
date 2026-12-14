#pragma once

#include "zg/domain/ids.hpp"
#include "zg/domain/enums.hpp"
#include "zg/domain/result.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace zg::domain {

// ── RobotState ─────────────────────────────────────────────────

struct RobotState {
    RobotId  robot_id;
    int64_t  monotonic_timestamp_ns{0};  ///< strictly increasing

    double   x_m{0.0};                  ///< finite map coordinate
    double   y_m{0.0};                  ///< finite map coordinate
    double   heading_rad{0.0};          ///< finite angle
    double   linear_speed_mps{0.0};     ///< finite and >= 0

    RobotMode   mode  {RobotMode::IDLE};
    RobotHealth health{RobotHealth::OK};
    bool        localization_valid{false};

    std::optional<MissionId> mission_id;

    /// Returns true iff all fields are well-formed (finite numbers, non-empty id, speed >= 0).
    [[nodiscard]] bool is_valid() const;
};

// ── Mission ────────────────────────────────────────────────────

struct Mission {
    MissionId        mission_id;
    std::string      destination_id;         ///< non-empty
    MissionType      mission_type{MissionType::SUPPLY_DELIVERY};
    MissionPriority  priority{MissionPriority::NORMAL};
    std::vector<ZoneId> authorized_zone_ids;
    MissionStatus    status{MissionStatus::PENDING};

    [[nodiscard]] bool is_valid()  const;
    /// Returns true iff status == MissionStatus::ACTIVE.
    [[nodiscard]] bool is_active() const;
};

// ── Detection ──────────────────────────────────────────────────

struct Detection {
    DetectionId    detection_id;
    DetectionClass detection_class{DetectionClass::PERSON};  ///< unclassified = treat as a person (conservative)

    /// Map-space position; present only when a documented calibration places it.
    std::optional<double> map_x_m;
    std::optional<double> map_y_m;

    double confidence{0.0};  ///< in [0, 1]
    std::optional<std::string> track_id;

    [[nodiscard]] bool is_valid() const;
};

// ── Observation ────────────────────────────────────────────────

struct Observation {
    ObservationId    observation_id;
    ObservationSource source{ObservationSource::SIMULATOR};
    int64_t          capture_timestamp_ns{0};  ///< monotonic
    int64_t          frame_sequence{0};
    double           confidence{0.0};          ///< overall, in [0, 1]
    bool             sensor_healthy{false};
    std::vector<Detection> detections;

    [[nodiscard]] bool    is_valid()          const;
    /// Returns now_ns – capture_timestamp_ns.  Callers must pass a valid monotonic now.
    [[nodiscard]] int64_t age_ns(int64_t now_ns) const;
};

// ── ProposedAction ─────────────────────────────────────────────

struct ProposedAction {
    ActionId  action_id;
    RobotId   robot_id;
    MissionId mission_id;

    ActionKind kind{ActionKind::MOVE_SEGMENT};

    double  start_x_m{0.0};
    double  start_y_m{0.0};
    double  end_x_m{0.0};
    double  end_y_m{0.0};
    double  requested_speed_mps{0.0};  ///< finite, >= 0

    int64_t creation_timestamp_ns{0};
    int64_t expiry_timestamp_ns{0};    ///< MUST be > creation_timestamp_ns
    int64_t sequence{0};               ///< strictly increasing per robot

    [[nodiscard]] bool is_valid()                     const;
    [[nodiscard]] bool is_expired(int64_t now_ns)     const;
};

// ── Permit ─────────────────────────────────────────────────────

struct Permit {
    ActionId    action_id;
    RobotId     robot_id;
    int64_t     sequence{0};
    std::string policy_hash;   ///< SHA-256 hex of policy
    int64_t     expiry_ns{0};

    /// Returns true iff this permit covers the given action with matching policy
    /// hash and has not expired at time now.
    [[nodiscard]] bool is_current(const ProposedAction& action,
                                  const std::string&    policy_hash,
                                  int64_t               now_ns) const;
};

// ── Decision ───────────────────────────────────────────────────

struct Decision {
    DecisionId  decision_id;
    ActionId    action_id;
    RobotId     robot_id;
    int64_t     sequence{0};

    Verdict                  verdict{Verdict::INDETERMINATE};  ///< fail-closed default
    std::vector<ReasonCode>  reason_codes;      ///< ordered; see ReasonCode
    std::string              policy_version;
    std::string              policy_hash;

    std::vector<ObservationId> observation_ids;
    std::vector<int64_t>       observation_ages_ns;

    int64_t  decision_timestamp_ns{0};
    int64_t  evaluation_duration_ns{0};

    std::optional<Permit> permit;              ///< present only when verdict == PERMIT

    bool        simulation_only{true};         ///< FR-001: MVP always true
    std::string evidence_event_id;
    std::string plain_explanation;             ///< human-readable, FR-011

    [[nodiscard]] bool is_valid() const;
};

} // namespace zg::domain
