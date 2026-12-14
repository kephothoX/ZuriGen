// agent_exchange.cpp -- one message exchange with zg-agent.
//
// Lab 13, TODO 1.  This is the only place zg-drive calls MsgSend().
#include "zg/drive/agent_exchange.hpp"
#include <sys/neutrino.h>
#include <cerrno>
#include <ctime>
namespace zg::drive {
/// TODO 1: send `request` to the agent and return what came back.
///   1. Zero a reply:  zg::transport::IpcMessage reply{};
///   2. MsgSend(coid, &request, sizeof(request), &reply, sizeof(reply));
///   3. If it returns -1, return an AgentReply with ok=false and error=errno.
///      (This is how the agent's MsgError(rcvid, EPERM) reaches you.)
///   4. If !zg::transport::is_frame_valid(reply), return ok=false, error=EBADMSG.
///   5. Otherwise return reply_from_frame(reply).
///      Optional: time the call with clock_gettime(CLOCK_MONOTONIC, ...) and set result.rtt_ns.
AgentReply exchange_with_agent(int coid, const zg::transport::IpcMessage& request) {
    (void)coid;
    (void)request;
    AgentReply not_written;
    not_written.ok    = false;   // nothing is sent until you write this
    not_written.error = ENOSYS;
    return not_written;
}
}  // namespace zg::drive