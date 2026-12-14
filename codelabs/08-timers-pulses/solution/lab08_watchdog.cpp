// ---------------------------------------------------------------------------
// Lab 08 -- timers and pulses: a software watchdog.
//
// A pulse is a tiny message (a code and one value) that nobody replies to.
// A POSIX timer can deliver a pulse to a channel instead of a signal: that is
// how zg-agent notices that its controller has gone quiet.
//
// This program is one process with three parts:
//   * a periodic timer that sends a TICK pulse every 10 ms,
//   * a feeder thread that sends KICK pulses ("I am alive") for 300 ms, then stops,
//   * the main loop, which counts ticks and trips the watchdog when no KICK has
//     arrived for 100 ms.
// The check expects the watchdog NOT to trip while kicks arrive, and to trip
// shortly after they stop.
//
// Run it on the QNX target:   lab08_watchdog
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"
#include <sys/neutrino.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <cerrno>
#include <cstdint>
#include <cstdio>
namespace {
constexpr int kPulseTick = _PULSE_CODE_MINAVAIL + 1;
constexpr int kPulseKick = _PULSE_CODE_MINAVAIL + 2;
constexpr int64_t kTickMs  = 10;     // timer period
constexpr int64_t kLimitMs = 100;    // silence that trips the watchdog
constexpr int64_t kFeedMs  = 300;    // how long the feeder keeps kicking
constexpr int64_t kGiveUpMs = 2000;  // the program never runs longer than this
int g_coid = -1;
int64_t now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000 + ts.tv_nsec / 1'000'000;
}
void* feeder(void*) {
    const int64_t end = now_ms() + kFeedMs;
    while (now_ms() < end) {
        MsgSendPulse(g_coid, -1, kPulseKick, 0);   // -1 = use the sender's priority
        usleep(20 * 1000);
    }
    return nullptr;
}
/// TODO 2: decide whether the watchdog has expired.
/// It has expired when strictly more than `limit_ms` passed since the last kick.
bool watchdog_expired(int64_t now, int64_t last_kick, int64_t limit_ms) {
    return now - last_kick > limit_ms;
}
}  // namespace
int main() {
    const int chid = ChannelCreate(0);
    g_coid = ConnectAttach(ND_LOCAL_NODE, 0, chid, _NTO_SIDE_CHANNEL, 0);
    lab::step("Create the pulse timer");
    sigevent ev{};
    SIGEV_PULSE_INIT(&ev, g_coid, SIGEV_PULSE_PRIO_INHERIT, kPulseTick, 0);
    timer_t timer{};
    const bool created = chid != -1 && g_coid != -1 && timer_create(CLOCK_MONOTONIC, &ev, &timer) == 0;
    lab::check("timer created with a pulse event", created);
    // TODO 1: arm the timer so it fires every kTickMs milliseconds, starting kTickMs from now.
    //   Hint: itimerspec has it_value (first expiry) and it_interval (period); timer_settime(timer, 0, &its, nullptr).
    itimerspec its{};
    its.it_value.tv_nsec    = kTickMs * 1'000'000;
    its.it_interval.tv_nsec = kTickMs * 1'000'000;
    if (created) timer_settime(timer, 0, &its, nullptr);
    lab::step("Run the watchdog");
    pthread_t th{};
    const int64_t start = now_ms();
    pthread_create(&th, nullptr, feeder, nullptr);
    int ticks = 0;
    int64_t last_kick = start;
    int64_t tripped_at = -1;
    int64_t last_kick_seen = start;
    while (tripped_at < 0 && now_ms() - start < kGiveUpMs) {
        _pulse pulse{};
        // Wake up after 50 ms even when nothing arrives, so a broken timer cannot hang the program.
        uint64_t timeout_ns = 50ull * 1'000'000;
        TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE, nullptr, &timeout_ns, nullptr);
        const int rcvid = MsgReceive(chid, &pulse, sizeof(pulse), nullptr);
        const int64_t t = now_ms();
        if (rcvid == 0 && pulse.code == kPulseKick) { last_kick = t; last_kick_seen = t; }
        if (rcvid == 0 && pulse.code == kPulseTick) ++ticks;
        if (watchdog_expired(t, last_kick, kLimitMs)) tripped_at = t;
    }
    pthread_join(th, nullptr);
    if (created) timer_delete(timer);
    const int64_t silence = tripped_at < 0 ? -1 : tripped_at - last_kick_seen;
    std::printf("ticks=%d  last kick at +%lld ms  tripped at +%lld ms  silence=%lld ms\n", ticks,
                static_cast<long long>(last_kick_seen - start),
                static_cast<long long>(tripped_at < 0 ? -1 : tripped_at - start),
                static_cast<long long>(silence));
    lab::check("the timer delivered about one pulse per 10 ms (at least 20 ticks)", ticks >= 20,
               "ticks=" + std::to_string(ticks));
    lab::check("the watchdog tripped once the kicks stopped", tripped_at >= 0);
    lab::check("it did not trip while kicks were arriving", tripped_at < 0 || tripped_at - start >= kFeedMs);
    lab::check("it tripped after more than 100 ms of silence, but within 300 ms",
               silence > kLimitMs && silence <= kLimitMs + 200, "silence=" + std::to_string(silence) + " ms");
    return lab::finish("LAB08");
}
