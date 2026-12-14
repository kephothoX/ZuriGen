// ---------------------------------------------------------------------------
// targets/qnx/drive/src/main.cpp
//
// zg-drive -- drive the ZuriGen hospital simulation on QNX.
//
// Every 100 ms zg-drive proposes one 0.5 m segment to the running zg-agent
// (name_open + MsgSend), moves the robot only when the agent's PERMIT matches
// that proposal, and redraws a text map.  Keys inject faults.
//
// Everything that is not QNX-specific is in libs/drive (host-tested): the
// world, the key handling, the drawing and the loop.  This file holds the
// terminal, the clock and the connection.  The MsgSend() itself is in
// agent_exchange.cpp.
//
// SIMULATION ONLY.
// ---------------------------------------------------------------------------
#ifndef ZG_QNX_TARGET
#error "zg-drive is a QNX-only target"
#endif

#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <errno.h>
#include <signal.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "zg/drive/agent_exchange.hpp"
#include "zg/drive/drive_loop.hpp"
#include "zg/drive/drive_presets.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace zg::drive;

constexpr const char* kService = "zg-agent";

volatile sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

// ── The agent, over QNX message passing ────────────────────────────────────
class QnxLink : public AgentLink {
public:
    explicit QnxLink(int coid) : coid_(coid) {}
    AgentReply exchange(const zg::transport::IpcMessage& request) override {
        return exchange_with_agent(coid_, request);
    }
private:
    int coid_;
};

// ── Keys: raw terminal, restored on every way out ──────────────────────────
class TerminalKeys : public KeySource {
public:
    TerminalKeys() {
        if (isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &saved_) == 0) {
            termios raw = saved_;
            raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
            raw.c_cc[VMIN]  = 0;   // read() returns at once, with or without a key
            raw.c_cc[VTIME] = 0;
            if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) active_ = true;
        }
    }
    ~TerminalKeys() override { restore(); }
    TerminalKeys(const TerminalKeys&) = delete;
    TerminalKeys& operator=(const TerminalKeys&) = delete;

    char poll() override {
        if (g_stop) return 'q';           // SIGINT / SIGTERM
        if (!active_) return 0;
        char c = 0;
        return read(STDIN_FILENO, &c, 1) == 1 ? c : 0;
    }
    void restore() {
        if (active_) {
            tcsetattr(STDIN_FILENO, TCSANOW, &saved_);
            active_ = false;
        }
    }
private:
    termios saved_{};
    bool    active_{false};
};

// ── Output and pacing ──────────────────────────────────────────────────────
class StdoutOutput : public Output {
public:
    void write(const std::string& text) override {
        std::fwrite(text.data(), 1, text.size(), stdout);
        std::fflush(stdout);
    }
};

// One step every 100 ms, measured from absolute deadlines so the pace does
// not drift with the time each exchange takes.
class StepClock : public Clock {
public:
    StepClock() { clock_gettime(CLOCK_MONOTONIC, &next_); }
    void wait_next_step() override {
        next_.tv_nsec += static_cast<long>(kStepDurationNs);
        while (next_.tv_nsec >= 1'000'000'000L) {
            next_.tv_nsec -= 1'000'000'000L;
            ++next_.tv_sec;
        }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next_, nullptr);
    }
private:
    timespec next_{};
};

