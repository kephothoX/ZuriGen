// ---------------------------------------------------------------------------
// Lab 11 -- latency and deadlines under CPU load.
//
// A safety decision is only useful if it arrives in time.  zg-agent counts a
// "deadline miss" whenever a decision takes longer than its configured limit
// and publishes latency percentiles in /dev/zg/status.
//
// This program measures message round trips between a client thread
// (priority 30) and a server thread (priority 50) twice: on an idle machine,
// and while busy-loop "hog" threads (priority 10) keep the CPUs occupied.
// You write the two small functions that turn raw samples into numbers:
// percentile() and count_misses().
//
// The thresholds are generous on purpose: a QEMU VM is a noisy machine.
//
// Run it on the QNX target (as root):   lab11_latency
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"
#include <sys/neutrino.h>
#include <pthread.h>
#include <time.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <vector>
namespace {
constexpr int    kSamples    = 500;
constexpr int    kHogs       = 4;
constexpr double kDeadlineUs = 20000.0;   // 20 ms: a generous deadline for a simulated VM
int g_chid = -1;
std::atomic<bool> g_hog_run{false};
/// TODO 1: the p-th percentile (p in 0..100) of `sorted`, which is already in ascending order.
/// Use the nearest-rank method: rank = ceil(p / 100 * n), the value is sorted[rank - 1].
/// For the numbers 1..100, percentile 50 is 50 and percentile 99 is 99.
double percentile(const std::vector<double>& sorted, double p) {
    if (sorted.empty()) return 0.0;
    auto rank = static_cast<std::size_t>((p / 100.0) * static_cast<double>(sorted.size()));
    if (static_cast<double>(rank) < (p / 100.0) * static_cast<double>(sorted.size())) ++rank;   // ceil
    rank = std::min<std::size_t>(std::max<std::size_t>(rank, 1), sorted.size());
    return sorted[rank - 1];
}
/// TODO 2: how many samples took LONGER than `deadline_us`.
int count_misses(const std::vector<double>& samples, double deadline_us) {
    int misses = 0;
    for (double s : samples) if (s > deadline_us) ++misses;
    return misses;
}
bool set_fifo(int prio) {
    sched_param sp{};
    sp.sched_priority = prio;
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0;
}
double now_us() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) * 1e6 + static_cast<double>(ts.tv_nsec) / 1e3;
}
void* server_thread(void*) {
    set_fifo(50);
    for (;;) {
        int msg = 0;
        const int rcvid = MsgReceive(g_chid, &msg, sizeof(msg), nullptr);
        if (rcvid == -1) { if (errno == EINTR) continue; break; }
        if (rcvid == 0) continue;
        MsgReply(rcvid, EOK, &msg, sizeof(msg));
        if (msg < 0) break;
    }
    return nullptr;
}
void* hog_thread(void*) {
    set_fifo(10);
    volatile unsigned long sink = 0;
    while (g_hog_run.load()) sink = sink + 1;
    return nullptr;
}
/// Round-trip times in microseconds.
std::vector<double> measure(int coid) {
    std::vector<double> rtt;
    for (int i = 0; i < kSamples; ++i) {
        int msg = i, rep = 0;
        const double t0 = now_us();
        const long rc = MsgSend(coid, &msg, sizeof(msg), &rep, sizeof(rep));
        const double t1 = now_us();
        if (rc == 0) rtt.push_back(t1 - t0);
    }
    return rtt;
}
void report(const char* name, std::vector<double>& rtt) {
    std::sort(rtt.begin(), rtt.end());
    std::printf("ZG-BENCH %s n=%zu rtt_us p50=%.1f p90=%.1f p99=%.1f max=%.1f misses(>%.0f us)=%d\n", name,
                rtt.size(), percentile(rtt, 50), percentile(rtt, 90), percentile(rtt, 99),
                rtt.empty() ? 0.0 : rtt.back(), kDeadlineUs, count_misses(rtt, kDeadlineUs));
}
}  // namespace
int main() {
    lab::step("Check your two helper functions on known numbers");
    std::vector<double> known;
    for (int i = 1; i <= 100; ++i) known.push_back(i);
    lab::check("percentile(1..100, 50) is 50", percentile(known, 50) == 50.0);
    lab::check("percentile(1..100, 90) is 90", percentile(known, 90) == 90.0);
    lab::check("percentile(1..100, 99) is 99", percentile(known, 99) == 99.0);
    lab::check("count_misses counts only samples above the deadline",
               count_misses({1.0, 5.0, 5.0001, 9.0}, 5.0) == 2);
    lab::step("Set up the server and the client");
    g_chid = ChannelCreate(_NTO_CHF_FIXED_PRIORITY);
    const int coid = ConnectAttach(ND_LOCAL_NODE, 0, g_chid, _NTO_SIDE_CHANNEL, 0);
    lab::check("channel and connection", g_chid != -1 && coid != -1);
    pthread_t server{};
    pthread_create(&server, nullptr, server_thread, nullptr);
    lab::check("client thread set to SCHED_FIFO 30 (run as root)", set_fifo(30));
    lab::step("Idle machine");
    std::vector<double> idle = measure(coid);
    report("idle", idle);
    lab::step("Busy machine: four CPU hogs at priority 10");
    g_hog_run = true;
    pthread_t hogs[kHogs];
    for (auto& h : hogs) pthread_create(&h, nullptr, hog_thread, nullptr);
    std::vector<double> loaded = measure(coid);
    report("loaded", loaded);
    g_hog_run = false;
    for (auto& h : hogs) pthread_join(h, nullptr);
    int stop = -1, rep = 0;
    MsgSend(coid, &stop, sizeof(stop), &rep, sizeof(rep));
    pthread_join(server, nullptr);
    lab::step("Judge the numbers");
    lab::check("every idle round trip was measured", static_cast<int>(idle.size()) == kSamples);
    lab::check("every loaded round trip was measured", static_cast<int>(loaded.size()) == kSamples);
    lab::check("idle: zero deadline misses", !idle.empty() && count_misses(idle, kDeadlineUs) == 0);
    lab::check("loaded: zero deadline misses (priority beats the hogs)",
               !loaded.empty() && count_misses(loaded, kDeadlineUs) == 0);
    lab::check("loaded p99 is positive and below the deadline",
               !loaded.empty() && percentile(loaded, 99) > 0.0 && percentile(loaded, 99) < kDeadlineUs);
    return lab::finish("LAB11");
}
