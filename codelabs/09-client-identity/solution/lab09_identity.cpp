// ---------------------------------------------------------------------------
// Lab 09 -- who is asking?  Client identity and operator authorization.
//
// A message does not say who sent it that you can trust.  The kernel does:
// ConnectClientInfo(scoid, ...) returns the sender's process id and
// credentials.  zg-agent uses it to decide who may clear the emergency-stop
// latch: only a process in the operator group.  Everyone else gets EPERM.
//
// This program is a tiny server with one request, RESET.  It forks three
// clients one after the other:
//   1. root with the operator group (gid 3000)   -> must be allowed
//   2. user 65534 (nobody), no operator group    -> must get EPERM
//   3. root WITHOUT the operator group           -> must get EPERM
// Being root is not the same as being an operator.
//
// Run it on the QNX target (as root):   lab09_identity
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <sys/wait.h>
#include <grp.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
namespace {
constexpr const char* kName = "zg-lab09";
constexpr gid_t kOperatorGid = 3000;
union Receive {
    int      request;       // our message: one int, 1 = RESET
    _pulse   pulse;
    uint16_t io_type;
};
/// TODO 1: ask the kernel who sent the message with this scoid and decide.
/// Return true only when the sender is in the operator group (its egid or any
/// supplementary group equals kOperatorGid).
///   Hint: struct _client_info ci{}; ConnectClientInfo(scoid, &ci, __NGROUPS_MAX);
///   ci.cred.egid, ci.cred.ngroups, ci.cred.grouplist[i].
bool is_operator(int scoid) {
    struct _client_info ci{};
    if (ConnectClientInfo(scoid, &ci, __NGROUPS_MAX) == -1) return false;   // cannot tell: refuse
    if (ci.cred.egid == kOperatorGid) return true;
    const uint32_t n = ci.cred.ngroups < __NGROUPS_MAX ? ci.cred.ngroups : __NGROUPS_MAX;
    for (uint32_t i = 0; i < n; ++i) {
        if (ci.cred.grouplist[i] == kOperatorGid) return true;
    }
    return false;
}
/// Client side, runs in the forked child.  Returns the child's exit code:
/// 0 when the outcome was the one `want_allowed` asked for.
int client(int variant, bool want_allowed) {
    if (variant == 1) {            // root, operator group
        const gid_t groups[1] = {kOperatorGid};
        if (setgroups(1, groups) != 0) return 10;
    } else if (variant == 2) {     // an ordinary user
        if (setgid(65534) != 0 || setuid(65534) != 0) return 11;
    } else {                       // root, no groups at all
        if (setgroups(0, nullptr) != 0) return 12;
    }
    const int coid = name_open(kName, 0);
    if (coid == -1) return 13;
    int request = 1;
    errno = 0;
    const long rc = MsgSend(coid, &request, sizeof(request), nullptr, 0);
    const int err = errno;
    name_close(coid);
    const bool allowed = (rc == 0);
    if (allowed != want_allowed) return 20;
    if (!allowed && err != EPERM) return 21;
    return 0;
}
/// Serve messages until one RESET has been answered.
void serve_one(name_attach_t* att) {
    for (;;) {
        Receive msg{};
        _msg_info info{};
        const int rcvid = MsgReceive(att->chid, &msg, sizeof(msg), &info);
        if (rcvid == -1) { if (errno == EINTR) continue; return; }
        if (rcvid == 0) {
            if (msg.pulse.code == _PULSE_CODE_DISCONNECT) ConnectDetach(msg.pulse.scoid);
            continue;
        }
        if (info.srcmsglen >= static_cast<int>(sizeof(uint16_t)) && msg.io_type >= _IO_BASE &&
            msg.io_type <= _IO_MAX) {                       // name_open() handshake
            if (msg.io_type == _IO_CONNECT) MsgReply(rcvid, EOK, nullptr, 0);
            else                            MsgError(rcvid, ENOSYS);
            continue;
        }
        if (is_operator(info.scoid)) MsgReply(rcvid, EOK, nullptr, 0);
        else                         MsgError(rcvid, EPERM);   // the client's MsgSend fails with EPERM
        return;
    }
}
void run_case(name_attach_t* att, int variant, bool want_allowed, const char* what) {
    const pid_t pid = fork();
    if (pid == 0) _exit(client(variant, want_allowed));
    if (pid < 0) { lab::check(what, false, "fork failed"); return; }
    serve_one(att);
    int status = 0;
    waitpid(pid, &status, 0);
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : 99;
    lab::check(what, code == 0, "child exit " + std::to_string(code));
}
}  // namespace
int main() {
    lab::step("Start the server");
    name_attach_t* att = name_attach(nullptr, kName, 0);
    lab::check("name_attach(zg-lab09)", att != nullptr);
    if (att == nullptr) return lab::finish("LAB09");
    lab::step("Three clients ask for RESET");
    run_case(att, 1, true,  "root in the operator group is allowed");
    run_case(att, 2, false, "user 65534 is refused with EPERM");
    run_case(att, 3, false, "root without the operator group is refused with EPERM");
    name_detach(att, 0);
    return lab::finish("LAB09");
}
