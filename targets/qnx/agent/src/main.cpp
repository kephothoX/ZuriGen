// ---------------------------------------------------------------------------
// targets/qnx/agent/src/main.cpp
//
// ZuriGen MedAssist -- QNX 8.0 native supervisory agent (zg-agent).
//
// SIMULATION ONLY.  The agent authorizes or refuses *proposed* movements.
// It never drives hardware.
//
// QNX features used, and why:
//   name_attach / name_open   service discovery at /dev/name/local/zg-agent
//   MsgReceive / MsgReply     synchronous native message passing
//   pulses + POSIX timer      watchdog tick delivered into the same channel,
//                             so there is one wait point and no signal handler
//   SCHED_FIFO priorities     IPC thread (prio 50) > status resmgr (10) >
//                             evidence logger (8): disk I/O can never delay a
//                             decision
//   resource manager          read-only /dev/zg/status (try: cat /dev/zg/status)
//   slog2                     lifecycle and watchdog logs (sloginfo)
//
// Several robots.  The agent keeps ONE record per robot ID (latch, watchdog
// clock, permit sequence, counters) in a bounded table of kMaxRobots slots:
// zg/transport/robot_supervisor.hpp, the portable logic that the host tests
// run too.  A robot is registered by its first valid proposal or by a
// HEALTH_PING that names it.
//
// Stop scope: E-STOP names robots ("robots=a,b") and latches only those.
// RESET (operators only) clears only the robots it names.  The watchdog trips
// per robot.  The site-wide STOP (SITE_STOP_NOTIFY, any client) stops every
// robot at once, also one first seen later; SITE_CLEAR_NOTIFY lifts it and is
// for operators only.  The two controls are independent: RESET never lifts the
// site-wide STOP, and CLEAR never clears a per-robot latch.
//
// Fail-closed behaviours:
//   * malformed / short / bad-CRC frame        -> INDETERMINATE + INVALID_REQUEST
//   * malformed robot ID or robot list         -> refused, nothing changed
//   * E-STOP / RESET for an unknown robot      -> refused, nothing changed
//   * robot table full                         -> proposal INDETERMINATE (never PERMIT)
//   * a robot silent > watchdog window         -> that robot is latched (until RESET)
//   * decision slower than the deadline        -> counted, visible in status
//   * RESET / SITE CLEAR from a non-operator   -> refused (EPERM), nothing cleared
//
// Operators: clients in the group given by --operator-gid, identified by the
// kernel (ConnectClientInfo).  Without --operator-gid every RESET and SITE CLEAR is refused.
// E-STOP and the site-wide STOP stay open to every client: stopping is always the safe direction.
// ---------------------------------------------------------------------------

#ifndef ZG_QNX_TARGET
#error "zg-agent is a QNX-only target; configure with ZURIGENMEDASSIST_QNX_TARGET=ON"
#endif

// Resource-manager callbacks below take typed OCB / handle pointers.
#define RESMGR_OCB_T    struct _iofunc_ocb
#define RESMGR_HANDLE_T struct _iofunc_attr

#include <sys/neutrino.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/iomsg.h>
#include <sys/resmgr.h>
#include <sys/siginfo.h>
#include <sys/slog2.h>
#include <sys/stat.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#include "zg/domain/enums.hpp"
#include "zg/evidence/event.hpp"
#include "zg/evidence/sha256.hpp"
#include "zg/evidence/writer.hpp"
#include "zg/policy/demo_policy.hpp"
#include "zg/policy/evaluator.hpp"
#include "zg/transport/context_builder.hpp"
#include "zg/transport/message.hpp"
#include "zg/transport/operator_auth.hpp"
#include "zg/transport/proposal_codec.hpp"
#include "zg/transport/robot_supervisor.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace zg::transport;

constexpr const char* kServiceName   = "zg-agent";
constexpr const char* kStatusPath    = "/dev/zg/status";
constexpr const char* kVersion       = "1.3.0";

// Priorities (QNX default for a normal process is 10).
constexpr int kPrioIpc     = 50;
constexpr int kPrioStatus  = 10;
constexpr int kPrioLogger  = 8;

constexpr int kPulseWatchdog = _PULSE_CODE_MINAVAIL + 1;

// Tunables (overridable on the command line).
struct Config {
    std::string evidence_dir{"/tmp"};
    int64_t     watchdog_ms{500};
    int64_t     forget_after_ms{kDefaultForgetAfterMs};   ///< silent, unlatched robots are forgotten
    int64_t     deadline_us{5000};
    int         rt_priority{kPrioIpc};
    int64_t     operator_gid{-1};   ///< -1 = none configured: every RESET is refused
} g_cfg;

constexpr int64_t kWatchdogTickMs = 100;

// ---------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------
int64_t mono_ns() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1'000'000'000LL + ts.tv_nsec;
}

// ---------------------------------------------------------------------------
// Lock-free statistics shared between the IPC thread (writer) and the status
// resource manager (reader).  No mutex: the IPC thread must never block.
// ---------------------------------------------------------------------------
constexpr std::size_t kLatSamples = 4096;

