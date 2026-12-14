// ---------------------------------------------------------------------------
// Lab 07 -- fixed-priority channels.
//
// QNX normally lets a server thread inherit the priority of the client it is
// serving.  That is useful in general, but a safety supervisor wants its
// decisions to run at ONE known priority whoever asks.  The channel flag
// _NTO_CHF_FIXED_PRIORITY turns inheritance off.  zg-agent does this.
//
// This program runs a server thread at priority 50 and a client thread at
// priority 10 in one process, sends a few messages and asks the server which
// priority it ran at while handling each one.  The check expects 50 every time.
//
// Run it on the QNX target:   lab07_fixed_priority
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"
#include <sys/neutrino.h>
#include <sys/sched.h>
#include <pthread.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <vector>
namespace {
constexpr int kServerPrio = 50;
constexpr int kClientPrio = 10;
constexpr int kMessages   = 5;
struct Request { int quit; };
struct Reply   { int serving_prio; };
int g_chid = -1;
std::vector<int> g_seen;     // serving priority observed for each message
bool g_server_prio_ok = false;
bool g_client_prio_ok = false;
bool set_fifo(int prio) {
    sched_param sp{};
    sp.sched_priority = prio;
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0;
}
int current_priority() {
    sched_param sp{};
    return SchedGet(0, 0, &sp) == -1 ? -1 : sp.sched_curpriority;
}
void* server_thread(void*) {
    g_server_prio_ok = set_fifo(kServerPrio);
    for (;;) {
        Request req{};
        const int rcvid = MsgReceive(g_chid, &req, sizeof(req), nullptr);
        if (rcvid == -1) { if (errno == EINTR) continue; break; }
        if (rcvid == 0) continue;                        // a pulse: nobody to answer
        // The priority this thread is running at RIGHT NOW, while it serves the client.
        const Reply rep{current_priority()};
        MsgReply(rcvid, EOK, &rep, sizeof(rep));
        if (req.quit) break;
        g_seen.push_back(rep.serving_prio);
    }
    return nullptr;
}
void* client_thread(void*) {
    g_client_prio_ok = set_fifo(kClientPrio);
    const int coid = ConnectAttach(ND_LOCAL_NODE, 0, g_chid, _NTO_SIDE_CHANNEL, 0);
    if (coid == -1) return nullptr;
    for (int i = 0; i <= kMessages; ++i) {
        Request req{i == kMessages};                     // the last one tells the server to stop
        Reply rep{};
        MsgSend(coid, &req, sizeof(req), &rep, sizeof(rep));
    }
    ConnectDetach(coid);
    return nullptr;
}
}  // namespace
int main() {
    lab::step("Create the channel");
    // TODO 1: create the channel so the server thread keeps its OWN priority.
    //   Hint: ChannelCreate(flags) takes _NTO_CHF_FIXED_PRIORITY.  The starter passes 0,
    //   which leaves priority inheritance switched on.
    const unsigned flags = 0;
    g_chid = ChannelCreate(flags);
    lab::check("channel created", g_chid != -1);
    lab::step("Serve five messages from a priority-10 client");
    pthread_t server{}, client{};
    pthread_create(&server, nullptr, server_thread, nullptr);
    pthread_create(&client, nullptr, client_thread, nullptr);
    pthread_join(client, nullptr);
    pthread_join(server, nullptr);
    lab::check("server thread could be set to SCHED_FIFO 50 (run as root)", g_server_prio_ok);
    lab::check("client thread could be set to SCHED_FIFO 10", g_client_prio_ok);
    lab::check("every message was served", static_cast<int>(g_seen.size()) == kMessages,
               "served=" + std::to_string(g_seen.size()));
    int wrong = 0;
    for (int p : g_seen) if (p != kServerPrio) ++wrong;
    std::printf("serving priorities:");
    for (int p : g_seen) std::printf(" %d", p);
    std::printf("\n");
    lab::check("every decision ran at the server's own priority, not the client's",
               !g_seen.empty() && wrong == 0, "client=" + std::to_string(kClientPrio) +
               " server=" + std::to_string(kServerPrio));
    return lab::finish("LAB07");
}
