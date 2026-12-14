#pragma once

#include "zg/domain/result.hpp"
#include "zg/domain/types.hpp"

namespace zg::domain {

/// Validate all fields of a RobotState for well-formedness.
/// Returns failure with a human-readable description of the first violation found.
[[nodiscard]] VoidResult validate_robot_state(const RobotState& s);

/// Validate all fields of a Mission for well-formedness.
[[nodiscard]] VoidResult validate_mission(const Mission& m);

/// Validate all fields of an Observation (and its contained Detections)
/// for well-formedness.
[[nodiscard]] VoidResult validate_observation(const Observation& o);

/// Validate all fields of a ProposedAction for well-formedness.
[[nodiscard]] VoidResult validate_proposed_action(const ProposedAction& a);

} // namespace zg::domain