struct Stats {
    std::atomic<uint64_t> requests{0}, permits{0}, rejects{0}, stops{0},
                          indeterminate{0}, malformed{0}, pings{0},
                          deadline_misses{0}, watchdog_trips{0},
                          disconnects{0}, ev_dropped{0}, ev_written{0},
                          resets_allowed{0}, resets_refused{0}, site_clears_refused{0};
    std::atomic<int64_t>  max_ns{0};
    std::atomic<uint64_t> lat_count{0};
    std::array<std::atomic<uint32_t>, kLatSamples> lat_ns{};   // saturated at ~4.29 s
    std::atomic<int>      sched_policy{-1};
    std::atomic<int>      sched_prio{-1};
    // Priority the decision thread ACTUALLY ran at while serving requests
    // (QNX sched_curpriority).  Shows whether client priority is inherited.
    std::atomic<int>      serving_prio_last{-1};
    std::atomic<int>      serving_prio_min{1000};
    std::atomic<int>      serving_prio_max{-1};
    std::atomic<int64_t>  start_ns{0};
} g_stats;

std::string g_evidence_path;

// The per-robot table.  Created before the helper threads start; the IPC
// thread is its only writer, the status thread only reads atomics.
const RobotSupervisor* g_robots = nullptr;

void record_latency(int64_t ns) {
    if (ns < 0) ns = 0;
    const uint64_t i = g_stats.lat_count.fetch_add(1, std::memory_order_relaxed);
    g_stats.lat_ns[i % kLatSamples].store(
        ns > 0xFFFFFFFFLL ? 0xFFFFFFFFu : static_cast<uint32_t>(ns),
        std::memory_order_relaxed);
    int64_t cur = g_stats.max_ns.load(std::memory_order_relaxed);
    while (ns > cur &&
           !g_stats.max_ns.compare_exchange_weak(cur, ns, std::memory_order_relaxed)) {}
    if (ns > g_cfg.deadline_us * 1000) {
        g_stats.deadline_misses.fetch_add(1, std::memory_order_relaxed);
    }
}

// ---------------------------------------------------------------------------
// SPSC evidence queue: IPC thread produces, low-priority logger consumes.
// ---------------------------------------------------------------------------
struct EvRec {
    zg::evidence::EventKind kind{};
    int64_t   ts_ns{0};
    int64_t   seq{0};
    int64_t   eval_ns{0};
    bool      has_verdict{false};
    zg::domain::Verdict verdict{};
    uint8_t   n_reasons{0};
    zg::domain::ReasonCode reasons[4]{};
    char      action_id[48]{};
    char      note[64]{};
};

// 8192 x ~170 B = ~1.4 MB.  Holds >20 ms of decisions at the measured peak
// rate (~25k/s) with ample margin; overflow is still counted
// (never blocks the IPC thread) and surfaced in /dev/zg/status.
constexpr std::size_t kQueueCap = 8192;   // power of two
std::array<EvRec, kQueueCap> g_queue;
std::atomic<uint32_t> g_head{0};   // next write slot (producer)
std::atomic<uint32_t> g_tail{0};   // next read slot  (consumer)

void ev_push(const EvRec& r) {
    const uint32_t h = g_head.load(std::memory_order_relaxed);
    const uint32_t t = g_tail.load(std::memory_order_acquire);
    if (h - t >= kQueueCap) {
        g_stats.ev_dropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    g_queue[h % kQueueCap] = r;
    g_head.store(h + 1, std::memory_order_release);
}

void set_cstr(char* dst, std::size_t cap, const std::string& s) {
    std::snprintf(dst, cap, "%s", s.c_str());
}

EvRec make_rec(zg::evidence::EventKind k, int64_t ts, const char* note) {
    EvRec r;
    r.kind = k;
    r.ts_ns = ts;
    std::snprintf(r.note, sizeof(r.note), "%s", note);
    return r;
}

// ---------------------------------------------------------------------------
// slog2
// ---------------------------------------------------------------------------
slog2_buffer_t g_slog = nullptr;

void slog_init() {
    slog2_buffer_set_config_t cfg{};
    cfg.num_buffers      = 1;
    cfg.buffer_set_name  = kServiceName;
    cfg.verbosity_level  = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "main";
    cfg.buffer_config[0].num_pages   = 8;
    slog2_buffer_t handles[SLOG2_MAX_BUFFERS]{};
    if (slog2_register(&cfg, handles, 0) == 0) {
        g_slog = handles[0];
    }
}

#define ZG_SLOG(sev, ...)                                                    \
    do {                                                                     \
        if (g_slog) slog2f(g_slog, 0, (sev), __VA_ARGS__);                   \
        std::fprintf(stderr, "[zg-agent] " __VA_ARGS__);                     \
        std::fputc('\n', stderr);                                            \
    } while (0)

// ---------------------------------------------------------------------------
// Evidence logger thread (lowest priority; owns all disk I/O)
// ---------------------------------------------------------------------------
std::atomic<bool> g_logger_run{true};

std::string iso_now() {
    std::time_t t = std::time(nullptr);
    std::tm tmv{};
    gmtime_r(&t, &tmv);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tmv);
    return buf;
}

