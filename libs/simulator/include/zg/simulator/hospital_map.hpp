#pragma once
#include <optional>
#include <string>
#include <vector>
#include "zg/domain/ids.hpp"
#include "zg/geometry/polygon.hpp"
#include "zg/geometry/map_bounds.hpp"
#include "zg/policy/policy_config.hpp"  // for ZoneKind

namespace zg::simulator {

// ── Legacy API (used by ScenarioRunner and existing tests) ───────────────────

enum class LocationKind { DISPATCH, DELIVERY_STATION, CORRIDOR, CLINICAL };

struct Location {
    std::string           location_id;
    LocationKind          kind;
    zg::geometry::Point2D position;  ///< centre point
};

struct HospitalMap {
    std::string map_id;
    std::string schema_version;
    zg::geometry::MapBounds            bounds;
    std::vector<Location>              locations;
    std::vector<zg::geometry::Polygon> zone_polygons;

    [[nodiscard]] bool              is_valid()                           const;
    [[nodiscard]] std::optional<Location> find_location(const std::string& id) const;

    // ── Extended API (used by Simulator) ────────────────────────────────────

    struct ZoneInfo {
        zg::domain::ZoneId        zone_id;
        std::string               display_name;
        zg::policy::ZoneKind      kind;
        zg::geometry::Polygon     boundary;
    };

    struct NamedPoint {
        std::string           point_id;
        std::string           display_name;
        zg::geometry::Point2D position;
    };

    std::vector<ZoneInfo>   zones;
    std::vector<NamedPoint> named_points; ///< dispatch, delivery, etc.

    /// Factory: create the demo hospital map (20 × 15 m).
    [[nodiscard]] static HospitalMap create_demo_map();

    /// The demo map plus lane points for several robots on one map:
    /// dispatch-north/-south and delivery-north/-south (1.5 m either side of
    /// the dispatch-to-delivery lane).  The demo map itself is unchanged.
    [[nodiscard]] static HospitalMap create_multi_robot_map();

    [[nodiscard]] std::optional<NamedPoint> find_point(
        const std::string& point_id) const;

    [[nodiscard]] std::optional<ZoneInfo> find_zone(
        const zg::domain::ZoneId& zone_id) const;

    /// Returns the first zone (if any) whose boundary contains point p.
    [[nodiscard]] std::optional<zg::domain::ZoneId> zone_at(
        const zg::geometry::Point2D& p) const;
};

// ── Free-function factory for legacy/test code ──────────────────────────────
/// Creates the small 10 × 10 m demo map used by ScenarioRunner / existing tests.
[[nodiscard]] HospitalMap make_demo_hospital_map();

}  // namespace zg::simulator
