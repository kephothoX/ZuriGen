#pragma once
// ---------------------------------------------------------------------------
// zg/drive/local_agent.hpp
//
// zg-agent's decision logic, in-process.  It runs the SAME portable code as
// the agent (zg/transport/robot_supervisor.hpp): decode_proposal ->
// per-robot state -> PolicyEvaluator with the demo policy.  Per robot: the
// latch (ESTOP names robots), the permit sequence and the watchdog (tick()).
// RESET and SITE_CLEAR work only for an operator; SITE_STOP for anyone.  Used by the host tests and by the
// codelab's check program.  It is NOT the agent: no QNX, no real clock (time is advanced by
// proposals and by tick()).
// ---------------------------------------------------------------------------

#include "zg/drive/drive_session.hpp"
#include "zg/policy/demo_policy.hpp"
#include "zg/policy/evaluator.hpp"
#include "zg/transport/robot_supervisor.hpp"

#include <cstdint>
#include <string>

namespace zg::drive {

class LocalAgent : public AgentLink {
public:
    /// `operator_caller`: whether RESET_NOTIFY and SITE_CLEAR_NOTIFY from this caller are allowed.
    explicit LocalAgent(bool operator_caller = true);

    [[nodiscard]] AgentReply exchange(const zg::transport::IpcMessage& request) override;

    /// Advance the agent's clock and run the watchdog (as the agent's 100 ms pulse does).
    void tick(int64_t elapsed_ms);

    /// True when any robot is latched.
    [[nodiscard]] bool latched() const { return robots_.any_latched(); }
    [[nodiscard]] bool latched(const std::string& robot_id) const;
    [[nodiscard]] const zg::transport::RobotSupervisor& robots() const { return robots_; }
    [[nodiscard]] int64_t proposals_seen() const { return proposals_; }
    [[nodiscard]] int64_t pings_seen() const { return pings_; }

private:
    zg::policy::PolicyConfig         policy_;
    zg::policy::PolicyEvaluator      evaluator_;
    zg::transport::RobotSupervisor   robots_;
    bool    operator_caller_;
    int64_t now_ns_{1'000'000'000};
    int64_t proposals_{0};
    int64_t pings_{0};
};

}  // namespace zg::drive