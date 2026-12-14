#pragma once
// ---------------------------------------------------------------------------
// zg/simulator/demo_setup.hpp
//
// The demo policy for HospitalMap::create_demo_map(): the limits from
// config/demo-policy.json plus the map's zones.  Shared by the dashboard,
// the vision demo and the codelabs so they all judge with the same rules.
// ---------------------------------------------------------------------------

#include "zg/policy/policy_config.hpp"
#include "zg/simulator/hospital_map.hpp"

#include <string>

namespace zg::simulator {

inline zg::policy::PolicyConfig make_demo_policy_for(const HospitalMap& map,
                                                     std::string policy_hash = "demo-policy-v1") {
    zg::policy::PolicyConfig cfg;
    cfg.schema_version                 = "1.0";
    cfg.policy_id                      = "hospital-demo-policy";
    cfg.policy_version                 = "1.0.0";
    cfg.policy_hash                    = std::move(policy_hash);
    cfg.simulation_only                = true;
    cfg.max_observation_age_ms         = 250;
    cfg.minimum_observation_confidence = 0.65;
    cfg.max_linear_speed_mps           = 0.6;
    cfg.protective_radius_m            = 1.2;
    cfg.default_on_stale_observation   = "INDETERMINATE";
    cfg.map_bounds                     = map.bounds;
    for (const auto& zone : map.zones) {
        cfg.zones.push_back({zone.zone_id, zone.kind, zone.boundary, {"SUPPLY_DELIVERY"}});
    }
    return cfg;
}

}  // namespace zg::simulator