void* logger_main(void*) {
    zg::evidence::EvidenceWriter writer(g_evidence_path);
    const auto policy = zg::policy::make_demo_policy();
    uint64_t counter = 0;

    auto drain = [&]() {
        for (;;) {
            const uint32_t t = g_tail.load(std::memory_order_relaxed);
            const uint32_t h = g_head.load(std::memory_order_acquire);
            if (t == h) return;
            const EvRec r = g_queue[t % kQueueCap];
            g_tail.store(t + 1, std::memory_order_release);

            zg::evidence::EvidenceEvent ev;
            ev.schema_version         = "1.0";
            ev.event_id               = "ev-agent-" + std::to_string(++counter);
            ev.kind                   = r.kind;
            ev.monotonic_timestamp_ns = r.ts_ns;
            ev.wall_clock_iso         = iso_now();
            ev.component_id           = "zg-agent";
            ev.component_version      = kVersion;
            ev.policy_version         = policy.policy_version;
            ev.policy_hash            = policy.policy_hash;
            if (r.action_id[0] != '\0') ev.action_id = std::string(r.action_id);
            if (r.has_verdict) {
                ev.verdict = r.verdict;
                for (uint8_t i = 0; i < r.n_reasons; ++i) {
                    ev.reason_codes.push_back(r.reasons[i]);
                }
            }
            ev.payload_json = "{\"seq\":" + std::to_string(r.seq) +
                              ",\"eval_ns\":" + std::to_string(r.eval_ns) +
                              ",\"note\":\"" + std::string(r.note) + "\"}";
            ev.payload_hash = zg::evidence::sha256_hex(ev.payload_json);
            if (writer.append(std::move(ev))) {
                g_stats.ev_written.fetch_add(1, std::memory_order_relaxed);
            }
        }
    };

    while (g_logger_run.load(std::memory_order_acquire)) {
        drain();
        // 20 ms batches: fewer, larger disk writes.  (5 ms was measured to
        // raise IPC p99 ~10x under QEMU because each small write traps into
        // the emulated IDE controller.)
        timespec ts{0, 20'000'000};
        nanosleep(&ts, nullptr);
    }
    drain();
    writer.close();
    return nullptr;
}

// ---------------------------------------------------------------------------
// Status resource manager: /dev/zg/status (read-only)
// ---------------------------------------------------------------------------
std::string render_status() {
    // Percentiles over the sample ring.
    const uint64_t total = g_stats.lat_count.load(std::memory_order_relaxed);
    const std::size_t n  = static_cast<std::size_t>(std::min<uint64_t>(total, kLatSamples));
    std::vector<uint32_t> v(n);
    for (std::size_t i = 0; i < n; ++i) {
        v[i] = g_stats.lat_ns[i].load(std::memory_order_relaxed);
    }
    auto pct = [&](double p) -> uint32_t {
        if (v.empty()) return 0;
        const std::size_t k = std::min(v.size() - 1,
            static_cast<std::size_t>(p * static_cast<double>(v.size() - 1) + 0.5));
        std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.end());
        return v[k];
    };
    const uint32_t p50 = pct(0.50);
    const uint32_t p99 = pct(0.99);

    const char* pol = "OTHER";
    switch (g_stats.sched_policy.load()) {
        case SCHED_FIFO: pol = "SCHED_FIFO"; break;
        case SCHED_RR:   pol = "SCHED_RR";   break;
        default: break;
    }
    const int64_t up_ms = (mono_ns() - g_stats.start_ns.load()) / 1'000'000;
    const std::string operator_gid_text =
        g_cfg.operator_gid < 0 ? std::string("none") : std::to_string(g_cfg.operator_gid);

    const RobotSupervisor* rs = g_robots;
    char buf[2048];
    std::snprintf(buf, sizeof(buf),
        "zg-agent version=%s simulation_only=1\n"
        "uptime_ms=%lld\n"
        "sched=%s prio=%d\n"
        "requests=%llu permit=%llu reject=%llu stop=%llu indeterminate=%llu\n"
        "malformed=%llu pings=%llu disconnects=%llu\n"
        "latched=%d watchdog_armed=%d watchdog_ms=%lld watchdog_trips=%llu\n"
        "deadline_us=%lld deadline_misses=%llu\n"
        "operator_gid=%s resets_allowed=%llu resets_refused=%llu\n"
        "site_stop=%d site_stops=%llu site_clears=%llu site_clears_refused=%llu\n"
        "serving_prio last=%d min=%d max=%d\n"
        "latency_ns p50=%u p99=%u max=%lld samples=%zu\n"
        "evidence_path=%s evidence_written=%llu evidence_dropped=%llu\n",
        kVersion, static_cast<long long>(up_ms), pol, g_stats.sched_prio.load(),
        (unsigned long long)g_stats.requests.load(),
        (unsigned long long)g_stats.permits.load(),
        (unsigned long long)g_stats.rejects.load(),
        (unsigned long long)g_stats.stops.load(),
        (unsigned long long)g_stats.indeterminate.load(),
        (unsigned long long)g_stats.malformed.load(),
        (unsigned long long)g_stats.pings.load(),
        (unsigned long long)g_stats.disconnects.load(),
        (rs && rs->any_latched()) ? 1 : 0, (rs && rs->any_armed()) ? 1 : 0,
        static_cast<long long>(g_cfg.watchdog_ms),
        (unsigned long long)g_stats.watchdog_trips.load(),
        static_cast<long long>(g_cfg.deadline_us),
        (unsigned long long)g_stats.deadline_misses.load(),
        operator_gid_text.c_str(),
        (unsigned long long)g_stats.resets_allowed.load(),
        (unsigned long long)g_stats.resets_refused.load(),
        (rs && rs->site_stop()) ? 1 : 0,
        (unsigned long long)(rs ? rs->site_stops() : 0),
        (unsigned long long)(rs ? rs->site_clears() : 0),
        (unsigned long long)g_stats.site_clears_refused.load(),
        g_stats.serving_prio_last.load(),
        g_stats.serving_prio_min.load() == 1000 ? -1 : g_stats.serving_prio_min.load(),
        g_stats.serving_prio_max.load(),
        p50, p99, static_cast<long long>(g_stats.max_ns.load()), n,
        g_evidence_path.c_str(),
        (unsigned long long)g_stats.ev_written.load(),
        (unsigned long long)g_stats.ev_dropped.load());
    std::string text = buf;

    // The per-robot table.
    if (rs) {
        char line[512];
        std::snprintf(line, sizeof(line),
            "robots=%zu capacity=%zu forget_after_ms=%lld refused_table_full=%llu "
            "refused_other=%llu forgotten=%llu\n",
            rs->robot_count(), kMaxRobots, static_cast<long long>(g_cfg.forget_after_ms),
            (unsigned long long)rs->refused_table_full(),
            (unsigned long long)rs->refused_other(), (unsigned long long)rs->forgotten());
        text += line;
        const int64_t now = mono_ns();
        for (std::size_t i = 0; i < kMaxRobots; ++i) {
            const RobotSlot& s = rs->slot(i);
            if (!s.used.load()) continue;
            const std::string id = s.id_string();
            if (id.empty()) continue;
            std::snprintf(line, sizeof(line),
                "robot id=%s latched=%d armed=%d last_seq=%lld requests=%llu "
                "permit=%llu reject=%llu stop=%llu indeterminate=%llu watchdog_trips=%llu "
                "idle_ms=%lld\n",
                id.c_str(), s.latched.load(), s.armed.load(),
                static_cast<long long>(s.last_sequence.load()),
                (unsigned long long)s.requests.load(), (unsigned long long)s.permits.load(),
                (unsigned long long)s.rejects.load(), (unsigned long long)s.stops.load(),
                (unsigned long long)s.indeterminate.load(),
                (unsigned long long)s.watchdog_trips.load(),
                static_cast<long long>((now - s.last_rx_ns.load()) / 1'000'000));
            text += line;
        }
    }
    return text;
}

