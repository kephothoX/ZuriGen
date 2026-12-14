// ---------------------------------------------------------------------------
// Lab 10 -- slog2 logging and tracing.
//
// slog2 is the QNX system logger: fast, structured, and readable with the
// `slog2info` command.  zg-agent writes its lifecycle and watchdog events to it.
//
// This program writes a few records to its own slog2 buffer and a unique
// token, then runs `slog2info` to read them back, so the check proves the
// records really reached the system log.  It also inserts one user event
// into the kernel trace stream.  That event is only recorded while a trace
// is running (see the README, Step 4); the program does not depend on it.
//
// Run it on the QNX target:   lab10_slog2
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"
#include <sys/slog2.h>
#include <sys/trace.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <string>
namespace {
// slogger2 turns "-" in a buffer set name into "_", so the name is written with an underscore.
constexpr const char* kBufferSet = "zg_lab10";
slog2_buffer_t g_log = nullptr;
/// TODO 1: register a buffer set called kBufferSet with ONE buffer named "main" (8 pages)
/// and keep its handle in g_log.  Verbosity SLOG2_INFO.
///   Hint: fill slog2_buffer_set_config_t (num_buffers, buffer_set_name, verbosity_level,
///   buffer_config[0].buffer_name, buffer_config[0].num_pages), then
///   slog2_register(&cfg, handles, 0) returns 0 on success.
bool open_log() {
    slog2_buffer_set_config_t cfg{};
    cfg.num_buffers      = 1;
    cfg.buffer_set_name  = kBufferSet;
    cfg.verbosity_level  = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "main";
    cfg.buffer_config[0].num_pages   = 8;
    slog2_buffer_t handles[SLOG2_MAX_BUFFERS]{};
    if (slog2_register(&cfg, handles, 0) != 0) return false;
    g_log = handles[0];
    return true;
}
/// TODO 2: write one record with the given severity through slog2f.
///   Hint: slog2f(g_log, 0, severity, "format %s", ...).  Code 0 is fine.
void log_record(uint8_t severity, const std::string& text) {
    if (g_log) slog2f(g_log, 0, severity, "%s", text.c_str());
}
/// Run a command and return everything it printed (empty when it cannot run).
std::string capture(const std::string& cmd) {
    std::string out;
    if (FILE* p = popen(cmd.c_str(), "r")) {
        char line[256];
        while (std::fgets(line, sizeof(line), p)) out += line;
        pclose(p);
    }
    return out;
}
}  // namespace
int main() {
    lab::step("Open the log");
    lab::check("slog2 buffer set registered", open_log());
    lab::step("Write records");
    const std::string token = "token-" + std::to_string(getpid());
    log_record(SLOG2_INFO,    "lab10 started " + token);
    log_record(SLOG2_WARNING, "lab10 watchdog would trip here " + token);
    log_record(SLOG2_ERROR,   "lab10 simulated fault " + token);
    // A user event for the kernel trace (QNX System Profiler); harmless when no trace runs.
    trace_logf(_NTO_TRACE_USERFIRST, "zg_lab10 %s", token.c_str());
    lab::step("Read them back with slog2info");
    // slogger2 notices a new buffer set a moment after it is registered, so ask again for up to 3 seconds.
    std::string dump;
    for (int attempt = 0; attempt < 15; ++attempt) {
        dump = capture(std::string("slog2info -b ") + kBufferSet + " 2>&1");
        if (dump.find("simulated fault " + token) != std::string::npos) break;
        usleep(200 * 1000);
    }
    std::printf("%s", dump.c_str());
    lab::check("slog2info lists the zg_lab10 buffer set", !dump.empty());
    lab::check("the INFO record is in the log",    dump.find("lab10 started " + token) != std::string::npos);
    lab::check("the WARNING record is in the log", dump.find("watchdog would trip here " + token) != std::string::npos);
    lab::check("the ERROR record is in the log",   dump.find("simulated fault " + token) != std::string::npos);
    return lab::finish("LAB10");
}
