#pragma once
#include <optional>
#include "zg/domain/types.hpp"
#include "zg/simulator/hospital_map.hpp"

namespace zg::simulator {

class RobotSimulator {
public:
    explicit RobotSimulator(zg::domain::RobotId   robot_id,
                            zg::geometry::Point2D initial_position,
                            std::string           policy_hash = "");

    // Returns current robot state
    [[nodiscard]] const zg::domain::RobotState& state() const;

    // Attempt to execute the action. Returns true only if:
    // 1. A current permit exists matching action_id, robot_id, sequence, policy_hash, expiry
    // 2. The permit has not expired (using supplied now_ns)
    // Returns false and does NOT advance position if gate fails.
    bool execute_if_permitted(
        const zg::domain::ProposedAction& action,
        const zg::domain::Permit&         permit,
        int64_t                           now_ns);

    // Directly set state for scenario setup (not for movement — only initial config)
    void set_initial_state(const zg::domain::RobotState& state);

    // Advance simulation time (updates timestamp)
    void tick(int64_t delta_ns);

    // Apply emergency stop (sets mode to E_STOP, invalidates outstanding permit)
    void assert_emergency();
    void clear_emergency();  // operator reset — does NOT erase history

    // Set localization fault
    void inject_localization_fault(bool invalid);

    // Degrade health
    void inject_health_fault(zg::domain::RobotHealth health);

private:
    zg::domain::RobotState            state_;
    std::optional<zg::domain::Permit> current_permit_;
    bool                              emergency_latched_{false};
    std::string                       policy_hash_;   ///< expected hash for permit gate

    // Move robot from current position toward action end point
    // (called only inside execute_if_permitted after gate passes)
    void advance_position(const zg::domain::ProposedAction& action);
};

}  // namespace zg::simulator