void print_usage() {
    std::printf(
        "zg-drive -- drive the ZuriGen simulation through the running zg-agent (SIMULATION ONLY)\n"
        "\n"
        "usage: zg-drive [--scenario <id>] [options]\n"
        "\n"
        "  --scenario <id>       scenario to run (default clear-corridor; see --list)\n"
        "  --list                print the scenario ids and exit\n"
        "  --keys \"<step>:<key>,...\"  inject keys before the given step, e.g. 10:p,25:e,40:c\n"
        "                        several robots: 25:e@robot-02 aims the key at one robot;\n"
        "                        30:x,50:z are site-wide (x and z never take @robot)\n"
        "  --robot <id>          several robots: the robot that typed keys (p o s e c) act on\n"
        "  --steps <n>           stop after n steps (default 600, 0 = until arrival or q)\n"
        "  --plain               line output without terminal codes\n"
        "  --fast                do not wait 100 ms between steps\n"
        "  --frames <n>          plain mode: print the full map every n steps (default 10)\n"
        "  --operator-gid <gid>  join this group before connecting, so keys c and z can clear\n"
        "                        (start zg-agent with the same --operator-gid; needs root)\n"
        "  --help                this text\n"
        "\n"
        "keys:  p person 2 m ahead   o obstacle 2 m ahead   s one stale camera frame\n"
        "       e emergency stop of THIS robot only      c operator reset of this robot\n"
        "       x SITE-WIDE STOP: every robot   z operator clear of the site-wide STOP\n"
        "       q quit\n"
        "       (with several robots, --keys step:key@robot aims e, c, s at one robot;\n"
        "        x and z are for the whole site.  z never clears a robot's e-stop latch,\n"
        "        and c never lifts the site-wide STOP)\n"
        "\n"
        "exit codes: 0 finished, 2 agent not found or stopped answering, 3 bad usage\n"
        "last line:  ZG-DRIVE RESULT: <COMPLETED|STOPPED|MAX_STEPS|QUIT> steps=.. moved=.. "
        "last_verdict=.. reason=.. site_stop=0|1\n"
        "            (several robots add robots=.. arrived=.. and one ZG-DRIVE ROBOT line each)\n");
}

int connect_agent(int retries) {
    for (int i = 0; i < retries; ++i) {
        const int c = name_open(kService, 0);
        if (c != -1) return c;
        usleep(250'000);
    }
    return -1;
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    DriveOptions opt;
    std::string error;
    if (!parse_options(args, opt, error)) {
        std::fprintf(stderr, "zg-drive: %s (try --help)\n", error.c_str());
        return 3;
    }
    if (opt.help) {
        print_usage();
        return 0;
    }
    if (opt.list) {
        for (const auto& p : drive_presets()) std::printf("%-20s %s\n", p.id.c_str(), p.summary.c_str());
        std::printf("\nseveral robots through the same agent:\n");
        for (const auto& p : multi_drive_presets()) std::printf("%-20s %s\n", p.id.c_str(), p.summary.c_str());
        return 0;
    }
    if (find_preset(opt.scenario) == nullptr && find_multi_preset(opt.scenario) == nullptr) {
        std::fprintf(stderr, "zg-drive: unknown scenario '%s' (see --list)\n", opt.scenario.c_str());
        return 3;
    }

    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);

    // Operator rights for key c: the agent asks the kernel who we are and
    // accepts the operator group.  Join it BEFORE name_open (same as zg-selftest).
    if (opt.operator_gid >= 0) {
        const gid_t gid = static_cast<gid_t>(opt.operator_gid);
        if (geteuid() == 0 && setgroups(1, &gid) == 0 && setgid(gid) == 0) {
            std::printf("joined operator group %lld\n", static_cast<long long>(opt.operator_gid));
        } else {
            std::printf("warning: could not join operator group %lld (run as root); "
                        "key c will be refused\n", static_cast<long long>(opt.operator_gid));
        }
    }

    const int coid = connect_agent(10);
    if (coid == -1) {
        std::fprintf(stderr,
                     "zg-drive: cannot find zg-agent (name_open failed, errno %d).\n"
                     "Start it first, for example:  sudo ./zg-agent --evidence-dir /tmp --operator-gid 3000 &\n",
                     errno);
        return 2;
    }

    QnxLink link(coid);
    TerminalKeys keys;
    StdoutOutput out;
    StepClock clock;
    const int code = run_drive(opt, link, keys, out, clock);
    keys.restore();
    ConnectDetach(coid);
    return code;
}
