#pragma once
// ---------------------------------------------------------------------------
// zg/transport/proposal_codec.hpp
//
// Strict, bounded text codec for the PROPOSAL_REQUEST payload.
//
// Wire format: ASCII lines "key=value\n".  All times are RELATIVE (ttl, age)
// because the host and the QNX target do not share a monotonic clock; the
// receiver converts them against its own clock.
//
// The decoder rejects, rather than repairs: unknown keys, duplicate keys,
// missing keys, non-finite numbers, out-of-range counts and bad enums.
// It never throws and never allocates beyond kMax* bounds.
// ---------------------------------------------------------------------------

#include "zg/domain/enums.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zg::transport {

inline constexpr std::size_t kMaxObservations       = 4;
inline constexpr std::size_t kMaxDetectionsPerObs   = 8;
inline constexpr std::size_t kMaxIdLength           = 64;
inline constexpr int64_t     kMaxTtlMs              = 60'000;
inline constexpr int64_t     kMaxAgeMs              = 3'600'000;

struct DetectionWire {
    zg::domain::DetectionClass cls{zg::domain::DetectionClass::PERSON};
    double x_m{0.0};
    double y_m{0.0};
    double confidence{0.0};
};

struct ObservationWire {
    int64_t age_ms{0};            ///< age at the moment the request was sent
    double  confidence{0.0};
    bool    sensor_healthy{false};
    std::vector<DetectionWire> detections;
};

struct ProposalRequest {
    std::string action_id;
    std::string robot_id;
    std::string mission_id;
    int64_t     sequence{0};
    int64_t     ttl_ms{2000};

    double start_x_m{0.0}, start_y_m{0.0};
    double end_x_m{0.0},   end_y_m{0.0};
    double speed_mps{0.0};

    double robot_x_m{0.0}, robot_y_m{0.0};
    double robot_speed_mps{0.0};
    bool   localization_valid{false};

    zg::domain::RobotMode     robot_mode{zg::domain::RobotMode::NAVIGATING};
    zg::domain::RobotHealth   robot_health{zg::domain::RobotHealth::OK};
    zg::domain::MissionStatus mission_status{zg::domain::MissionStatus::ACTIVE};

    std::vector<ObservationWire> observations;
};

/// Serialize.  Returns an empty string if the request violates the bounds.
[[nodiscard]] std::string encode_proposal(const ProposalRequest& req);

/// Parse.  Returns nullopt on any violation (see file comment).
[[nodiscard]] std::optional<ProposalRequest> decode_proposal(std::string_view text);

}  // namespace zg::transport
