// ---------------------------------------------------------------------------
// targets/qnx/client/src/main.cpp
//
// zg-selftest -- on-target acceptance test and latency benchmark for zg-agent.
//
// Runs on QNX 8.0 next to the agent and talks to it over real native IPC
// (name_open + MsgSend).  Exit status 0 only when every check passed.
//
// Besides the single-robot policy, latch, operator, malformed-input and
// real-time checks, it checks SEVERAL robots: isolation of latch, permits,
// sequences and watchdog; the scope of E-STOP and RESET (only the named
// robots); the site-wide STOP (every robot, also one first seen while it is set;
// clear for operators only; independent of the per-robot latches); and the
// bounded robot table.  The multi-robot and site-wide checks need --operator-gid.
//
// SIMULATION ONLY.
// ---------------------------------------------------------------------------

#ifndef ZG_QNX_TARGET
#error "zg-selftest is a QNX-only target"
#endif

#include <sys/neutrino.h>
#include <sys/dispatch.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "zg/transport/message.hpp"
#include "zg/transport/proposal_codec.hpp"
#include "zg/transport/robot_supervisor.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace zg::transport;
using zg::domain::DetectionClass;

constexpr const char* kService = "zg-agent";
constexpr const char* kStatus  = "/dev/zg/status";

int g_coid   = -1;
int g_passed = 0;
int g_failed = 0;
int64_t g_seq = 0;

int64_t mono_ns() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1'000'000'000LL + ts.tv_nsec;
}

void check(const char* name, bool ok, const std::string& detail = {}) {
    std::printf("[%s] %s%s%s\n", ok ? "PASS" : "FAIL", name,
                detail.empty() ? "" : "  -- ", detail.c_str());
    std::fflush(stdout);
    (ok ? g_passed : g_failed)++;
}

// ── Transport helpers ───────────────────────────────────────────────────────

struct Reply {
    bool        ok{false};          // MsgSend succeeded and frame is valid
    uint8_t     kind{0};
    std::string json;
    std::string verdict;
    int64_t     rtt_ns{0};
};

std::string json_string_field(const std::string& j, const std::string& key) {
    const std::string needle = "\"" + key + "\":\"";
    auto p = j.find(needle);
    if (p == std::string::npos) return {};
    p += needle.size();
    return j.substr(p, j.find('"', p) - p);
}

bool has_reason(const Reply& r, const char* code) {
    return r.json.find(std::string("\"") + code + "\"") != std::string::npos;
}

Reply parse_reply(const IpcMessage& m, int64_t rtt) {
    Reply r;
    r.rtt_ns = rtt;
    r.ok     = is_frame_valid(m);
    r.kind   = m.header.kind;
    r.json   = get_payload_string(m);
    r.verdict = json_string_field(r.json, "verdict");
    return r;
}

Reply send_raw(const void* buf, std::size_t len) {
    static IpcMessage rep;
    rep = IpcMessage{};   // reset every field (memset would bypass the default initializers)
    const int64_t t0 = mono_ns();
    const long rc = MsgSend(g_coid, buf, len, &rep, sizeof(rep));
    const int64_t t1 = mono_ns();
    if (rc == -1) return Reply{};
    return parse_reply(rep, t1 - t0);
}

IpcMessage make_msg(MessageKind kind, int64_t seq, const std::string& payload) {
    IpcMessage m{};
    m.header.magic   = kMagic;
    m.header.version = kProtocolVersion;
    m.header.kind    = static_cast<uint8_t>(kind);
    m.header.flags   = MessageFlags::SIMULATION_ONLY;
    m.sequence       = seq;
    set_payload_string(m, payload);
    seal(m);
    return m;
}

Reply send_frame(const IpcMessage& m) { return send_raw(&m, sizeof(m)); }

/// PING / ESTOP / RESET name the robots they apply to ("robots=a,b\n").
/// SITE_STOP / SITE_CLEAR name none: their payload is empty.
Reply send_control(MessageKind kind, const std::vector<std::string>& robots) {
    const bool names_robots = kind == MessageKind::HEALTH_PING ||
                              kind == MessageKind::ESTOP_NOTIFY ||
                              kind == MessageKind::RESET_NOTIFY;
    return send_frame(make_msg(kind, ++g_seq,
                               names_robots ? encode_robot_list(robots) : std::string()));
}

/// The robot most of this test is about.
Reply send_control(MessageKind kind) {
    return send_control(kind, {"robot-1"});
}

// ── Proposal builders ───────────────────────────────────────────────────────

ProposalRequest base_request() {
    ProposalRequest r;
    r.action_id   = "act-" + std::to_string(g_seq + 1);
    r.robot_id    = "robot-1";
    r.mission_id  = "mission-1";
    r.sequence    = ++g_seq;
    r.ttl_ms      = 2000;
    r.start_x_m   = 2.0; r.start_y_m = 2.0;
    r.end_x_m     = 6.0; r.end_y_m   = 2.0;
    r.speed_mps   = 0.4;
    r.robot_x_m   = 2.0; r.robot_y_m = 2.0;
    r.localization_valid = true;
    ObservationWire o;
    o.age_ms = 10; o.confidence = 0.95; o.sensor_healthy = true;
    r.observations.push_back(o);
    return r;
}

