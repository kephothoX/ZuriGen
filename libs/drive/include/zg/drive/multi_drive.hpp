#pragma once
// ---------------------------------------------------------------------------
// zg/drive/multi_drive.hpp
//
// Several robots driven through ONE zg-agent.
//
// One DriveSession per robot, each with its own robot ID, its own permit gate
// and its own sequence numbers.  Each step every robot that has not arrived
//   * is told where the others are (they are obstacles to it: a second
//     observation of CART detections), and
//   * proposes, sends, and moves only on a PERMIT for ITS OWN proposal.
// Nothing here coordinates the robots: no right of way, no rerouting.  A robot
// that is in another's way is simply an obstacle, and the agent stops it.
//
// World faults (person, obstacle) are seen by every robot.  Robot faults
// (emergency, stale, ...) name one robot.  The site-wide STOP (key x, fault
// site-stop) and its operator clear (key z, fault clear-site-stop) name none:
// one message, for every robot.

// SIMULATION ONLY.
// ---------------------------------------------------------------------------

#include "zg/drive/drive_session.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace zg::drive {

class MultiDriveSession {
public:
    explicit MultiDriveSession(const MultiDrivePreset& preset);

    /// HEALTH_PING for every robot (registers it and arms its watchdog).
    void ping_all(AgentLink& link);
    /// Apply the faults the scenario schedules for the step about to run.
    void apply_scheduled_faults(AgentLink& link);
    /// Apply one key to `robot` (empty = the first robot).  p and o place a
    /// person/obstacle ahead of that robot in the shared world; e, c and s
    /// act on that robot only.  x and z (site-wide STOP / clear) ignore `robot`.
    void apply(KeyCommand key, const std::string& robot, AgentLink& link);
    /// One step for every robot that has not arrived.
    std::vector<StepResult> step(AgentLink& link);

    [[nodiscard]] const MultiDrivePreset& preset() const { return preset_; }
    [[nodiscard]] std::size_t robot_count() const { return sessions_.size(); }
    [[nodiscard]] const DriveSession& robot(std::size_t i) const { return sessions_[i]; }
    [[nodiscard]] const DriveSession* find(const std::string& id) const;
    [[nodiscard]] const zg::simulator::HospitalMap& map() const { return sessions_.front().map(); }
    [[nodiscard]] int64_t steps_done() const { return steps_done_; }
    [[nodiscard]] int64_t moves() const;                 ///< total moves of all robots
    [[nodiscard]] std::size_t arrived() const;
    [[nodiscard]] bool all_reached() const { return arrived() == sessions_.size(); }
    [[nodiscard]] bool quit_requested() const { return quit_; }
    [[nodiscard]] int worst_failed_exchanges() const;
    [[nodiscard]] const std::string& last_event() const { return last_event_; }
    /// The site-wide STOP as the robots last learned it: 1 set, 0 clear, -1 unknown.
    [[nodiscard]] int site_stop() const;
    /// The final verdict of the robot that ended worst (STOP > REJECT > INDETERMINATE > PERMIT).
    [[nodiscard]] const DriveSession& worst_robot() const;

private:
    DriveSession* find_mut(const std::string& id);
    void say(const std::string& robot, const std::string& text);
    void site_action(KeyCommand key, AgentLink& link);

    MultiDrivePreset          preset_;
    std::vector<DriveSession> sessions_;
    int64_t                   steps_done_{0};
    bool                      quit_{false};
    std::string               last_event_;
};

}  // namespace zg::drive
