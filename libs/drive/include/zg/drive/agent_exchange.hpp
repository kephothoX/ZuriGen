#pragma once
// ---------------------------------------------------------------------------
// zg/drive/agent_exchange.hpp
//
// The one function that talks to zg-agent: it sends a frame with MsgSend()
// and returns what came back.  Defined in targets/qnx/drive/src/agent_exchange.cpp
// (codelab 13, TODO 1).  QNX only.
// ---------------------------------------------------------------------------
#include "zg/drive/agent_reply.hpp"

namespace zg::drive {

/// `coid` is the connection returned by name_open("zg-agent").
[[nodiscard]] AgentReply exchange_with_agent(int coid, const zg::transport::IpcMessage& request);

}  // namespace zg::drive