/// A clear-corridor proposal of one robot with ITS OWN sequence number.
ProposalRequest request_for(const std::string& robot, int64_t sequence) {
    ProposalRequest r = base_request();
    r.robot_id  = robot;
    r.action_id = "act-" + robot + "-" + std::to_string(sequence);
    r.sequence  = sequence;
    return r;
}

Reply send_proposal(const ProposalRequest& r) {
    return send_frame(make_msg(MessageKind::PROPOSAL_REQUEST, r.sequence,
                               encode_proposal(r)));
}

bool expect(const char* name, const Reply& r, const char* verdict,
            const char* reason = nullptr) {
    bool ok = r.ok && r.verdict == verdict &&
              (reason == nullptr || has_reason(r, reason));
    std::string d = "verdict=" + r.verdict;
    if (reason) d += " want_reason=" + std::string(reason);
    check(name, ok, d);
    return ok;
}

// ── Status resource manager ─────────────────────────────────────────────────

std::string read_status() {
    std::string out;
    FILE* f = std::fopen(kStatus, "r");
    if (!f) return out;
    char buf[512];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return out;
}

long long status_value(const std::string& s, const std::string& key) {
    const auto p = s.find(key + "=");
    if (p == std::string::npos) return -1;
    return std::atoll(s.c_str() + p + key.size() + 1);
}

// ── Benchmark ───────────────────────────────────────────────────────────────

struct Bench { double p50, p90, p99, max, mean; int n; int bad; };

Bench run_bench(int n, int warmup) {
    std::vector<int64_t> rtt;
    rtt.reserve(static_cast<std::size_t>(n));
    int bad = 0;
    for (int i = 0; i < warmup + n; ++i) {
        const auto rep = send_proposal(base_request());
        if (!rep.ok || rep.verdict != "PERMIT") { ++bad; continue; }
        if (i >= warmup) rtt.push_back(rep.rtt_ns);
    }
    Bench b{0, 0, 0, 0, 0, static_cast<int>(rtt.size()), bad};
    if (rtt.empty()) return b;
    std::sort(rtt.begin(), rtt.end());
    auto at = [&](double p) {
        return static_cast<double>(rtt[static_cast<std::size_t>(
                   p * static_cast<double>(rtt.size() - 1) + 0.5)]) / 1000.0;
    };
    double sum = 0;
    for (auto v : rtt) sum += static_cast<double>(v);
    b.p50 = at(0.50); b.p90 = at(0.90); b.p99 = at(0.99);
    b.max = static_cast<double>(rtt.back()) / 1000.0;
    b.mean = sum / static_cast<double>(rtt.size()) / 1000.0;
    return b;
}

void print_bench(const char* label, const Bench& b) {
    std::printf("ZG-BENCH %s n=%d bad=%d rtt_us p50=%.1f p90=%.1f p99=%.1f max=%.1f mean=%.1f\n",
                label, b.n, b.bad, b.p50, b.p90, b.p99, b.max, b.mean);
    std::fflush(stdout);
}

// CPU hogs at the default (low) priority to demonstrate priority isolation.
std::atomic<bool> g_hog_run{false};
void* hog_main(void*) {
    volatile uint64_t x = 0;
    while (g_hog_run.load(std::memory_order_relaxed)) { x = x + 1; }
    return nullptr;
}

bool set_prio(int prio) {
    sched_param sp{};
    sp.sched_priority = prio;
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0;
}

int connect_agent(int retries) {
    for (int i = 0; i < retries; ++i) {
        const int c = name_open(kService, 0);
        if (c != -1) return c;
        usleep(250'000);
    }
    return -1;
}

int g_operator_gid = -1;   ///< --operator-gid: the group the agent treats as operators
int g_forget_ms    = 0;    ///< --forget-after-ms: the agent's value; > 0 enables the forgetting checks

/// Run `body` in a child process that has dropped to uid/gid (no
/// supplementary groups) and opened its OWN connection, so the agent sees
/// the child's credentials.  Returns the child's exit status (0 = success).
int run_as_client(uid_t uid, gid_t gid, const std::function<int()>& body) {
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == -1) return 100;
    if (pid == 0) {
        if (setgroups(0, nullptr) != 0 || setgid(gid) != 0 || setuid(uid) != 0) _exit(101);
        g_coid = connect_agent(10);
        if (g_coid == -1) _exit(102);
        _exit(body());
    }
    int status = 0;
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) return 103;
    return WEXITSTATUS(status);
}

}  // namespace

