#pragma once
// ---------------------------------------------------------------------------
// zg/policy/demo_policy.hpp
//
// Built-in demo policy for the 20 m x 20 m hospital map.  Shared by the QNX
// agent and by host tests so that both evaluate the same rules.  It mirrors
// config/demo-policy.json (limits) and config/maps/hospital-demo.json (map).
// ---------------------------------------------------------------------------

#include "zg/policy/policy_config.hpp"

namespace zg::policy {

inline PolicyConfig make_demo_policy() {
    PolicyConfig cfg;
    cfg.schema_version                 = "1.0";
    cfg.policy_id                      = "hospital-demo-policy";
    cfg.policy_version                 = "1.0.0";
    cfg.policy_hash                    =
        "a3f5c2d4e1b09876543210abcdef0123456789abcdef0123456789abcdef0123";
    cfg.simulation_only                = true;   // MVP: never drives hardware
    cfg.max_observation_age_ms         = 250;
    cfg.minimum_observation_confidence = 0.65;
    cfg.max_linear_speed_mps           = 0.6;
    cfg.protective_radius_m            = 1.2;
    cfg.default_on_stale_observation   = "INDETERMINATE";
    cfg.map_bounds.min_x = 0.0;
    cfg.map_bounds.min_y = 0.0;
    cfg.map_bounds.max_x = 20.0;
    cfg.map_bounds.max_y = 20.0;

    ZoneDefinition restricted;
    restricted.zone_id.value = "restricted-clinical";
    restricted.kind          = ZoneKind::RESTRICTED;
    restricted.boundary.vertices = {
        {14.0, 0.0}, {20.0, 0.0}, {20.0, 5.0}, {14.0, 5.0}
    };
    cfg.zones.push_back(restricted);
    return cfg;
}

}  // namespace zg::policy
