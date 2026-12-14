// ---------------------------------------------------------------------------
// Lab 01 -- lab01_client: talks to lab01_server and checks every answer.
//
// It is also the lab's automated assessment: each scenario prints
// [PASS]/[FAIL], and the last line is "ZG-LAB01 PASS" or "ZG-LAB01 FAIL".
//
// Run it on the QNX target after starting the server:   lab01_client
// ---------------------------------------------------------------------------
#include "../lab01_protocol.hpp"
#include "../../common/lab_check.hpp"

#include <sys/dispatch.h>   // name_open, name_close
#include <sys/neutrino.h>   // MsgSend

#include <cerrno>
#include <cstring>
#include <string>
#include <unistd.h>

using namespace lab01;

namespace {

int g_server = -1;   // connection id returned by name_open()

/// Send `bytes` of `data`; returns 0 and fills `reply`, or -1 with errno set.
long send_raw(const void* data, std::size_t bytes, Reply* reply) {
    return MsgSend(g_server, data, bytes, reply, reply ? sizeof(*reply) : 0);
}

Request speed_request(uint32_t sequence, int32_t speed) {
    return Request{kSpeedCheck, kProtocolVersion, sequence, speed, 0};
}

/// Expect a normal reply with the given verdict.
void expect_verdict(const char* what, const Request& req, int32_t verdict) {
    Reply reply{-1, 0};
    const long rc = send_raw(&req, sizeof(req), &reply);
    lab::check(what, rc == 0 && reply.verdict == verdict && reply.sequence == req.sequence,
               "verdict=" + std::to_string(reply.verdict));
}

/// Expect the server to refuse the message with MsgError(errno_expected).
void expect_error(const char* what, const void* data, std::size_t bytes, int errno_expected) {
    Reply reply{};
    errno = 0;
    const long rc = send_raw(data, bytes, &reply);
    lab::check(what, rc == -1 && errno == errno_expected,
               std::string("errno=") + std::strerror(errno));
}

}  // namespace

int main() {
    lab::step("Connect: name_open() finds the server through /dev/name/local");
    for (int attempt = 0; attempt < 20 && g_server == -1; ++attempt) {
        g_server = name_open(kServiceName, 0);
        if (g_server == -1) usleep(100'000);   // server may still be starting
    }
    if (!lab::check("connected to zg-lab01", g_server != -1)) return lab::finish("LAB01");

    lab::step("Normal requests");
    expect_verdict("0.40 m/s is permitted", speed_request(1, 400), kPermit);
    expect_verdict("0.60 m/s (the limit) is permitted", speed_request(2, 600), kPermit);
    expect_verdict("0.90 m/s is rejected", speed_request(3, 900), kRejectSpeed);
    expect_verdict("negative speed is rejected", speed_request(4, -1), kRejectSpeed);

    lab::step("Replay protection");
    expect_verdict("re-sending sequence 4 is rejected", speed_request(4, 400), kRejectDuplicate);
    expect_verdict("an older sequence is rejected", speed_request(2, 400), kRejectDuplicate);
    expect_verdict("the next sequence is accepted again", speed_request(5, 400), kPermit);

    lab::step("Malformed messages fail closed (and do not crash the server)");
    const Request good = speed_request(6, 400);
    expect_error("short message (8 of 16 bytes)", &good, 8, EBADMSG);
    char oversized[64] = {};
    std::memcpy(oversized, &good, sizeof(good));
    expect_error("oversized message (64 bytes)", oversized, sizeof(oversized), EBADMSG);
    Request wrong_version = good;
    wrong_version.version = 9;
    expect_error("unknown protocol version", &wrong_version, sizeof(wrong_version), EPROTO);
    Request dirty = good;
    dirty.reserved = 0xFFFF;
    expect_error("non-zero reserved field", &dirty, sizeof(dirty), EPROTO);
    Request unknown = good;
    unknown.type = 0x2FFF;
    expect_error("unknown message type", &unknown, sizeof(unknown), ENOTSUP);
    expect_verdict("server still answers after bad input", speed_request(7, 400), kPermit);

    lab::step("Disconnect and reconnect");
    name_close(g_server);
    g_server = name_open(kServiceName, 0);
    lab::check("reconnected", g_server != -1);
    expect_verdict("state survives a reconnect (sequence 7 is still used)", speed_request(7, 400),
                   kRejectDuplicate);

    lab::step("Shutdown");
    const Request stop{kShutdown, kProtocolVersion, 8, 0, 0};
    lab::check("server accepted shutdown", send_raw(&stop, sizeof(stop), nullptr) == 0);
    name_close(g_server);
    return lab::finish("LAB01");
}