int status_io_read(resmgr_context_t* ctp, io_read_t* msg, iofunc_ocb_t* ocb) {
    int status = iofunc_read_verify(ctp, msg, ocb, nullptr);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;

    const std::string text = render_status();
    const std::size_t off  = static_cast<std::size_t>(ocb->offset);
    std::size_t nbytes = 0;
    if (off < text.size()) {
        nbytes = std::min<std::size_t>(static_cast<std::size_t>(msg->i.nbytes),
                                       text.size() - off);
    }
    if (nbytes > 0) {
        resmgr_msgwrite(ctp, text.data() + off, nbytes, 0);
        ocb->offset += static_cast<off64_t>(nbytes);
    }
    _IO_SET_READ_NBYTES(ctp, static_cast<int>(nbytes));
    if (msg->i.nbytes > 0) ocb->attr->flags |= IOFUNC_ATTR_ATIME;
    return _RESMGR_NPARTS(0);
}

// Enforce read-only even for root (mode bits alone do not stop euid 0).
int status_io_open(resmgr_context_t* ctp, io_open_t* msg,
                   iofunc_attr_t* attr, void* extra) {
    if (msg->connect.ioflag & _IO_FLAG_WR) return EROFS;
    return iofunc_open_default(ctp, msg, attr, extra);
}

