#pragma once
// ---------------------------------------------------------------------------
// zg/transport/robot_supervisor.hpp
//
// The per-robot state of zg-agent, without any QNX call, so the QNX agent, the
// in-process LocalAgent of zg-drive and the host tests run the SAME code.
//
// What is per robot (keyed by robot ID, in a table of kMaxRobots slots):
//   * the emergency latch          (E-STOP latches only the robots it names)
//   * the watchdog clock and arm   (a silent robot trips alone)
//   * the permit sequence history  (policy's last accepted sequence)
//   * the verdict counters
//
// E-STOP and RESET name the robots they apply to and affect only those.  The
// site-wide STOP is the one control that names no robot: while it is set,
// every robot (including one first seen later) gets STOP_REQUESTED with
// SITE_STOP_ACTIVE.  It is a separate flag: a per-robot reset never lifts it,
// and lifting it never clears a per-robot latch.  Who may reset or clear is
// decided by the caller (operator_auth.hpp); this class only executes the
// decision.
//
// Fail closed, per robot:
//   * malformed robot ID or robot list          -> refused, nothing changed
//   * robot not in the table (E-STOP / RESET)   -> refused, nothing changed
//   * table full (a new robot cannot be added)  -> proposal INDETERMINATE
//   * a latched robot is never forgotten; a silent, unlatched one is, after
//     forget_after_ns, so a client cannot fill the table for good.
//
// Threading: ONE writer (the agent's IPC thread).  Fields the status resource
// manager reads are atomics.  SIMULATION ONLY.
// ---------------------------------------------------------------------------

#include "zg/domain/enums.hpp"
#include "zg/policy/evaluator.hpp"
#include "zg/policy/policy_config.hpp"
#include "zg/transport/proposal_codec.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zg::transport {

inline constexpr std::size_t kMaxRobots           = 16;
inline constexpr int64_t     kDefaultForgetAfterMs = 60'000;

/// 1..kMaxIdLength characters from [A-Za-z0-9_.:-] (the proposal codec's set).  The restriction keeps the
/// ID safe to write into JSON and status lines without escaping.
[[nodiscard]] bool is_valid_robot_id(std::string_view id) noexcept;

/// Payload of PING / ESTOP / RESET: "robots=<id>[,<id>...]\n".  An EMPTY
/// payload is a valid empty list.  Anything else is rejected: unknown key,
/// empty or bad ID, duplicate ID, more than kMaxRobots IDs.
[[nodiscard]] std::optional<std::vector<std::string>> decode_robot_list(std::string_view payload);
[[nodiscard]] std::string encode_robot_list(const std::vector<std::string>& ids);

enum class Refusal {
    NONE,
    BAD_ROBOT_ID,        ///< a proposal's robot ID is not a valid ID
    BAD_ROBOT_LIST,      ///< the payload is not a valid robot list
    NO_ROBOT_NAMED,      ///< E-STOP / RESET without a robot
    UNKNOWN_ROBOT,       ///< E-STOP / RESET names a robot the agent does not know
    ROBOT_TABLE_FULL,    ///< a new robot would not fit
};
[[nodiscard]] const char* to_string(Refusal r) noexcept;

/// One robot.  Written by the IPC thread only.
struct RobotSlot {
    std::atomic<bool>     used{false};
    std::array<std::atomic<char>, kMaxIdLength + 1> id{};
    std::atomic<int>      latched{0};
    std::atomic<int>      armed{0};
    std::atomic<int64_t>  last_sequence{-1};   ///< last PERMITted proposal sequence
    std::atomic<int64_t>  last_rx_ns{0};
    std::atomic<uint64_t> requests{0}, permits{0}, rejects{0}, stops{0}, indeterminate{0},
                          watchdog_trips{0};

    [[nodiscard]] std::string id_string() const;
};

struct ProposalOutcome {
    zg::domain::Verdict                 verdict{zg::domain::Verdict::INDETERMINATE};
    std::vector<zg::domain::ReasonCode> reasons;
    Refusal                             refusal{Refusal::NONE};
    std::string                         robot_id;   ///< empty when the ID itself was refused
};

