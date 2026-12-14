// ---------------------------------------------------------------------------
// Lab 01 -- lab01_server (STARTER): a bounded QNX message-passing service.
//
// The receive loop and the name registration are done for you.  You write
// the three parts marked TODO.  Until you do, every request is answered with
// MsgError(ENOSYS), so lab01_client fails quickly instead of hanging.
//
// The loop has four jobs, in this order:
//   1. wait for a message                         (MsgReceive)
//   2. handle pulses and QNX I/O messages         (rcvid == 0, _IO_CONNECT)
//   3. validate OUR message: size, version, type  (MsgError on failure)
//   4. decide and answer                          (MsgReply)
//
// Run it on the QNX target:   lab01_server &
// Compare with ../solution/lab01_server.cpp only after you have tried.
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

        const int rcvid = MsgReceive(attach->chid, &msg, sizeof(msg), &info);
        if (rcvid == -1) {
            if (errno == EINTR) continue;
            std::perror("lab01_server: MsgReceive");
            break;
        }

        // rcvid == 0 means a pulse: nobody is waiting for a reply.
        if (rcvid == 0) {
            // TODO 1: when msg.pulse.code == _PULSE_CODE_DISCONNECT a client went away.
            //         Free its connection with ConnectDetach(msg.pulse.scoid).
            continue;
        }

        // name_open() starts with a QNX _IO_CONNECT message: accept it.
        if (info.srcmsglen >= static_cast<int>(sizeof(uint16_t)) &&
            msg.io_type >= _IO_BASE && msg.io_type <= _IO_MAX) {
            if (msg.io_type == _IO_CONNECT) MsgReply(rcvid, EOK, nullptr, 0);
            else                            MsgError(rcvid, ENOSYS);
            continue;
        }

        // TODO 2: validate before trusting a single field.
        //   - info.srcmsglen (bytes the CLIENT sent) must equal sizeof(Request).
        //     Otherwise MsgError(rcvid, EBADMSG) and continue.
        //   - msg.request.version must be kProtocolVersion and .reserved must be 0.
        //     Otherwise MsgError(rcvid, EPROTO) and continue.
        // Hint: why srcmsglen and not msglen?  See the answer at the end of the README.

        // TODO 3: decide and reply, based on msg.request.type.
        //   kShutdown   -> MsgReply(rcvid, EOK, nullptr, 0), then set running = false.
        //   kSpeedCheck -> build a Reply{verdict, sequence} and MsgReply it:
        //                    sequence <= last_sequence          -> kRejectDuplicate
        //                    speed < 0 or > kMaxSpeedMmPerS     -> kRejectSpeed
        //                    otherwise                          -> kPermit
        //                  Remember the sequence of every request that is not a duplicate.
        //   anything else -> MsgError(rcvid, ENOTSUP).
        (void)last_sequence;
        MsgError(rcvid, ENOSYS);   // placeholder: replace with your handling
    }

    name_detach(attach, 0);
    std::printf("lab01_server: stopped\n");
    return 0;
}
