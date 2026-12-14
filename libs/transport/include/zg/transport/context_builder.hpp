#pragma once
// ---------------------------------------------------------------------------
// zg/transport/context_builder.hpp
//
// Turns a decoded ProposalRequest into the policy EvaluationContext using the
// RECEIVER's clock.  Header-only and platform-neutral, so the QNX agent and
// the host tests run exactly the same code.
// ---------------------------------------------------------------------------

#include "zg/policy/evaluation_context.hpp"
#include "zg/transport/proposal_codec.hpp"

#include <string>

namespace zg::transport {

[[nodiscard]] inline zg::policy::EvaluationContext build_context(
    const ProposalRequest&          req,
    const zg::policy::PolicyConfig& config,
    int64_t                         now_ns,
    int64_t                         last_sequence,
    bool                            emergency_latched)
{
    using namespace zg::domain;
    zg::policy::EvaluationContext ctx;
    ctx.config                  = &config;
    ctx.evaluation_timestamp_ns = now_ns;
    ctx.last_sequence           = last_sequence;
    ctx.emergency_latched       = emergency_latched;

    auto& a = ctx.proposed_action;
    a.action_id.value        = req.action_id;
    a.robot_id.value         = req.robot_id;
    a.mission_id.value       = req.mission_id;
    a.kind                   = ActionKind::MOVE_SEGMENT;
    a.start_x_m              = req.start_x_m;
    a.start_y_m              = req.start_y_m;
    a.end_x_m                = req.end_x_m;
    a.end_y_m                = req.end_y_m;
    a.requested_speed_mps    = req.speed_mps;
    a.sequence               = req.sequence;
    a.creation_timestamp_ns  = now_ns;
    a.expiry_timestamp_ns    = now_ns + req.ttl_ms * 1'000'000LL;

    auto& rs = ctx.robot_state;
    rs.robot_id.value         = req.robot_id;
    rs.monotonic_timestamp_ns = now_ns;
    rs.x_m                    = req.robot_x_m;
    rs.y_m                    = req.robot_y_m;
    rs.heading_rad            = 0.0;
    rs.linear_speed_mps       = req.robot_speed_mps;
    rs.mode                   = req.robot_mode;
    rs.health                 = req.robot_health;
    rs.localization_valid     = req.localization_valid;
    rs.mission_id             = MissionId{req.mission_id};

    Mission m;
    m.mission_id.value = req.mission_id;
    m.destination_id   = "delivery-station";
    m.mission_type     = MissionType::SUPPLY_DELIVERY;
    m.priority         = MissionPriority::NORMAL;
    m.status           = req.mission_status;
    ctx.mission        = m;

    for (std::size_t i = 0; i < req.observations.size(); ++i) {
        const auto& w = req.observations[i];
        Observation o;
        o.observation_id.value     = "obs-" + std::to_string(req.sequence) +
                                     "-" + std::to_string(i);
        o.source                   = ObservationSource::SIMULATOR;
        o.capture_timestamp_ns     = now_ns - w.age_ms * 1'000'000LL;
        o.frame_sequence           = static_cast<int64_t>(i);
        o.confidence               = w.confidence;
        o.sensor_healthy           = w.sensor_healthy;
        for (std::size_t j = 0; j < w.detections.size(); ++j) {
            Detection d;
            d.detection_id.value = "det-" + std::to_string(i) + "-" + std::to_string(j);
            d.detection_class    = w.detections[j].cls;
            d.map_x_m            = w.detections[j].x_m;
            d.map_y_m            = w.detections[j].y_m;
            d.confidence         = w.detections[j].confidence;
            o.detections.push_back(std::move(d));
        }
        ctx.observations.push_back(std::move(o));
        ctx.observation_ages_ns.push_back(w.age_ms * 1'000'000LL);
    }
    return ctx;
}

}  // namespace zg::transport