struct ControlOutcome {
    Refusal                  refusal{Refusal::NONE};
    std::vector<std::string> robots;   ///< the robots the message named
    [[nodiscard]] bool ok() const { return refusal == Refusal::NONE; }
};

/// The DECISION_REPLY payload.  "robot" and "refusal" are written only when set.
[[nodiscard]] std::string decision_json(int64_t seq, zg::domain::Verdict verdict,
                                        const std::vector<zg::domain::ReasonCode>& reasons,
                                        int64_t eval_ns, const std::string& robot_id = {},
                                        Refusal refusal = Refusal::NONE);

class RobotSupervisor {
public:
    struct Limits {
        int64_t watchdog_ns{500'000'000};
        int64_t forget_after_ns{kDefaultForgetAfterMs * 1'000'000LL};
    };
    explicit RobotSupervisor(Limits limits);

    // ── Decisions ──────────────────────────────────────────────────────────
    /// Judge one proposal for ITS robot.  Registers the robot on first use.
    [[nodiscard]] ProposalOutcome propose(const ProposalRequest& req,
                                          const zg::policy::PolicyConfig& config,
                                          const zg::policy::PolicyEvaluator& evaluator,
                                          int64_t now_ns);

    // ── Control messages (payload = robot list) ────────────────────────────
    /// HEALTH_PING: registers and arms the named robots.  No names = liveness only.
    [[nodiscard]] ControlOutcome ping(std::string_view payload, int64_t now_ns);
    /// ESTOP_NOTIFY: latch the named robots (all must be known).
    [[nodiscard]] ControlOutcome estop(std::string_view payload, int64_t now_ns);
    /// RESET_NOTIFY, already authorized: clear the latch of the named robots.
    [[nodiscard]] ControlOutcome reset(std::string_view payload, int64_t now_ns);
    /// SITE_STOP_NOTIFY: set the site-wide STOP.  Any client may; names no robot.
    ControlOutcome site_stop(int64_t now_ns);
    /// SITE_CLEAR_NOTIFY, already authorized: lift the site-wide STOP.  Latches stay as they are.
    ControlOutcome site_clear(int64_t now_ns);


    // ── Time ───────────────────────────────────────────────────────────────
    /// Watchdog + forgetting.  Returns the number of robots that tripped now.
    int tick(int64_t now_ns, std::vector<std::string>* tripped = nullptr);

    // ── Reads (safe from the status thread) ────────────────────────────────

    [[nodiscard]] uint64_t refused_table_full() const { return refused_full_.load(); }
    [[nodiscard]] uint64_t refused_other() const { return refused_other_.load(); }
    [[nodiscard]] uint64_t forgotten() const { return forgotten_.load(); }
    [[nodiscard]] const RobotSlot& slot(std::size_t i) const { return slots_[i]; }
    [[nodiscard]] std::size_t robot_count() const;
    [[nodiscard]] bool any_latched() const;
    [[nodiscard]] bool any_armed() const;
    [[nodiscard]] bool site_stop() const { return site_stop_.load(); }
    [[nodiscard]] uint64_t site_stops() const { return site_stops_.load(); }
    [[nodiscard]] uint64_t site_clears() const { return site_clears_.load(); }
    [[nodiscard]] const RobotSlot* find(std::string_view id) const;
    [[nodiscard]] const Limits& limits() const { return limits_; }

    /// {"latched":L,"site_stop":S,"robots":[{"id":..,"latched":..,"armed":..},...]}
    /// L = 1 when every NAMED robot is latched (any robot, when none is named).
    [[nodiscard]] std::string status_json(const std::vector<std::string>& named) const;

private:
    RobotSlot*  find_mut(std::string_view id);
    RobotSlot*  admit(std::string_view id, int64_t now_ns);
    void        forget_expired(int64_t now_ns);

    Limits                                  limits_;
    std::array<RobotSlot, kMaxRobots>       slots_;
    std::atomic<uint64_t>                   refused_full_{0}, refused_other_{0}, forgotten_{0};
    std::atomic<bool>                       site_stop_{false};
    std::atomic<uint64_t>                   site_stops_{0}, site_clears_{0};
};

}  // namespace zg::transport
