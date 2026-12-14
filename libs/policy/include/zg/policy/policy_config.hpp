#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "zg/domain/ids.hpp"
#include "zg/geometry/polygon.hpp"
#include "zg/geometry/map_bounds.hpp"

namespace zg::policy {

enum class ZoneKind { PUBLIC, RESTRICTED, TEMPORARY_CLOSURE };

struct ZoneDefinition {
    zg::domain::ZoneId zone_id;
    ZoneKind kind{ZoneKind::PUBLIC};
    zg::geometry::Polygon boundary;
    std::vector<std::string> authorized_mission_types;  // e.g. "SUPPLY_DELIVERY"
};

struct PolicyConfig {
    std::string schema_version;
    std::string policy_id;
    std::string policy_version;
    bool simulation_only{true};
    int64_t max_observation_age_ms{250};
    double minimum_observation_confidence{0.65};
    double max_linear_speed_mps{0.6};
    double protective_radius_m{1.2};
    std::string default_on_stale_observation{"INDETERMINATE"};  // "INDETERMINATE" | "STOP_REQUESTED"
    std::string policy_hash;  // SHA-256 of canonical serialization (populated after load)
    std::vector<ZoneDefinition> zones;
    zg::geometry::MapBounds map_bounds;

    [[nodiscard]] bool is_valid() const;
};

}  // namespace zg::policy
