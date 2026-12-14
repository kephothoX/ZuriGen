#pragma once
// ---------------------------------------------------------------------------
// zg/simulator/multi_simulator.hpp
//
// Several robots on ONE map.  Each robot is an ordinary Simulator (its own
// position, permit registry, sequence numbers, mission and emergency flag),
// so one robot's state can never leak into another's.  What MultiSimulator
// adds:
//
//   * Every other robot is an OBSTACLE to a robot: each step, the observation
//     a robot is judged on holds the shared people and obstacles plus one CART
//     detection per other robot.  The policy then does what it already does
//     (OBSTACLE_IN_PROTECTIVE_ENVELOPE -> STOP_REQUESTED).  No new rule.
//   * No coordination.  Nothing here gives way, reroutes or instructs a
//     robot.  Two robots that meet simply stop each other.
//   * Emergency stop is per robot: trigger_emergency(robot) latches that
//     robot only.  The site-wide STOP is separate: trigger_site_stop() stops
//     every robot (also one added later) with SITE_STOP_ACTIVE, and
//     clear_site_stop() lifts only that; a robot's own emergency latch stays.
//
// SIMULATION ONLY.
// ---------------------------------------------------------------------------

#include "zg/simulator/hospital_map.hpp"
#include "zg/simulator/sim_state.hpp"
#include "zg/simulator/simulator.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace zg::simulator {

struct RobotSpec {
    std::string robot_id;
    std::string start_point_id;
    std::string destination_point_id;
};

class MultiSimulator {
public:
    /// Bounded, like the agent's robot table.
    static constexpr std::size_t kMaxRobots = 16;

    MultiSimulator(HospitalMap map, zg::policy::PolicyConfig policy_config);

    /// False (nothing added) for a bad or duplicate ID, an unknown map point,
    /// or a full table.
    [[nodiscard]] bool add_robot(const RobotSpec& spec);

    /// One step for every robot that is still running.  True while any is.
    bool step();

    // ── World ──────────────────────────────────────────────────────────────
    void inject_person(double x, double y);
    void inject_obstacle(double x, double y);

    // ── Per-robot faults (false for an unknown robot, nothing changes) ─────
    bool trigger_emergency(const std::string& robot_id);
    bool clear_emergency(const std::string& robot_id);
    bool make_observation_stale(const std::string& robot_id);
    bool set_localization_invalid(const std::string& robot_id);



    // ── Site-wide STOP ────────────────────────────────────────────────────
    void trigger_site_stop();
    void clear_site_stop();
    [[nodiscard]] bool site_stop_active() const { return site_stop_; }

    // ── State ──────────────────────────────────────────────────────────────
    [[nodiscard]] std::size_t robot_count() const { return robots_.size(); }
    [[nodiscard]] std::vector<std::string> robot_ids() const;
    /// nullptr when unknown.
    [[nodiscard]] const Simulator* robot(const std::string& robot_id) const;
    [[nodiscard]] bool emergency_latched(const std::string& robot_id) const;
    [[nodiscard]] const std::vector<Actor>& actors() const { return actors_; }
    [[nodiscard]] const HospitalMap& map() const { return map_; }
    [[nodiscard]] int64_t step_count() const { return step_count_; }

    /// Reason codes of the robot's last decision (empty for an unknown robot).

    [[nodiscard]] std::vector<zg::domain::ReasonCode> last_reasons(const std::string& robot_id) const;

private:
    struct Entry {
        std::string                id;
        std::unique_ptr<Simulator> sim;
        bool                       emergency{false};   ///< this robot's own latch
        bool                       stale_next{false};
    };
    Entry*       find(const std::string& id);
    const Entry* find(const std::string& id) const;
    void         submit_observation_for(Entry& e);

    HospitalMap                map_;
    zg::policy::PolicyConfig   policy_config_;
    std::vector<Entry>         robots_;
    std::vector<Actor>         actors_;
    int64_t                    step_count_{0};
    int64_t                    next_actor_id_{0};
    bool                       site_stop_{false};
};

}  // namespace zg::simulator
