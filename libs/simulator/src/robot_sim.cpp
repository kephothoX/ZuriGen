#include "zg/simulator/robot_sim.hpp"

#include <cmath>

namespace zg::simulator {

RobotSimulator::RobotSimulator(zg::domain::RobotId   robot_id,
                                zg::geometry::Point2D initial_position,
                                std::string           policy_hash)
    : policy_hash_(std::move(policy_hash))
{
    state_.robot_id              = std::move(robot_id);
    state_.x_m                   = initial_position.x;
    state_.y_m                   = initial_position.y;
    state_.heading_rad            = 0.0;
    state_.linear_speed_mps       = 0.0;
    state_.mode                   = zg::domain::RobotMode::IDLE;
    state_.health                 = zg::domain::RobotHealth::OK;
    state_.localization_valid     = true;
    state_.monotonic_timestamp_ns = 0;
}

const zg::domain::RobotState& RobotSimulator::state() const {
    return state_;
}

bool RobotSimulator::execute_if_permitted(
    const zg::domain::ProposedAction& action,
    const zg::domain::Permit&         permit,
    int64_t                           now_ns)
{
    // Emergency always blocks execution
    if (emergency_latched_) {
        return false;
    }

    // All five gate conditions via Permit::is_current:
    //   1. permit.action_id  == action.action_id
    //   2. permit.robot_id   == action.robot_id
    //   3. permit.sequence   == action.sequence
    //   4. permit.policy_hash == policy_hash_   (evaluator's hash)
    //   5. now_ns < permit.expiry_ns
    if (!permit.is_current(action, policy_hash_, now_ns)) {
        return false;
    }

    // Store the permit as current
    current_permit_ = permit;

    // Advance simulated position and mode
    advance_position(action);

    return true;
}

void RobotSimulator::set_initial_state(const zg::domain::RobotState& state) {
    state_ = state;
}

void RobotSimulator::tick(int64_t delta_ns) {
    state_.monotonic_timestamp_ns += delta_ns;
}

void RobotSimulator::assert_emergency() {
    emergency_latched_ = true;
    current_permit_    = std::nullopt;
    state_.mode        = zg::domain::RobotMode::E_STOP;
    state_.linear_speed_mps = 0.0;
}

void RobotSimulator::clear_emergency() {
    // Operator reset — does NOT erase history
    emergency_latched_ = false;
    state_.mode        = zg::domain::RobotMode::IDLE;
}

void RobotSimulator::inject_localization_fault(bool invalid) {
    state_.localization_valid = !invalid;
    if (invalid) {
        state_.mode = zg::domain::RobotMode::FAULT;
    }
}

void RobotSimulator::inject_health_fault(zg::domain::RobotHealth health) {
    state_.health = health;
    if (health == zg::domain::RobotHealth::FAULT) {
        state_.mode = zg::domain::RobotMode::FAULT;
    }
}

void RobotSimulator::advance_position(const zg::domain::ProposedAction& action) {
    // Move robot position directly to the action's end point.
    // This simulates full segment completion deterministically.
    // No physical motion is modeled — only the 2D coordinate advances.
    state_.x_m = action.end_x_m;
    state_.y_m = action.end_y_m;

    // Compute heading from start → end
    const double dx   = action.end_x_m - action.start_x_m;
    const double dy   = action.end_y_m - action.start_y_m;
    const double dist = std::hypot(dx, dy);
    if (dist > 1.0e-9) {
        state_.heading_rad = std::atan2(dy, dx);
    }

    state_.linear_speed_mps = action.requested_speed_mps;
    state_.mode             = zg::domain::RobotMode::NAVIGATING;
}

}  // namespace zg::simulator