int main(int argc, char** argv) {
    int bench_n = 2000;
    int watchdog_wait_ms = 800;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--bench" && i + 1 < argc)       bench_n = std::atoi(argv[++i]);
        else if (a == "--watchdog-wait-ms" && i + 1 < argc)
            watchdog_wait_ms = std::atoi(argv[++i]);
        else if (a == "--operator-gid" && i + 1 < argc)
            g_operator_gid = std::atoi(argv[++i]);
        else if (a == "--forget-after-ms" && i + 1 < argc)
            g_forget_ms = std::atoi(argv[++i]);
    }

    std::printf("ZG-SELFTEST start (SIMULATION ONLY)\n");

    // The self-test resets the latch between cases, so it must be an operator.
    // In a deployment the operator account is put in the group by the system
    // configuration; here the test joins it itself (it starts as root).
    if (g_operator_gid >= 0) {
        const gid_t gid = static_cast<gid_t>(g_operator_gid);
        const bool joined = setgroups(1, &gid) == 0 && setgid(gid) == 0;
        const std::string what = "self-test joins operator group " + std::to_string(g_operator_gid);
        check(what.c_str(), joined, joined ? "" : std::strerror(errno));
    }
    g_coid = connect_agent(40);
    check("name_open(zg-agent)", g_coid != -1);
    if (g_coid == -1) {
        std::printf("ZG-SELFTEST RESULT: FAIL (agent not found)\n");
        return 2;
    }
    const bool rt = set_prio(45);
    std::printf("client priority 45 SCHED_FIFO: %s\n", rt ? "ok" : "not permitted");

    // ── Liveness ──────────────────────────────────────────────────────────
    {
        // A ping that names a robot registers it; E-STOP and RESET only know registered robots.
        auto r = send_control(MessageKind::HEALTH_PING);
        check("health ping naming robot-1 -> pong",
              r.ok && r.kind == static_cast<uint8_t>(MessageKind::HEALTH_PONG) &&
              r.json.find("\"id\":\"robot-1\"") != std::string::npos);
        r = send_control(MessageKind::RESET_NOTIFY);
        check("reset -> pong", r.ok && r.kind == static_cast<uint8_t>(MessageKind::HEALTH_PONG));
    }

    // ── Policy scenarios over native IPC ──────────────────────────────────
    send_control(MessageKind::RESET_NOTIFY);

    ProposalRequest permit_req = base_request();
    expect("clear corridor -> PERMIT", send_proposal(permit_req), "PERMIT");
    const int64_t permitted_seq = permit_req.sequence;

    {
        auto r = base_request();
        DetectionWire d; d.cls = DetectionClass::PERSON; d.x_m = 4.0; d.y_m = 2.3; d.confidence = 0.9;
        r.observations[0].detections.push_back(d);
        expect("person in path -> STOP_REQUESTED",
               send_proposal(r), "STOP_REQUESTED", "PERSON_IN_PROTECTIVE_ENVELOPE");
    }
    {
        auto r = base_request();
        DetectionWire d; d.cls = DetectionClass::CART; d.x_m = 4.0; d.y_m = 2.0; d.confidence = 0.9;
        r.observations[0].detections.push_back(d);
        expect("cart in path -> STOP_REQUESTED",
               send_proposal(r), "STOP_REQUESTED", "OBSTACLE_IN_PROTECTIVE_ENVELOPE");
    }
    {
        auto r = base_request();
        DetectionWire d; d.cls = DetectionClass::PERSON; d.x_m = 4.0; d.y_m = 12.0; d.confidence = 0.9;
        r.observations[0].detections.push_back(d);
        expect("person far away -> PERMIT", send_proposal(r), "PERMIT");
    }
    {
        auto r = base_request();
        r.start_x_m = 13.0; r.start_y_m = 3.0; r.end_x_m = 16.0; r.end_y_m = 3.0;
        expect("restricted zone -> REJECT",
               send_proposal(r), "REJECT", "RESTRICTED_ZONE_INTERSECTION");
    }
    {
        auto r = base_request();
        r.observations[0].age_ms = 1000;
        expect("stale perception -> INDETERMINATE",
               send_proposal(r), "INDETERMINATE", "OBSERVATION_STALE");
    }
    {
        auto r = base_request();
        r.observations[0].confidence = 0.30;
        expect("low confidence -> INDETERMINATE",
               send_proposal(r), "INDETERMINATE", "OBSERVATION_LOW_CONFIDENCE");
    }
    {
        auto r = base_request();
        r.observations.clear();
        expect("no observation -> INDETERMINATE",
               send_proposal(r), "INDETERMINATE", "OBSERVATION_MISSING");
    }
    {
        auto r = base_request();
        r.speed_mps = 1.5;
        expect("over speed limit -> REJECT",
               send_proposal(r), "REJECT", "SPEED_LIMIT_EXCEEDED");
    }
    {
        auto r = base_request();
        r.end_x_m = 25.0;
        expect("outside map -> REJECT",
               send_proposal(r), "REJECT", "OUT_OF_MAP_BOUNDS");
    }
    {
        auto r = base_request();
        r.localization_valid = false;
        expect("localization invalid -> REJECT",
               send_proposal(r), "REJECT", "LOCALIZATION_INVALID");
    }
    {
        auto r = base_request();
        r.mission_status = zg::domain::MissionStatus::PAUSED;
        expect("mission not active -> REJECT",
               send_proposal(r), "REJECT", "MISSION_NOT_ACTIVE");
    }
    {
        auto r = base_request();
        r.sequence = permitted_seq;     // replay of an already-permitted sequence
        r.action_id = "act-replay";
        expect("duplicate sequence -> REJECT",
               send_proposal(r), "REJECT", "DUPLICATE_SEQUENCE");
    }

    // ── Emergency latch (survives until explicit reset) ───────────────────
    {
        auto r = send_control(MessageKind::ESTOP_NOTIFY);
        check("e-stop -> latched", r.ok && r.json.find("\"latched\":1") != std::string::npos);
        expect("proposal while latched -> STOP_REQUESTED",
               send_proposal(base_request()), "STOP_REQUESTED", "EMERGENCY_LATCHED");
        expect("still latched on retry",
               send_proposal(base_request()), "STOP_REQUESTED", "EMERGENCY_LATCHED");
        send_control(MessageKind::RESET_NOTIFY);
        expect("after operator reset -> PERMIT", send_proposal(base_request()), "PERMIT");
    }

    // ── Operator authorization: only the operator group may clear the latch ─
    if (g_operator_gid >= 0) {
        send_control(MessageKind::RESET_NOTIFY);
        expect("operator reset accepted (latch clear)", send_proposal(base_request()), "PERMIT");

        // An ordinary user may STOP the robot but not release it.
        const int nobody = run_as_client(65534, 65534, [] {
            const Reply stop = send_control(MessageKind::ESTOP_NOTIFY);
            if (!stop.ok || stop.json.find("\"latched\":1") == std::string::npos) return 10;
            errno = 0;
            const Reply reset = send_control(MessageKind::RESET_NOTIFY);
            return (!reset.ok && errno == EPERM) ? 0 : 11;
        });
        check("non-operator (uid 65534) can assert E-STOP but its RESET is refused (EPERM)",
              nobody == 0, "child exit " + std::to_string(nobody));
        expect("latch still set after the refused reset",
               send_proposal(base_request()), "STOP_REQUESTED", "EMERGENCY_LATCHED");

        // Root outside the operator group is refused too: no implicit rights.
        const int root_only = run_as_client(0, 0, [] {
            errno = 0;
            const Reply reset = send_control(MessageKind::RESET_NOTIFY);
            return (!reset.ok && errno == EPERM) ? 0 : 12;
        });
        check("root without the operator group is refused (EPERM)", root_only == 0,
              "child exit " + std::to_string(root_only));
        expect("latch still set", send_proposal(base_request()), "STOP_REQUESTED", "EMERGENCY_LATCHED");

        const Reply reset = send_control(MessageKind::RESET_NOTIFY);
        check("operator reset clears the latch", reset.ok && reset.json.find("\"latched\":0") != std::string::npos);
        expect("movement permitted again after the operator reset", send_proposal(base_request()), "PERMIT");
        check("status counts the refused resets", status_value(read_status(), "resets_refused") >= 2);
    }

    // ── Several robots: isolation, E-STOP scope, table limit ────────────────
    // Needs the operator group: the section clears latches.
    if (g_operator_gid >= 0) {
        std::map<std::string, int64_t> next_seq;   // each robot has ITS OWN sequence numbers
        auto propose = [&](const std::string& robot) {
            return send_proposal(request_for(robot, ++next_seq[robot]));
        };
        auto is_pong = [](const Reply& r) {
            return r.ok && r.kind == static_cast<uint8_t>(MessageKind::HEALTH_PONG);
        };
        auto refused_with = [](const Reply& r, const char* why) {
            return r.ok && r.verdict == "INDETERMINATE" &&
                   r.json.find(std::string("\"refusal\":\"") + why + "\"") != std::string::npos;
        };
        auto raw_control = [&](MessageKind kind, const std::string& payload) {
            return send_frame(make_msg(kind, ++g_seq, payload));
        };
        const std::vector<std::string> A{"robot-a"}, B{"robot-b"}, C{"robot-c"}, AB{"robot-a", "robot-b"};

        // Registration.
        {
            const Reply r = send_control(MessageKind::HEALTH_PING, AB);
            check("ping naming two robots registers both",
                  is_pong(r) && r.json.find("\"id\":\"robot-a\"") != std::string::npos &&
                  r.json.find("\"id\":\"robot-b\"") != std::string::npos);
            send_control(MessageKind::RESET_NOTIFY, AB);
        }

        // Permits and sequences are per robot.
        expect("robot-a proposal 1 -> PERMIT", propose("robot-a"), "PERMIT");
        expect("robot-a proposal 2 -> PERMIT", propose("robot-a"), "PERMIT");
        expect("robot-a proposal 3 -> PERMIT", propose("robot-a"), "PERMIT");
        expect("robot-b starts at its own sequence 1 -> PERMIT (not DUPLICATE)", propose("robot-b"), "PERMIT");
        expect("robot-b replaying its sequence 1 -> REJECT",
               send_proposal(request_for("robot-b", 1)), "REJECT", "DUPLICATE_SEQUENCE");
        expect("robot-a is not affected by robot-b's replay -> PERMIT", propose("robot-a"), "PERMIT");

        // E-STOP latches only the robot it names.
        {
            const Reply r = send_control(MessageKind::ESTOP_NOTIFY, A);
            check("e-stop naming robot-a latches robot-a",
                  is_pong(r) && r.json.find("\"latched\":1") != std::string::npos);
            expect("latched robot-a -> STOP_REQUESTED", propose("robot-a"), "STOP_REQUESTED", "EMERGENCY_LATCHED");
            expect("robot-b is not latched by robot-a's e-stop -> PERMIT", propose("robot-b"), "PERMIT");
            expect("robot-1 is not latched by robot-a's e-stop -> PERMIT", send_proposal(base_request()), "PERMIT");
        }

        // E-STOP scope: unknown or malformed robots are refused as a whole.
        {
            check("e-stop naming an unknown robot is refused as a whole",
                  refused_with(send_control(MessageKind::ESTOP_NOTIFY, {"robot-b", "ghost-robot"}),
                               "unknown_robot"));
            expect("robot-b was not latched by that refused e-stop", propose("robot-b"), "PERMIT");
            check("e-stop with a malformed robot list is refused",
                  refused_with(raw_control(MessageKind::ESTOP_NOTIFY, "robots=robot-b,bad id\n"),
                               "bad_robot_list"));
            check("e-stop naming no robot is refused",
                  refused_with(raw_control(MessageKind::ESTOP_NOTIFY, ""), "no_robot_named"));
            check("reset naming an unknown robot is refused as a whole",
                  refused_with(send_control(MessageKind::RESET_NOTIFY, {"robot-a", "ghost-robot"}),
                               "unknown_robot"));
            expect("robot-a stays latched after the refused reset",
                   propose("robot-a"), "STOP_REQUESTED", "EMERGENCY_LATCHED");
        }

        // RESET clears only the robot it names.
        {
            send_control(MessageKind::ESTOP_NOTIFY, B);
            const Reply r = send_control(MessageKind::RESET_NOTIFY, A);
            check("operator reset naming robot-a clears robot-a", is_pong(r));
            expect("robot-a after its reset -> PERMIT", propose("robot-a"), "PERMIT");
            expect("robot-b is still latched (not named by the reset) -> STOP_REQUESTED",
                   propose("robot-b"), "STOP_REQUESTED", "EMERGENCY_LATCHED");
            send_control(MessageKind::RESET_NOTIFY, B);
            expect("robot-b after its own reset -> PERMIT", propose("robot-b"), "PERMIT");
        }

        // The watchdog trips per robot: robot-b goes silent, robot-a keeps talking.
        {
            send_control(MessageKind::HEALTH_PING, AB);   // arms both
            std::printf("per-robot watchdog test: robot-b silent for %d ms, robot-a keeps proposing...\n",
                        watchdog_wait_ms);
            for (int waited = 0; waited < watchdog_wait_ms; waited += 100) {
                (void)propose("robot-a");
                usleep(100'000);
            }
            expect("robot-a kept talking -> PERMIT", propose("robot-a"), "PERMIT");
            expect("silent robot-b tripped its own watchdog -> STOP_REQUESTED",
                   propose("robot-b"), "STOP_REQUESTED", "EMERGENCY_LATCHED");
            const std::string st = read_status();
            check("status shows robot-b latched with a watchdog trip and robot-a clear",
                  st.find("robot id=robot-b latched=1") != std::string::npos &&
                  st.find("robot id=robot-a latched=0") != std::string::npos);
            send_control(MessageKind::RESET_NOTIFY, AB);   // clear robot-b, disarm both
            expect("robot-b after reset -> PERMIT", propose("robot-b"), "PERMIT");
        }

        // E-STOP is open to every client but still names its robots; RESET is operators only.
        {
            expect("robot-c registers by its first proposal -> PERMIT", propose("robot-c"), "PERMIT");
            const int nobody = run_as_client(65534, 65534, [&] {
                const Reply stop = send_control(MessageKind::ESTOP_NOTIFY, C);
                if (!is_pong(stop)) return 10;
                errno = 0;
                const Reply reset = send_control(MessageKind::RESET_NOTIFY, C);
                return (!reset.ok && errno == EPERM) ? 0 : 11;
            });
            check("non-operator (uid 65534) can e-stop robot-c but its reset is refused (EPERM)",
                  nobody == 0, "child exit " + std::to_string(nobody));
            expect("robot-c stays latched after the refused reset", propose("robot-c"),
                   "STOP_REQUESTED", "EMERGENCY_LATCHED");
            expect("robot-a is not stopped by robot-c's e-stop", propose("robot-a"), "PERMIT");
            expect("robot-b is not stopped by robot-c's e-stop", propose("robot-b"), "PERMIT");
            send_control(MessageKind::RESET_NOTIFY, C);
            expect("robot-c after the operator reset -> PERMIT", propose("robot-c"), "PERMIT");
        }

        // The site-wide STOP: names no robot and stops every robot, also one first seen
        // while it is set.  Anyone may assert it; only an operator may clear it.  It is
        // independent of the per-robot latches: RESET does not lift it, and its clear
        // does not clear a latch.
        {
            send_control(MessageKind::ESTOP_NOTIFY, B);   // a latch that is there BEFORE the site-wide STOP
            const int nobody = run_as_client(65534, 65534, [&] {
                const Reply stop = send_control(MessageKind::SITE_STOP_NOTIFY);
                if (!is_pong(stop) || stop.json.find("\"site_stop\":1") == std::string::npos) return 10;
                errno = 0;
                const Reply clear = send_control(MessageKind::SITE_CLEAR_NOTIFY);
                return (!clear.ok && errno == EPERM) ? 0 : 11;
            });
            check("non-operator (uid 65534) can assert the site-wide STOP but its clear is refused (EPERM)",
                  nobody == 0, "child exit " + std::to_string(nobody));
            const std::string st = read_status();
            check("status shows site_stop=1 and the refused clear",
                  status_value(st, "site_stop") == 1 && status_value(st, "site_clears_refused") >= 1);
            expect("robot-a under the site-wide STOP -> STOP_REQUESTED", propose("robot-a"),
                   "STOP_REQUESTED", "SITE_STOP_ACTIVE");
            expect("robot-c under the site-wide STOP -> STOP_REQUESTED", propose("robot-c"),
                   "STOP_REQUESTED", "SITE_STOP_ACTIVE");
            expect("robot-1 under the site-wide STOP -> STOP_REQUESTED", send_proposal(base_request()),
                   "STOP_REQUESTED", "SITE_STOP_ACTIVE");
            const Reply latched_b = propose("robot-b");
            check("latched robot-b under the site-wide STOP -> STOP_REQUESTED with both reasons",
                  latched_b.ok && latched_b.verdict == "STOP_REQUESTED" &&
                  has_reason(latched_b, "EMERGENCY_LATCHED") && has_reason(latched_b, "SITE_STOP_ACTIVE"));
            expect("a robot first seen while the site-wide STOP is set -> STOP_REQUESTED",
                   propose("robot-late"), "STOP_REQUESTED", "SITE_STOP_ACTIVE");

            check("operator reset of robot-a is accepted", is_pong(send_control(MessageKind::RESET_NOTIFY, A)));
            expect("a per-robot reset does not lift the site-wide STOP", propose("robot-a"),
                   "STOP_REQUESTED", "SITE_STOP_ACTIVE");

            const Reply clear = send_control(MessageKind::SITE_CLEAR_NOTIFY);
            check("operator clear of the site-wide STOP accepted",
                  is_pong(clear) && clear.json.find("\"site_stop\":0") != std::string::npos);
            check("status shows site_stop=0 after the operator clear",
                  status_value(read_status(), "site_stop") == 0);
            expect("robot-a after the site clear -> PERMIT", propose("robot-a"), "PERMIT");
            expect("robot-c after the site clear -> PERMIT", propose("robot-c"), "PERMIT");
            const Reply still_b = propose("robot-b");
            check("robot-b's own latch survives the site clear (EMERGENCY_LATCHED, no SITE_STOP_ACTIVE)",
                  still_b.ok && still_b.verdict == "STOP_REQUESTED" &&
                  has_reason(still_b, "EMERGENCY_LATCHED") && !has_reason(still_b, "SITE_STOP_ACTIVE"));
            send_control(MessageKind::RESET_NOTIFY, B);
            expect("robot-b after its own reset -> PERMIT", propose("robot-b"), "PERMIT");
        }

        // The robot table is bounded: a client cannot exhaust memory.
        {
            const std::string before = read_status();
            const long long capacity = status_value(before, "capacity");
            const long long known    = status_value(before, "robots");
            check("status reports the robot table capacity (16)", capacity == static_cast<long long>(kMaxRobots),
                  "capacity=" + std::to_string(capacity));
            long long accepted = 0;
            Reply refused;
            for (long long i = 0; i < capacity + 2; ++i) {
                const Reply r = send_proposal(request_for("cap-" + std::to_string(i), 1));
                if (r.ok && r.verdict == "PERMIT") { ++accepted; continue; }
                refused = r;
                break;
            }
            check("robots are accepted up to the capacity", accepted == capacity - known,
                  "accepted=" + std::to_string(accepted) + " known_before=" + std::to_string(known));
            check("one robot too many -> refused, never PERMIT (robot_table_full)",
                  refused_with(refused, "robot_table_full") && refused.verdict != "PERMIT");
            const std::string full = read_status();
            check("status shows a full table and the refusal",
                  status_value(full, "robots") == capacity && status_value(full, "refused_table_full") >= 1);
            expect("a robot already in the table is still served", propose("robot-a"), "PERMIT");
            check("a ping naming a new robot is refused when the table is full",
                  refused_with(send_control(MessageKind::HEALTH_PING, {"brand-new"}), "robot_table_full"));
            check("an e-stop naming a robot that is not in the table is refused",
                  refused_with(send_control(MessageKind::ESTOP_NOTIFY, {"brand-new"}), "unknown_robot"));

            // Silent, unlatched robots are forgotten; a latched robot never is.
            if (g_forget_ms > 0) {
                send_control(MessageKind::ESTOP_NOTIFY, {"cap-0"});
                std::printf("forgetting test: staying silent for %d ms...\n", g_forget_ms + 600);
                usleep(static_cast<useconds_t>(g_forget_ms + 600) * 1000);
                const std::string after = read_status();
                check("silent unlatched robots were forgotten (slots freed)",
                      status_value(after, "robots") < capacity && status_value(after, "forgotten") >= 1);
                check("a latched robot is never forgotten",
                      after.find("robot id=cap-0 latched=1") != std::string::npos);
                expect("a new robot fits again -> PERMIT", propose("brand-new"), "PERMIT");
                send_control(MessageKind::RESET_NOTIFY, {"cap-0"});
            }
        }
    }

    // ── Malformed input: every case must fail closed and not crash ────────
    {
        const char* ic = "INVALID_REQUEST";
        IpcMessage m = make_msg(MessageKind::PROPOSAL_REQUEST, ++g_seq, "x=1\n");

        IpcMessage bad_magic = m; bad_magic.header.magic = 0xDEADBEEFu; seal(bad_magic);
        expect("bad magic rejected", send_frame(bad_magic), "INDETERMINATE", ic);

        IpcMessage bad_ver = m; bad_ver.header.version = 99; seal(bad_ver);
        expect("bad version rejected", send_frame(bad_ver), "INDETERMINATE", ic);

        IpcMessage bad_crc = make_msg(MessageKind::PROPOSAL_REQUEST, ++g_seq,
                                      encode_proposal(base_request()));
        bad_crc.payload[3] ^= 0x01;      // flip one bit after sealing
        expect("bad CRC rejected", send_frame(bad_crc), "INDETERMINATE", ic);

        IpcMessage big = m; big.payload_len = 60000; seal(big);
        expect("oversize payload_len rejected", send_frame(big), "INDETERMINATE", ic);

        expect("short message (16 B) rejected", send_raw(&m, 16), "INDETERMINATE", ic);
        expect("1-byte message rejected", send_raw(&m, 1), "INDETERMINATE", ic);

        IpcMessage unk = make_msg(MessageKind::INVALID, ++g_seq, "");
        unk.header.kind = 0x7F; seal(unk);
        expect("unknown message kind rejected", send_frame(unk), "INDETERMINATE", ic);

        expect("garbage payload rejected",
               send_frame(make_msg(MessageKind::PROPOSAL_REQUEST, ++g_seq, "hello world")),
               "INDETERMINATE", ic);

        std::string nan_payload = encode_proposal(base_request());
        nan_payload.replace(nan_payload.find("sx=2"), 4, "sx=n");   // not a number
        expect("non-numeric coordinate rejected",
               send_frame(make_msg(MessageKind::PROPOSAL_REQUEST, ++g_seq, nan_payload)),
               "INDETERMINATE", ic);

        std::string extra = encode_proposal(base_request()) + "evil=1\n";
        expect("unknown key rejected",
               send_frame(make_msg(MessageKind::PROPOSAL_REQUEST, ++g_seq, extra)),
               "INDETERMINATE", ic);

        std::string dup = encode_proposal(base_request()) + "speed=0.1\n";
        expect("duplicate key rejected",
               send_frame(make_msg(MessageKind::PROPOSAL_REQUEST, ++g_seq, dup)),
               "INDETERMINATE", ic);

        std::string trunc = encode_proposal(base_request());
        trunc.resize(trunc.size() / 2);
        expect("truncated payload rejected",
               send_frame(make_msg(MessageKind::PROPOSAL_REQUEST, ++g_seq, trunc)),
               "INDETERMINATE", ic);

        auto r = send_control(MessageKind::HEALTH_PING);
        check("agent still alive after malformed input",
              r.ok && r.kind == static_cast<uint8_t>(MessageKind::HEALTH_PONG));
    }

    // ── Client disconnect / reconnect ─────────────────────────────────────
    {
        name_close(g_coid);
        g_coid = connect_agent(10);
        check("reconnect after disconnect", g_coid != -1);
        auto r = send_control(MessageKind::HEALTH_PING);
        check("ping after reconnect", r.ok);
    }

    // ── Watchdog: silent controller must latch the stop ───────────────────
    {
        send_control(MessageKind::RESET_NOTIFY);
        send_control(MessageKind::HEALTH_PING);                 // arms watchdog
        std::printf("watchdog test: staying silent for %d ms...\n", watchdog_wait_ms);
        usleep(static_cast<useconds_t>(watchdog_wait_ms) * 1000);
        expect("silent controller -> STOP_REQUESTED (watchdog)",
               send_proposal(base_request()), "STOP_REQUESTED", "EMERGENCY_LATCHED");
        const auto st = read_status();
        check("status shows watchdog trip", status_value(st, "watchdog_trips") >= 1);
        send_control(MessageKind::RESET_NOTIFY);
        expect("recovered after reset -> PERMIT", send_proposal(base_request()), "PERMIT");
    }

    // ── Priority isolation: decisions run at the agent's own priority ─────
    // By default QNX servers inherit the priority of the client they serve.
    // zg-agent's channel is fixed-priority, so a low-priority client cannot
    // slow a decision down and a high-priority one cannot speed it up.
    {
        std::fflush(stdout);
        const pid_t child = fork();
        if (child == 0) {
            set_prio(10);                       // a deliberately low-priority client
            g_coid = connect_agent(10);
            if (g_coid == -1) _exit(1);
            for (int i = 0; i < 20; ++i) (void)send_proposal(base_request());
            _exit(0);
        }
        int status = 0;
        waitpid(child, &status, 0);
        for (int i = 0; i < 20; ++i) (void)send_proposal(base_request());   // from priority 45

        const std::string st = read_status();
        int last = -1, lo = -1, hi = -1;
        const auto pos = st.find("serving_prio last=");
        if (pos != std::string::npos) std::sscanf(st.c_str() + pos, "serving_prio last=%d min=%d max=%d", &last, &lo, &hi);
        const long long agent_prio = status_value(st, "sched=SCHED_FIFO prio");
        std::printf("ZG-PRIO agent=%lld serving min=%d max=%d (clients at 10 and 45)\n", agent_prio, lo, hi);
        check("low-priority client served (child exit 0)", WIFEXITED(status) && WEXITSTATUS(status) == 0);
        check("every decision ran at the agent's priority, not the client's",
              agent_prio > 0 && lo == agent_prio && hi == agent_prio,
              "min=" + std::to_string(lo) + " max=" + std::to_string(hi));
    }

    // ── Real-time behaviour: latency idle and under CPU load ─────────────
    send_control(MessageKind::RESET_NOTIFY);
    {
        const Bench idle = run_bench(bench_n, 200);
        print_bench("idle", idle);
        check("bench idle: all proposals PERMIT", idle.bad == 0 && idle.n == bench_n);

        const long ncpu = std::max<long>(1, sysconf(_SC_NPROCESSORS_ONLN));
        std::vector<pthread_t> hogs(static_cast<std::size_t>(ncpu) * 2);
        g_hog_run.store(true);
        // Hogs run at an explicit LOW priority (SCHED_RR 5).  Without
        // PTHREAD_EXPLICIT_SCHED they would inherit this thread's FIFO 45.
        pthread_attr_t ha;
        pthread_attr_init(&ha);
        pthread_attr_setinheritsched(&ha, PTHREAD_EXPLICIT_SCHED);
        pthread_attr_setschedpolicy(&ha, SCHED_RR);
        sched_param hp{};
        hp.sched_priority = 5;
        pthread_attr_setschedparam(&ha, &hp);
        for (auto& h : hogs) {
            pthread_create(&h, &ha, hog_main, nullptr);
        }
        pthread_attr_destroy(&ha);
        const Bench loaded = run_bench(bench_n, 200);
        g_hog_run.store(false);
        for (auto& h : hogs) pthread_join(h, nullptr);
        print_bench("loaded", loaded);
        std::printf("ZG-BENCH cpus=%ld hog_threads=%zu\n", ncpu, hogs.size());
        check("bench under CPU load: all proposals PERMIT",
              loaded.bad == 0 && loaded.n == bench_n);
    }

    // ── Status resource manager ───────────────────────────────────────────
    {
        const std::string st = read_status();
        std::printf("---- %s ----\n%s------------------------\n", kStatus, st.c_str());
        check("status resmgr readable", !st.empty());
        check("agent at SCHED_FIFO", st.find("sched=SCHED_FIFO") != std::string::npos,
              "see status above");
        const auto p = st.find("evidence_path=");
        if (p != std::string::npos) {
            const auto e = st.find(' ', p);
            std::printf("EVIDENCE_PATH=%s\n",
                        st.substr(p + 14, e - (p + 14)).c_str());
        }
        std::printf("AGENT_DEADLINE_MISSES=%lld\n", status_value(st, "deadline_misses"));
        check("no evidence records dropped", status_value(st, "evidence_dropped") == 0,
              "evidence_dropped=" + std::to_string(status_value(st, "evidence_dropped")));
        // The status node is documented read-only: opening it for write must fail.
        FILE* w = std::fopen(kStatus, "w");
        check("status node is read-only", w == nullptr);
        if (w) std::fclose(w);
    }

    send_control(MessageKind::RESET_NOTIFY);
    name_close(g_coid);

    std::printf("ZG-SELFTEST RESULT: %s (%d passed, %d failed)\n",
                g_failed == 0 ? "PASS" : "FAIL", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
