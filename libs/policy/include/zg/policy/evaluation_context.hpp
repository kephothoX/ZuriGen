#pragma once
#include <vector>
#include <optional>
#include <cstdint>
#include "zg/domain/types.hpp"
#include "zg/policy/policy_config.hpp"

namespace zg::policy {

// All inputs needed for one policy evaluation.
// Freshness (observation ages) is computed BEFORE passing here.
// Clock reads happen outside the evaluator.
struct EvaluationContext {
    // Core inputs
    zg::domain::RobotState robot_state;
    std::optional<zg::domain::Mission> mission;
    zg::domain::ProposedAction proposed_action;
    std::vector<zg::domain::Observation> observations;

    // Pre-computed freshness (caller computes now_ns - capture_ns for each observation)
    std::vector<int64_t> observation_ages_ns;

    // Current evaluation time (caller supplies — evaluator MUST NOT read the clock)
    int64_t evaluation_timestamp_ns{0};

    // System state
    bool emergency_latched{false};
    int64_t last_sequence{-1};  // last accepted sequence for this robot (-1 = none)

    // Policy config (reference to loaded config)
    const PolicyConfig* config{nullptr};

    [[nodiscard]] bool is_valid() const;
};

}  // namespace zg::policy
