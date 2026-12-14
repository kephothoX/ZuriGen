// ---------------------------------------------------------------------------
// Lab 01 -- lab01_server: a bounded QNX message-passing service.
//
// The server loop has four jobs, in this order:
//   1. wait for a message                         (MsgReceive)
//   2. handle pulses and QNX I/O messages         (rcvid == 0, _IO_CONNECT)
//   3. validate OUR message: size, version, type  (MsgError on failure)
//   4. decide and answer                          (MsgReply)
//
// Run it on the QNX target:   lab01_server &
// ---------------------------------------------------------------------------
#include "../lab01_protocol.hpp"

#include <sys/dispatch.h>   // name_attach, name_detach
#include <sys/iomsg.h>      // _IO_CONNECT, _IO_BASE, _IO_MAX
#include <sys/neutrino.h>   // MsgReceive, MsgReply, MsgError, struct _pulse

#include <cerrno>
#include <cstdio>
#include <cstring>

using namespace lab01;

namespace {

/// Everything the server can receive: one of our requests, a pulse
/// (a small kernel notification), or the header of a QNX I/O message.
union ReceiveBuffer {
    Request  request;
    _pulse   pulse;
    uint16_t io_type;
};

}  // namespace

int main() {
    // 1) Register the name.  The kernel creates a channel for us and makes
    //    it reachable as /dev/name/local/zg-lab01.
    name_attach_t* attach = name_attach(nullptr, kServiceName, 0);
    if (attach == nullptr) {
        std::perror("lab01_server: name_attach");
        return 1;
    }
    std::printf("lab01_server: listening as %s (channel %d)\n", kServiceName, attach->chid);
    std::fflush(stdout);

    uint32_t last_sequence = 0;   // replay protection: sequence must increase
    bool     running       = true;

    while (running) {
        ReceiveBuffer msg;
        std::memset(&msg, 0, sizeof(msg));
        _msg_info info{};

        // The client is blocked (REPLY-blocked) from here until we answer.
        const int rcvid = MsgReceive(attach->chid, &msg, sizeof(msg), &info);
        if (rcvid == -1) {
            if (errno == EINTR) continue;
            std::perror("lab01_server: MsgReceive");
            break;
        }

        // 2a) rcvid == 0 means a pulse: nobody is waiting for a reply.
        if (rcvid == 0) {
            if (msg.pulse.code == _PULSE_CODE_DISCONNECT) {
                ConnectDetach(msg.pulse.scoid);   // a client went away: free its connection
            }
            continue;
        }

        // 2b) name_open() starts with a QNX _IO_CONNECT message: accept it.
        //     Any other QNX I/O message is not something this server supports.
        if (info.srcmsglen >= static_cast<int>(sizeof(uint16_t)) &&
            msg.io_type >= _IO_BASE && msg.io_type <= _IO_MAX) {
            if (msg.io_type == _IO_CONNECT) MsgReply(rcvid, EOK, nullptr, 0);
            else                            MsgError(rcvid, ENOSYS);
            continue;
        }

        // 3) Validate before trusting a single field.
        //    srcmsglen is how many bytes the CLIENT sent: it must be exactly
        //    one Request, not more and not less.
        if (info.srcmsglen != static_cast<int>(sizeof(Request))) {
            MsgError(rcvid, EBADMSG);   // client's MsgSend() fails with errno EBADMSG
            continue;
        }
        const Request& req = msg.request;
        if (req.version != kProtocolVersion || req.reserved != 0) {
            MsgError(rcvid, EPROTO);
            continue;
        }

        // 4) Decide and reply.
        switch (req.type) {
        case kShutdown:
            MsgReply(rcvid, EOK, nullptr, 0);
            running = false;
            break;

        case kSpeedCheck: {
            Reply reply{kPermit, req.sequence};
            if (req.sequence <= last_sequence) {
                reply.verdict = kRejectDuplicate;     // replayed or out-of-order request
            } else if (req.speed_mm_per_s < 0 || req.speed_mm_per_s > kMaxSpeedMmPerS) {
                reply.verdict = kRejectSpeed;
            }
            if (reply.verdict != kRejectDuplicate) last_sequence = req.sequence;
            MsgReply(rcvid, EOK, &reply, sizeof(reply));
            break;
        }

        default:
            MsgError(rcvid, ENOTSUP);   // valid framing, unknown request type
            break;
        }
    }

    name_detach(attach, 0);
    std::printf("lab01_server: stopped\n");
    return 0;
}