void* status_main(void*) {
    dispatch_t* dpp = dispatch_create();
    if (!dpp) { ZG_SLOG(SLOG2_ERROR, "status: dispatch_create failed"); return nullptr; }

    resmgr_attr_t rattr;
    std::memset(&rattr, 0, sizeof(rattr));
    rattr.nparts_max   = 1;
    rattr.msg_max_size = 2048;

    resmgr_connect_funcs_t connect_funcs;
    resmgr_io_funcs_t      io_funcs;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs,
                     _RESMGR_IO_NFUNCS, &io_funcs);
    io_funcs.read      = status_io_read;
    connect_funcs.open = status_io_open;

    static iofunc_attr_t attr;
    iofunc_attr_init(&attr, S_IFCHR | 0444, nullptr, nullptr);

    if (resmgr_attach(dpp, &rattr, kStatusPath, _FTYPE_ANY, 0,
                      &connect_funcs, &io_funcs, &attr) == -1) {
        ZG_SLOG(SLOG2_ERROR, "status: resmgr_attach(%s) failed errno=%d",
                kStatusPath, errno);
        return nullptr;
    }
    dispatch_context_t* ctp = dispatch_context_alloc(dpp);
    ZG_SLOG(SLOG2_INFO, "status resource manager at %s", kStatusPath);
    for (;;) {
        ctp = dispatch_block(ctp);
        if (!ctp) { if (errno == EINTR) continue; break; }
        dispatch_handler(ctp);
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Reply builders
// ---------------------------------------------------------------------------
IpcMessage make_reply(MessageKind kind, int64_t seq, const std::string& json) {
    IpcMessage r{};
    r.header.magic   = kMagic;
    r.header.version = kProtocolVersion;
    r.header.kind    = static_cast<uint8_t>(kind);
    r.header.flags   = MessageFlags::SIMULATION_ONLY;
    r.sequence       = seq;
    set_payload_string(r, json);
    seal(r);
    return r;
}

IpcMessage decision_reply(int64_t seq, zg::domain::Verdict v,
                          const std::vector<zg::domain::ReasonCode>& reasons,
                          int64_t eval_ns, const std::string& robot_id = {},
                          Refusal refusal = Refusal::NONE) {
    return make_reply(MessageKind::DECISION_REPLY, seq,
                      decision_json(seq, v, reasons, eval_ns, robot_id, refusal));
}

/// A refused control message (bad robot list, unknown robot, table full):
/// nothing was changed.  Same shape as a refused proposal.
IpcMessage refusal_reply(int64_t seq, Refusal refusal) {
    return decision_reply(seq, zg::domain::Verdict::INDETERMINATE,
                          {zg::domain::ReasonCode::INVALID_REQUEST}, 0, {}, refusal);
}

// ---------------------------------------------------------------------------
// Signals
// ---------------------------------------------------------------------------
volatile sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

void parse_args(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> const char* { return (i + 1 < argc) ? argv[++i] : ""; };
        if (a == "--evidence-dir") g_cfg.evidence_dir = next();
        else if (a == "--watchdog-ms") g_cfg.watchdog_ms = std::atoll(next());
        else if (a == "--forget-after-ms") g_cfg.forget_after_ms = std::atoll(next());
        else if (a == "--deadline-us") g_cfg.deadline_us = std::atoll(next());
        else if (a == "--rt-prio")     g_cfg.rt_priority = std::atoi(next());
        else if (a == "--operator-gid") {
            // Strict parse: a typo must not silently grant operator rights.
            const char* text = next();
            char* end = nullptr;
            const long long gid = std::strtoll(text, &end, 10);
            g_cfg.operator_gid = (end != text && *end == '\0' && gid >= 0 && gid <= 0x7FFFFFFF) ? gid : -1;
        }
    }
    if (g_cfg.watchdog_ms < kWatchdogTickMs) g_cfg.watchdog_ms = kWatchdogTickMs;
    // A silent robot must trip the watchdog (and latch) long before it can be forgotten.
    if (g_cfg.forget_after_ms < 2 * g_cfg.watchdog_ms) g_cfg.forget_after_ms = 2 * g_cfg.watchdog_ms;
    if (g_cfg.deadline_us <= 0)              g_cfg.deadline_us = 5000;
    if (g_cfg.rt_priority < 1 || g_cfg.rt_priority > 254) g_cfg.rt_priority = kPrioIpc;
}

/// Record the priority this thread is running at right now.
void record_serving_priority() {
    sched_param sp{};
    if (SchedGet(0, 0, &sp) == -1) return;
    const int prio = sp.sched_curpriority;
    g_stats.serving_prio_last.store(prio);
    int cur = g_stats.serving_prio_min.load();
    while (prio < cur && !g_stats.serving_prio_min.compare_exchange_weak(cur, prio)) {}
    cur = g_stats.serving_prio_max.load();
    while (prio > cur && !g_stats.serving_prio_max.compare_exchange_weak(cur, prio)) {}
}

