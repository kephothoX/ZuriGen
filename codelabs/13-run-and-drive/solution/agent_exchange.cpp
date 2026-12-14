// agent_exchange.cpp -- one message exchange with zg-agent.
//
// This is the only place zg-drive calls MsgSend().
#include "zg/drive/agent_exchange.hpp"

#include <sys/neutrino.h>
#include <cerrno>
#include <ctime>

namespace zg::drive {

AgentReply exchange_with_agent(int coid, const zg::transport::IpcMessage& request) {
    zg::transport::IpcMessage reply{};

    timespec t0{}, t1{};
    clock_gettime(CLOCK_MONOTONIC, &t0);
    const long rc = MsgSend(coid, &request, sizeof(request), &reply, sizeof(reply));
    clock_gettime(CLOCK_MONOTONIC, &t1);

    if (rc == -1) {
        // errno is how the agent's MsgError(EPERM) reaches the caller.
        AgentReply failed;
        failed.ok    = false;
        failed.error = errno;
        return failed;
    }
    if (!zg::transport::is_frame_valid(reply)) {
        AgentReply bad;
        bad.ok    = false;
        bad.error = EBADMSG;
        return bad;
    }

    AgentReply result = reply_from_frame(reply);
    result.rtt_ns = (static_cast<int64_t>(t1.tv_sec) - t0.tv_sec) * 1'000'000'000LL +
                    (static_cast<int64_t>(t1.tv_nsec) - t0.tv_nsec);
    return result;
}

}  // namespace zg::drive
