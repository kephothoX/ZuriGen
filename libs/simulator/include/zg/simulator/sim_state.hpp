#pragma once
#include <vector>
#include <optional>
#include <string>
#include <cstdint>
#include "zg/domain/types.hpp"
#include "zg/domain/enums.hpp"
#include "zg/geometry/point.hpp"

namespace zg::simulator {

enum class SimStatus {
    NOT_STARTED,
    RUNNING,
    PAUSED,
    COMPLETED,
    FAULTED
};

/// A "person" or "obstacle" actor in the simulation.
struct Actor {
    std::string                   actor_id;
    zg::domain::DetectionClass    detection_class{zg::domain::DetectionClass::PERSON};
    zg::geometry::Point2D         position;
    bool                          active{false}; ///< becomes active when fault injected
};

struct SimState {
    SimStatus status{SimStatus::NOT_STARTED};

    /// Current robot state
    zg::domain::RobotState robot;

    /// Current mission
    std::optional<zg::domain::Mission> mission;

    /// Current observations (freshly generated each step from actors)
    std::vector<zg::domain::Observation> observations;

    /// Active actors (persons/obstacles currently visible)
    std::vector<Actor> actors;

    /// Emergency flag
    bool emergency_active{false};
    /// Site-wide STOP in force (separate from the emergency flag, which is per robot)
    bool site_stop_active{false};

    /// Last decision produced by the policy evaluator
    std::optional<zg::domain::Decision> last_decision;

    /// The action that last_decision judged (for display and evidence)
    std::optional<zg::domain::ProposedAction> last_action;

    /// True when the last step actually moved the robot (permit executed)
    bool last_step_executed{false};

    /// Simulation step counter (monotonic)
    int64_t step_count{0};

    /// Monotonic timestamp (simulated, not real clock)
    int64_t sim_time_ns{0};

    /// Last sequence number issued to a ProposedAction
    int64_t last_sequence{0};

    /// Last accepted sequence (for duplicate-sequence detection in policy)
    std::optional<int64_t> last_accepted_sequence;

    /// Current scenario identifier
    std::optional<std::string> scenario_id;

    /// Event log (string descriptions for display)
    std::vector<std::string> event_log;
};

} // namespace zg::simulator
