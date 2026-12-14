#pragma once
// ---------------------------------------------------------------------------
// zg/drive/agent_reply.hpp
//
// What zg-drive learns from one exchange with zg-agent, and the parser that
// turns the agent's reply frame into it.  Fail-closed: anything that cannot
// be read is INDETERMINATE, never PERMIT.
// ---------------------------------------------------------------------------
#include "zg/transport/message.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace zg::drive {

/// One robot as the agent reports it in a HEALTH_PONG.
struct RobotLatchState {
    std::string id;
    bool        latched{false};
    bool        armed{false};
};

struct AgentReply {
    bool        ok{false};     ///< the exchange worked and the frame is valid
    int         error{0};      ///< errno when !ok (EPERM = refused by the agent)
    zg::transport::MessageKind kind{zg::transport::MessageKind::INVALID};
    std::string verdict{"INDETERMINATE"};
    int64_t     seq{-1};       ///< sequence the agent says it decided
    std::vector<std::string> reasons;
    int         latched{-1};   ///< 0 / 1 from HEALTH_PONG: the named robots are latched; -1 unknown
    int         site_stop{-1}; ///< 0 / 1 from HEALTH_PONG: the site-wide STOP is set; -1 unknown
    std::vector<RobotLatchState> robots;   ///< per-robot state from HEALTH_PONG
    std::string robot;         ///< robot the decision is for (DECISION_REPLY), empty if none
    std::string refusal;       ///< why the agent refused (unknown_robot, robot_table_full, ...), or empty
    int64_t     rtt_ns{0};
};

/// Build a sealed frame.
[[nodiscard]] zg::transport::IpcMessage make_frame(zg::transport::MessageKind kind,
                                                   int64_t sequence,
                                                   const std::string& payload);

/// Parse a reply frame.  A frame that fails the header or CRC check gives
/// ok=false and error=EBADMSG.
[[nodiscard]] AgentReply reply_from_frame(const zg::transport::IpcMessage& frame);

}  // namespace zg::drive
