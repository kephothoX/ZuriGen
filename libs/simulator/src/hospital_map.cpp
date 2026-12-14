#include "zg/simulator/hospital_map.hpp"
#include "zg/geometry/polygon.hpp"

#include <algorithm>

namespace zg::simulator {

// ── Legacy methods ────────────────────────────────────────────────────────────

bool HospitalMap::is_valid() const {
    if (map_id.empty()) return false;
    if (!bounds.is_valid()) return false;
    for (const auto& loc : locations) {
        if (loc.location_id.empty()) return false;
        if (!loc.position.is_finite()) return false;
    }
    for (const auto& poly : zone_polygons) {
        if (!poly.is_valid()) return false;
    }
    return true;
}

std::optional<Location> HospitalMap::find_location(const std::string& id) const {
    auto it = std::find_if(locations.begin(), locations.end(),
                           [&id](const Location& l) { return l.location_id == id; });
    if (it == locations.end()) return std::nullopt;
    return *it;
}

// ── Extended API ──────────────────────────────────────────────────────────────

std::optional<HospitalMap::NamedPoint> HospitalMap::find_point(
    const std::string& point_id) const
{
    auto it = std::find_if(named_points.begin(), named_points.end(),
        [&point_id](const NamedPoint& p) { return p.point_id == point_id; });
    if (it == named_points.end()) return std::nullopt;
    return *it;
}

std::optional<HospitalMap::ZoneInfo> HospitalMap::find_zone(
    const zg::domain::ZoneId& zone_id) const
{
    auto it = std::find_if(zones.begin(), zones.end(),
        [&zone_id](const ZoneInfo& z) { return z.zone_id == zone_id; });
    if (it == zones.end()) return std::nullopt;
    return *it;
}

std::optional<zg::domain::ZoneId> HospitalMap::zone_at(
    const zg::geometry::Point2D& p) const
{
    for (const auto& z : zones) {
        if (zg::geometry::point_in_polygon(p, z.boundary)) {
            return z.zone_id;
        }
    }
    return std::nullopt;
}

// ── Factory: 20 × 15 m demo map (used by new Simulator) ──────────────────────

HospitalMap HospitalMap::create_demo_map() {
    HospitalMap m;
    m.map_id         = "hospital-demo-20x15";
    m.schema_version = "1.0";
    m.bounds         = { 0.0, 0.0, 20.0, 15.0 };

    // ── Named points ─────────────────────────────────────────────────────────
    m.named_points.push_back({ "dispatch",         "Dispatch Station",    { 2.0,  7.5 } });
    m.named_points.push_back({ "delivery-station", "Delivery Station",    { 18.0, 7.5 } });
    // Extra points used by integration tests
    m.named_points.push_back({ "pre-restricted",   "Pre-Restricted",      { 13.6, 2.5 } });
    m.named_points.push_back({ "restricted-target","Restricted Target",   { 17.0, 2.5 } });

    // ── Locations (legacy compatibility) ─────────────────────────────────────
    m.locations.push_back({ "dispatch",         LocationKind::DISPATCH,         { 2.0,  7.5 } });
    m.locations.push_back({ "delivery-station", LocationKind::DELIVERY_STATION, { 18.0, 7.5 } });

    // ── Zones ─────────────────────────────────────────────────────────────────
    // public-corridor: x=0..20, y=5..10
    {
        zg::geometry::Polygon poly;
        poly.vertices = { { 0.0, 5.0 }, { 20.0, 5.0 }, { 20.0, 10.0 }, { 0.0, 10.0 } };
        m.zones.push_back({ { "public-corridor" },    "Public Corridor",    zg::policy::ZoneKind::PUBLIC,     poly });
        m.zone_polygons.push_back(poly);
    }

    // restricted-clinical: x=14..20, y=0..5
    {
        zg::geometry::Polygon poly;
        poly.vertices = { { 14.0, 0.0 }, { 20.0, 0.0 }, { 20.0, 5.0 }, { 14.0, 5.0 } };
        m.zones.push_back({ { "restricted-clinical" }, "Restricted Clinical", zg::policy::ZoneKind::RESTRICTED, poly });
        m.zone_polygons.push_back(poly);
    }

    // storage-area: x=0..6, y=10..15
    {
        zg::geometry::Polygon poly;
        poly.vertices = { { 0.0, 10.0 }, { 6.0, 10.0 }, { 6.0, 15.0 }, { 0.0, 15.0 } };
        m.zones.push_back({ { "storage-area" }, "Storage Area", zg::policy::ZoneKind::PUBLIC, poly });
        m.zone_polygons.push_back(poly);
    }

    return m;
}

// ── Factory: the demo map with extra lanes for several robots ────────────────
HospitalMap HospitalMap::create_multi_robot_map() {
    HospitalMap m = create_demo_map();
    m.named_points.push_back({ "dispatch-north",  "Dispatch North",  { 2.0,  9.0 } });
    m.named_points.push_back({ "delivery-north",  "Delivery North",  { 18.0, 9.0 } });
    m.named_points.push_back({ "dispatch-south",  "Dispatch South",  { 2.0,  6.0 } });
    m.named_points.push_back({ "delivery-south",  "Delivery South",  { 18.0, 6.0 } });
    // Two more lanes (1.5 m apart, more than the 1.2 m protective radius) so five robots can run side by side.
    m.named_points.push_back({ "dispatch-annex",  "Dispatch Annex",  { 2.0,  10.5 } });
    m.named_points.push_back({ "delivery-annex",  "Delivery Annex",  { 18.0, 10.5 } });
    m.named_points.push_back({ "dispatch-store",  "Dispatch Store",  { 2.0,  12.0 } });
    m.named_points.push_back({ "delivery-store",  "Delivery Store",  { 18.0, 12.0 } });
    return m;
}

// ── Factory: 10 × 10 m legacy demo map (used by ScenarioRunner / old tests) ──

HospitalMap make_demo_hospital_map() {
    HospitalMap m;
    m.map_id         = "hospital-demo";
    m.schema_version = "1.0";
    m.bounds         = { 0.0, 0.0, 10.0, 10.0 };

    // Locations
    m.locations.push_back({ "dispatch",         LocationKind::DISPATCH,         { 1.0, 5.0 } });
    m.locations.push_back({ "delivery-station", LocationKind::DELIVERY_STATION, { 9.0, 5.0 } });

    // Public corridor polygon: (0,3)-(10,3)-(10,7)-(0,7)
    zg::geometry::Polygon corridor;
    corridor.vertices = {
        { 0.0, 3.0 }, { 10.0, 3.0 }, { 10.0, 7.0 }, { 0.0, 7.0 },
    };
    m.zone_polygons.push_back(corridor);

    // Restricted clinical area polygon: (5,0)-(10,0)-(10,3)-(5,3)
    zg::geometry::Polygon clinical;
    clinical.vertices = {
        { 5.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 3.0 }, { 5.0, 3.0 },
    };
    m.zone_polygons.push_back(clinical);

    return m;
}

}  // namespace zg::simulator
