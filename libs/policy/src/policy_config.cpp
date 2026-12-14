#include "zg/policy/policy_config.hpp"
#include "zg/policy/evaluation_context.hpp"

#include <cmath>

namespace zg::policy {

// ---------------------------------------------------------------------------
// EvaluationContext::is_valid
// ---------------------------------------------------------------------------

bool EvaluationContext::is_valid() const {
    if (config == nullptr)                return false;
    if (!config->is_valid())              return false;
    if (!proposed_action.is_valid())      return false;
    if (!robot_state.is_valid())          return false;
    if (evaluation_timestamp_ns <= 0)     return false;
    // observation_ages_ns may be shorter than observations (safe; evaluator handles it)
    return true;
}


bool PolicyConfig::is_valid() const {
    // schema_version must be non-empty
    if (schema_version.empty()) return false;
    // policy_id and policy_version must be non-empty
    if (policy_id.empty())      return false;
    if (policy_version.empty()) return false;
    // Thresholds must be finite and positive
    if (max_observation_age_ms <= 0)                     return false;
    if (!std::isfinite(minimum_observation_confidence))  return false;
    if (minimum_observation_confidence < 0.0 ||
        minimum_observation_confidence > 1.0)            return false;
    if (!std::isfinite(max_linear_speed_mps))            return false;
    if (max_linear_speed_mps <= 0.0)                     return false;
    if (!std::isfinite(protective_radius_m))             return false;
    if (protective_radius_m <= 0.0)                      return false;
    // default_on_stale_observation must be one of the two valid values
    if (default_on_stale_observation != "INDETERMINATE" &&
        default_on_stale_observation != "STOP_REQUESTED") return false;
    // map_bounds must be valid
    if (!map_bounds.is_valid())                          return false;
    // All zone boundaries must be valid; zone_id values must be non-empty
    for (const auto& zone : zones) {
        if (zone.zone_id.value.empty())    return false;
        if (!zone.boundary.is_valid())     return false;
    }
    return true;
}

}  // namespace zg::policy