bool set_realtime(pthread_t th, int prio) {
    sched_param sp{};
    sp.sched_priority = prio;
    return pthread_setschedparam(th, SCHED_FIFO, &sp) == 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// main -- IPC service loop
// ---------------------------------------------------------------------------
int main(int argc, char** argv) {
    parse_args(argc, argv);
    slog_init();
    g_stats.start_ns.store(mono_ns());

    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT,  &sa, nullptr);

    const auto policy = zg::policy::make_demo_policy();
    if (!policy.is_valid()) {
        ZG_SLOG(SLOG2_CRITICAL, "policy configuration invalid");
        return 1;
    }
    zg::policy::PolicyEvaluator evaluator;
    RobotSupervisor supervisor({g_cfg.watchdog_ms * 1'000'000LL,
                                g_cfg.forget_after_ms * 1'000'000LL});
    g_robots = &supervisor;   // before the status thread starts

    g_evidence_path = g_cfg.evidence_dir + "/zg-agent-" +
                      std::to_string(static_cast<long long>(std::time(nullptr))) +
                      "-" + std::to_string(static_cast<int>(getpid())) + ".jsonl";

    // Real-time priority for this (IPC) thread.
    const bool rt_ok = set_realtime(pthread_self(), g_cfg.rt_priority);
    {
        int pol = 0; sched_param sp{};
        pthread_getschedparam(pthread_self(), &pol, &sp);
        g_stats.sched_policy.store(pol);
        g_stats.sched_prio.store(sp.sched_priority);
        if (!rt_ok) {
            ZG_SLOG(SLOG2_WARNING, "could not set SCHED_FIFO %d (policy=%d prio=%d)",
                    g_cfg.rt_priority, pol, sp.sched_priority);
        }
    }

    // Lower-priority helper threads.
    pthread_t logger_th{}, status_th{};
    pthread_create(&logger_th, nullptr, logger_main, nullptr);
    set_realtime(logger_th, kPrioLogger);
    pthread_create(&status_th, nullptr, status_main, nullptr);
    set_realtime(status_th, kPrioStatus);

    // Named, FIXED-PRIORITY channel.
    //
    // By default a QNX server thread runs at the priority of the client it is
    // serving (priority inheritance).  For a safety supervisor we want every
    // decision made at the supervisor's own real-time priority: a client at
    // priority 10 must not have its safety decision delayed behind other work.
    // _NTO_CHF_FIXED_PRIORITY turns inheritance off for this channel.
    //
    // name_attach(nullptr, ...) would create a default channel, so we create
    // our own (keeping the unblock/disconnect notifications the loop below
    // handles) and publish it by attaching the name to a dispatch handle
    // built on it.
    const int chid = ChannelCreate(_NTO_CHF_FIXED_PRIORITY | _NTO_CHF_UNBLOCK |
                                   _NTO_CHF_DISCONNECT | _NTO_CHF_COID_DISCONNECT);
    if (chid == -1) {
        ZG_SLOG(SLOG2_CRITICAL, "ChannelCreate failed errno=%d", errno);
        return 1;
    }
    dispatch_t* dpp = dispatch_create_channel(chid, DISPATCH_FLAG_NOLOCK);
    name_attach_t* att = dpp ? name_attach(dpp, kServiceName, 0) : nullptr;
    if (!att || att->chid != chid) {
        ZG_SLOG(SLOG2_CRITICAL, "name_attach(%s) on fixed-priority channel failed errno=%d",
                kServiceName, errno);
        return 1;
    }

    // Watchdog tick: a periodic pulse delivered to our own channel.
    const int self_coid = ConnectAttach(ND_LOCAL_NODE, 0, att->chid,
                                        _NTO_SIDE_CHANNEL, 0);
    timer_t timer{};
    {
        sigevent ev{};
        SIGEV_PULSE_INIT(&ev, self_coid, SIGEV_PULSE_PRIO_INHERIT, kPulseWatchdog, 0);
        if (self_coid == -1 || timer_create(CLOCK_MONOTONIC, &ev, &timer) == -1) {
            ZG_SLOG(SLOG2_CRITICAL, "watchdog timer_create failed errno=%d", errno);
            return 1;
        }
        itimerspec its{};
        its.it_value.tv_nsec    = kWatchdogTickMs * 1'000'000L;
        its.it_interval.tv_nsec = kWatchdogTickMs * 1'000'000L;
        timer_settime(timer, 0, &its, nullptr);
    }

    ZG_SLOG(SLOG2_INFO,
            "ready name=%s chid=%d policy=SCHED_FIFO prio=%d watchdog=%lldms "
            "deadline=%lldus evidence=%s",
            kServiceName, att->chid, g_stats.sched_prio.load(),
            static_cast<long long>(g_cfg.watchdog_ms),
            static_cast<long long>(g_cfg.deadline_us), g_evidence_path.c_str());
    ev_push(make_rec(zg::evidence::EventKind::SERVICE_HEALTH, mono_ns(), "agent_started"));

    // Who sent this message?  Asked of the kernel, never read from the
    // message, and checked against the operator group (operator_auth.hpp).
    // Used for RESET.
    struct Authorization {
        ResetDecision                    decision;
        std::optional<ClientCredentials> client;
    };
    auto authorize_operator = [&](int scoid) {
        std::optional<ClientCredentials> client;
        struct _client_info ci{};
        if (ConnectClientInfo(scoid, &ci, __NGROUPS_MAX) != -1) {
            ClientCredentials who;
            who.pid  = static_cast<uint32_t>(ci.pid);
            who.euid = static_cast<uint32_t>(ci.cred.euid);
            who.egid = static_cast<uint32_t>(ci.cred.egid);
            const uint32_t n_groups = std::min<uint32_t>(ci.cred.ngroups, __NGROUPS_MAX);
            who.supplementary_groups.assign(ci.cred.grouplist, ci.cred.grouplist + n_groups);
            client = who;
        }
        const std::optional<uint32_t> operator_gid =
            g_cfg.operator_gid < 0
                ? std::nullopt
                : std::optional<uint32_t>(static_cast<uint32_t>(g_cfg.operator_gid));
        return Authorization{authorize_reset(client, operator_gid), client};
    };

    // One receive buffer, large enough for a full frame.  Viewed as a pulse,
    // an I/O message header or an IpcMessage depending on what arrived.
    alignas(8) static unsigned char rx_raw[sizeof(IpcMessage)];
    const auto& pulse = *reinterpret_cast<const _pulse*>(rx_raw);
    const auto& msg   = *reinterpret_cast<const IpcMessage*>(rx_raw);

    while (!g_stop) {
        std::memset(rx_raw, 0, sizeof(rx_raw));
        _msg_info info{};
        const int rcvid = MsgReceive(att->chid, rx_raw, sizeof(rx_raw), &info);
        if (rcvid == -1) {
            if (errno == EINTR) continue;
            ZG_SLOG(SLOG2_ERROR, "MsgReceive failed errno=%d", errno);
            break;
        }
        const int64_t t0 = mono_ns();

        // ── Pulses (rcvid == 0) ────────────────────────────────────────
        if (rcvid == 0) {
            switch (pulse.code) {
                case kPulseWatchdog:
                {
                    // Per robot: only a robot that went silent is latched.
                    std::vector<std::string> tripped;
                    supervisor.tick(t0, &tripped);
                    for (const auto& id : tripped) {
                        g_stats.watchdog_trips.fetch_add(1);
                        ZG_SLOG(SLOG2_WARNING,
                                "WATCHDOG: no traffic from robot %s for > %lld ms -> its emergency latch",
                                id.c_str(), static_cast<long long>(g_cfg.watchdog_ms));
                        EvRec r = make_rec(zg::evidence::EventKind::SERVICE_HEALTH, t0, "");
                        std::snprintf(r.note, sizeof(r.note), "watchdog_trip robot=%s", id.c_str());
                        ev_push(r);
                    }
                    break;
                }
                case _PULSE_CODE_DISCONNECT:
                    g_stats.disconnects.fetch_add(1);
                    ConnectDetach(pulse.scoid);
                    break;
                case _PULSE_CODE_UNBLOCK:
                    MsgError(pulse.value.sival_int, EINTR);
                    break;
                default:
                    break;
            }
            continue;
        }

        // ── name_open() handshake and stray I/O messages ───────────────
        uint16_t io_type = 0;
        std::memcpy(&io_type, rx_raw, sizeof(io_type));
        if (info.srcmsglen >= static_cast<int>(sizeof(uint16_t)) &&
            io_type >= _IO_BASE && io_type <= _IO_MAX) {
            if (io_type == _IO_CONNECT) MsgReply(rcvid, EOK, nullptr, 0);
            else                        MsgError(rcvid, ENOSYS);
            continue;
        }

        // ── Our protocol ───────────────────────────────────────────────
        const bool framed = (info.srcmsglen == static_cast<int>(sizeof(IpcMessage))) &&
                            (info.msglen    == static_cast<int>(sizeof(IpcMessage))) &&
                            is_frame_valid(msg);
        if (!framed) {
            g_stats.malformed.fetch_add(1);
            g_stats.indeterminate.fetch_add(1);
            const auto rep = decision_reply(0, zg::domain::Verdict::INDETERMINATE,
                                            {zg::domain::ReasonCode::INVALID_REQUEST}, 0);
            MsgReply(rcvid, EOK, &rep, sizeof(rep));
            EvRec r = make_rec(zg::evidence::EventKind::EVIDENCE_INTEGRITY, t0,
                               "malformed_frame_rejected");
            ev_push(r);
            continue;
        }

        const auto kind = static_cast<MessageKind>(msg.header.kind);
        const int64_t seq_in = msg.sequence;

        auto names = [](const std::vector<std::string>& v) {
            std::string s;
            for (const auto& id : v) { if (!s.empty()) s += ","; s += id; }
            return s;
        };
        auto note_event = [&](zg::evidence::EventKind k, const char* what,
                              const std::string& detail) {
            EvRec r = make_rec(k, t0, "");
            std::snprintf(r.note, sizeof(r.note), "%s %s", what, detail.c_str());
            ev_push(r);
        };
        auto reply_refused = [&](Refusal why, const char* what) {
            const auto rep = refusal_reply(seq_in, why);
            MsgReply(rcvid, EOK, &rep, sizeof(rep));
            note_event(zg::evidence::EventKind::EVIDENCE_INTEGRITY, what, to_string(why));
        };
        auto reply_status = [&](const std::vector<std::string>& robots) {
            const auto rep = make_reply(MessageKind::HEALTH_PONG, seq_in,
                                        supervisor.status_json(robots));
            MsgReply(rcvid, EOK, &rep, sizeof(rep));
        };

        switch (kind) {
        case MessageKind::HEALTH_PING: {
            // A ping that names robots registers them and arms THEIR watchdogs.
            // A ping without names is liveness only: it arms nobody.
            g_stats.pings.fetch_add(1);
            const auto out = supervisor.ping(get_payload_string(msg), t0);
            if (!out.ok()) { reply_refused(out.refusal, "ping_refused"); break; }
            reply_status(out.robots);
            break;
        }
        case MessageKind::ESTOP_NOTIFY: {
            // Latches only the robots it names; unknown or malformed -> refused whole.
            const auto out = supervisor.estop(get_payload_string(msg), t0);
            if (!out.ok()) { reply_refused(out.refusal, "estop_refused"); break; }
            reply_status(out.robots);
            note_event(zg::evidence::EventKind::SERVICE_HEALTH, "estop_latched robots=",
                       names(out.robots));
            break;
        }
        case MessageKind::RESET_NOTIFY: {
            // Clearing a latch is an operator action: WHO sent this is asked of
            // the kernel and checked against the operator group.
            const Authorization auth = authorize_operator(info.scoid);
            const std::string outcome = auth.decision == ResetDecision::ALLOWED
                                            ? std::string("operator_reset")
                                            : std::string(to_string(auth.decision));

            // Every attempt is evidence, allowed or not.
            EvRec r = make_rec(zg::evidence::EventKind::RESET, t0, "");
            std::snprintf(r.note, sizeof(r.note), "%s pid=%u euid=%u egid=%u", outcome.c_str(),
                          auth.client ? auth.client->pid : 0u, auth.client ? auth.client->euid : 0u,
                          auth.client ? auth.client->egid : 0u);
            ev_push(r);

            if (auth.decision != ResetDecision::ALLOWED) {
                g_stats.resets_refused.fetch_add(1);
                ZG_SLOG(SLOG2_WARNING, "RESET refused (%s) from pid %u; latches stay",
                        outcome.c_str(), auth.client ? auth.client->pid : 0u);
                MsgError(rcvid, EPERM);   // the client's MsgSend() fails with errno EPERM
                break;
            }
            const auto out = supervisor.reset(get_payload_string(msg), t0);
            if (!out.ok()) { reply_refused(out.refusal, "reset_refused"); break; }
            g_stats.resets_allowed.fetch_add(1);
            reply_status(out.robots);
            break;
        }
        case MessageKind::SITE_STOP_NOTIFY: {
            // Stopping is the safe direction: any client may.  Names no robot.
            supervisor.site_stop(t0);
            ZG_SLOG(SLOG2_WARNING, "site-wide STOP set");
            note_event(zg::evidence::EventKind::SERVICE_HEALTH, "site_stop", "all robots");
            reply_status({});
            break;
        }
        case MessageKind::SITE_CLEAR_NOTIFY: {
            // Lifting the site-wide STOP is an operator action, checked like RESET.
            const Authorization auth = authorize_operator(info.scoid);
            const std::string outcome = auth.decision == ResetDecision::ALLOWED
                                            ? std::string("operator_site_clear")
                                            : std::string(to_string(auth.decision));
            EvRec r = make_rec(zg::evidence::EventKind::RESET, t0, "");
            std::snprintf(r.note, sizeof(r.note), "%s pid=%u euid=%u egid=%u", outcome.c_str(),
                          auth.client ? auth.client->pid : 0u, auth.client ? auth.client->euid : 0u,
                          auth.client ? auth.client->egid : 0u);
            ev_push(r);
            if (auth.decision != ResetDecision::ALLOWED) {
                g_stats.site_clears_refused.fetch_add(1);
                ZG_SLOG(SLOG2_WARNING, "SITE CLEAR refused (%s) from pid %u; the site-wide STOP stays",
                        outcome.c_str(), auth.client ? auth.client->pid : 0u);
                MsgError(rcvid, EPERM);
                break;
            }
            supervisor.site_clear(t0);
            ZG_SLOG(SLOG2_WARNING, "site-wide STOP lifted by an operator");
            reply_status({});
            break;
        }
        case MessageKind::PROPOSAL_REQUEST: {
            g_stats.requests.fetch_add(1);
            record_serving_priority();
            const std::string payload = get_payload_string(msg);
            const auto req = decode_proposal(payload);

            zg::domain::Verdict verdict = zg::domain::Verdict::INDETERMINATE;
            std::vector<zg::domain::ReasonCode> reasons;
            std::string action_id;
            std::string robot_id;
            Refusal refusal = Refusal::NONE;

            if (!req) {
                g_stats.malformed.fetch_add(1);
                reasons.push_back(zg::domain::ReasonCode::INVALID_REQUEST);
            } else {
                action_id = req->action_id;
                const ProposalOutcome o = supervisor.propose(*req, policy, evaluator, t0);
                verdict  = o.verdict;
                reasons  = o.reasons;
                robot_id = o.robot_id;
                refusal  = o.refusal;
            }
            switch (verdict) {
                case zg::domain::Verdict::PERMIT:         g_stats.permits.fetch_add(1); break;
                case zg::domain::Verdict::REJECT:         g_stats.rejects.fetch_add(1); break;
                case zg::domain::Verdict::STOP_REQUESTED: g_stats.stops.fetch_add(1); break;
                case zg::domain::Verdict::INDETERMINATE:  g_stats.indeterminate.fetch_add(1); break;
            }

            const int64_t eval_ns = mono_ns() - t0;
            const auto rep = decision_reply(seq_in, verdict, reasons, eval_ns, robot_id, refusal);
            MsgReply(rcvid, EOK, &rep, sizeof(rep));
            record_latency(mono_ns() - t0);   // receive -> reply sent

            EvRec r = make_rec(zg::evidence::EventKind::DECISION, t0, "");
            std::snprintf(r.note, sizeof(r.note), "decision robot=%s",
                          robot_id.empty() ? "-" : robot_id.c_str());
            r.seq = seq_in;
            r.eval_ns = eval_ns;
            r.has_verdict = true;
            r.verdict = verdict;
            r.n_reasons = static_cast<uint8_t>(std::min<std::size_t>(reasons.size(), 4));
            for (uint8_t i = 0; i < r.n_reasons; ++i) r.reasons[i] = reasons[i];
            set_cstr(r.action_id, sizeof(r.action_id), action_id);
            ev_push(r);
            break;
        }
        default: {
            g_stats.malformed.fetch_add(1);
            const auto rep = decision_reply(seq_in, zg::domain::Verdict::INDETERMINATE,
                                            {zg::domain::ReasonCode::INVALID_REQUEST}, 0);
            MsgReply(rcvid, EOK, &rep, sizeof(rep));
            ev_push(make_rec(zg::evidence::EventKind::EVIDENCE_INTEGRITY, t0,
                             "unknown_message_kind"));
            break;
        }
        }
    }

    // ── Orderly shutdown ───────────────────────────────────────────────────
    ZG_SLOG(SLOG2_INFO, "shutting down");
    timer_delete(timer);
    ev_push(make_rec(zg::evidence::EventKind::SERVICE_HEALTH, mono_ns(), "agent_stopped"));
    g_logger_run.store(false, std::memory_order_release);
    pthread_join(logger_th, nullptr);
    name_detach(att, 0);
    return 0;
}
