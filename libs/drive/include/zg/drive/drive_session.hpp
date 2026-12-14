#pragma once
// ---------------------------------------------------------------------------
// zg/drive/drive_session.hpp
//
// The world of zg-drive and the rules for moving in it.
//
// The session owns the robot position, the people and obstacles, the faults
// scheduled by the scenario and the keys.  It never decides whether the robot
// may move: every step builds a proposal, sends it through an AgentLink and
// moves the robot one segment ONLY when permit_allows_move() says so.  That
// call in DriveSession::step() is the only place the robot position changes.
// SIMULATION ONLY.
// ---------------------------------------------------------------------------
#include "zg/drive/agent_reply.hpp"
#include "zg/drive/drive_presets.hpp"
#include "zg/drive/permit_gate.hpp"
#include "zg/simulator/hospital_map.hpp"
#include "zg/simulator/sim_state.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace zg::drive {

/// One request/reply exchange with the agent.  On QNX this is MsgSend();
/// in tests it is LocalAgent or a fake.
class AgentLink {
public:
    virtual ~AgentLink() = default;
    [[nodiscard]] virtual AgentReply exchange(const zg::transport::IpcMessage& request) = 0;
};

enum class KeyCommand { NONE, PERSON, OBSTACLE, STALE, ESTOP, CLEAR, QUIT, SITE_STOP, SITE_CLEAR };

/// p person, o obstacle, s stale frame, e emergency stop (this robot), c clear (operator
/// reset of this robot), x site-wide STOP (every robot), z site clear (operator; lifts only
/// the site-wide STOP, never a robot's latch), q quit.  Upper case works too; anything else
/// is NONE.  The site keys name no robot: "x@robot-01" is not a key.
[[nodiscard]] KeyCommand parse_key(char c);

constexpr double  kStepSizeM        = 0.5;    ///< one segment, as in the simulator
constexpr double  kArrivalDistanceM = 0.5;    ///< "arrived" = within this of the destination
constexpr double  kRequestSpeedMps  = 0.4;
constexpr int64_t kStepDurationNs   = 100'000'000;  ///< one step every 100 ms
constexpr std::size_t kMaxActors    = 8;      ///< wire limit: detections per observation
constexpr const char* kDefaultRobotId = "robot-01";

struct StepResult {
    std::string robot;            ///< robot this step was for
    int64_t     step{0};          ///< index of the step that just ran (first = 0)
    bool        moved{false};
    AgentReply  reply;
    int64_t     seq{0};
    zg::geometry::Point2D from;
    zg::geometry::Point2D to;
};

class DriveSession {
public:
    /// `robot_id` is the robot this session drives; every message names it.
    explicit DriveSession(const DrivePreset& preset, std::string robot_id = kDefaultRobotId);

    /// Send HEALTH_PING naming this robot (registers it, arms its watchdog);
    /// remembers the latch state the agent reports.
    AgentReply ping(AgentLink& link);

    /// Apply the faults the scenario schedules for the step about to run.
    void apply_scheduled_faults(AgentLink& link);

    /// Apply one key.  The outcome is in last_event().
    void apply(KeyCommand key, AgentLink& link);

    /// Other robots, seen as obstacles (CART) in the next proposals.
    void set_peers(std::vector<zg::geometry::Point2D> peers) { peers_ = std::move(peers); }
    /// Put a person or obstacle in this session's world (sessions of one run share a world).
    void add_actor(zg::domain::DetectionClass cls, double x, double y) { place_actor(cls, x, y); }

    /// The site-wide STOP state this session last learned from the agent (0, 1, or -1 unknown).
    /// Sessions of one run share the agent, so MultiDriveSession passes it on to the others.
    void learn_site_stop(int state) { if (state >= 0) site_stop_ = state; }
    /// The robot loses localization (the localization fault).
    void lose_localization() { localization_ok_ = false; note("localization lost"); }


    /// Propose one segment, send it, move only on a matching PERMIT.
    StepResult step(AgentLink& link);

    // ── State for the loop and the renderer ────────────────────────────────
    [[nodiscard]] const DrivePreset& preset() const { return preset_; }
    [[nodiscard]] const zg::simulator::HospitalMap& map() const { return map_; }
    [[nodiscard]] const zg::geometry::Point2D& robot() const { return robot_; }
    [[nodiscard]] const zg::geometry::Point2D& destination() const { return destination_; }
    [[nodiscard]] const zg::geometry::Point2D& start() const { return start_; }
    [[nodiscard]] const std::vector<zg::simulator::Actor>& actors() const { return actors_; }
    [[nodiscard]] int64_t steps_done() const { return steps_done_; }
    [[nodiscard]] int64_t moves() const { return moves_; }
    [[nodiscard]] bool reached_destination() const;
    [[nodiscard]] bool quit_requested() const { return quit_; }
    [[nodiscard]] bool localization_ok() const { return localization_ok_; }
    [[nodiscard]] int agent_latched() const { return latched_; }   ///< this robot: 0, 1 or -1 unknown
    [[nodiscard]] int site_stop() const { return site_stop_; }     ///< site-wide STOP: 0, 1 or -1 unknown
    [[nodiscard]] const std::string& robot_id() const { return robot_id_; }
    [[nodiscard]] const std::string& last_verdict() const { return last_verdict_; }
    [[nodiscard]] const std::vector<std::string>& last_reasons() const { return last_reasons_; }
    [[nodiscard]] int64_t last_seq() const { return seq_; }
    [[nodiscard]] const std::string& last_event() const { return last_event_; }
    [[nodiscard]] std::string zone_name() const;
    /// Failed exchanges in a row (0 when the last one worked).
    [[nodiscard]] int failed_exchanges_in_a_row() const { return failures_; }

private:
    zg::transport::IpcMessage proposal_frame(zg::geometry::Point2D& end);
    void place_actor(zg::domain::DetectionClass cls, double x, double y);
    void send_estop(AgentLink& link);
    void send_reset(AgentLink& link);
    void send_site_stop(AgentLink& link);
    void send_site_clear(AgentLink& link);
    void note(const std::string& text) { last_event_ = text; }

    DrivePreset                  preset_;
    zg::simulator::HospitalMap   map_;
    zg::geometry::Point2D        start_, destination_, robot_;
    std::vector<zg::simulator::Actor> actors_;
    PermitGate                   gate_;
    int64_t                      seq_{0};
    int64_t                      steps_done_{0};
    int64_t                      moves_{0};
    int                          failures_{0};
    int                          latched_{-1};
    int                          site_stop_{-1};
    std::string                  robot_id_;
    std::vector<zg::geometry::Point2D> peers_;
    bool                         stale_next_{false};
    bool                         localization_ok_{true};
    bool                         quit_{false};
    std::string                  last_verdict_{"-"};
    std::vector<std::string>     last_reasons_;
    std::string                  last_event_;
};

}  // namespace zg::drive
