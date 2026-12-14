#pragma once
// ---------------------------------------------------------------------------
// zg/drive/drive_loop.hpp
//
// Options, the key script and the whole drive loop.  Keys, output and the
// 100 ms pacing are injected, so the loop runs in host tests with no terminal
// and no QNX.
// ---------------------------------------------------------------------------
#include "zg/drive/drive_session.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace zg::drive {

struct ScriptedKey {
    int64_t     step;   ///< injected just before this step runs (first step = 0)
    char        key;
    std::string robot;  ///< robot the key applies to ("10:e@robot-02"); empty = the default robot
};

struct DriveOptions {
    std::string scenario{"clear-corridor"};   ///< a single-robot preset or a multi-robot one
    std::string robot;           ///< several robots: robot that live keys (p o s e c) act on (x and z are site-wide); empty = first
    std::vector<ScriptedKey> keys;
    int64_t steps{600};          ///< stop after this many steps; 0 = until arrival or q
    bool    plain{false};        ///< line output, no terminal codes
    bool    fast{false};         ///< do not wait 100 ms between steps
    int64_t frames{10};          ///< plain mode: print the full map every N steps
    int64_t operator_gid{-1};    ///< used by the QNX program, not by the loop
    bool    help{false};
    bool    list{false};
};

/// Parse command-line words (without argv[0]).  False and `error` set on a
/// bad option.  An unknown scenario is NOT an error here (main reports it).
[[nodiscard]] bool parse_options(const std::vector<std::string>& args, DriveOptions& out,
                                 std::string& error);

/// "10:p,25:e,40:c" or, with several robots, "25:e@robot-02".  Steps must not
/// decrease; keys are p o s e c x z q.  x and z are site-wide: "10:x@robot-01" is refused.
[[nodiscard]] bool parse_key_script(const std::string& text, std::vector<ScriptedKey>& out,
                                    std::string& error);

class KeySource {
public:
    virtual ~KeySource() = default;
    /// One pending key, or 0 when there is none.  Must not block.
    virtual char poll() = 0;
};

class Output {
public:
    virtual ~Output() = default;
    virtual void write(const std::string& text) = 0;
};

class Clock {
public:
    virtual ~Clock() = default;
    /// Wait until the next 100 ms step is due.
    virtual void wait_next_step() = 0;
};

enum class DriveOutcome { COMPLETED, STOPPED, MAX_STEPS, QUIT };

[[nodiscard]] const char* to_string(DriveOutcome o);

/// Several robots through one agent.  Plain output has one STEP line per robot
/// and step, one "ZG-DRIVE ROBOT" line per robot at the end, then the result line.
[[nodiscard]] int run_multi_drive(const DriveOptions& options, const MultiDrivePreset& preset,
                                  AgentLink& link, KeySource& keys, Output& out, Clock& clock);

/// Runs the scenario (single robot, or several through one agent).  Returns the process exit code: 0 finished (any of
/// COMPLETED, MAX_STEPS, QUIT), 2 the agent stopped answering (STOPPED),
/// 3 unknown scenario.  The last line written is "ZG-DRIVE RESULT: ...".
[[nodiscard]] int run_drive(const DriveOptions& options, AgentLink& link, KeySource& keys,
                            Output& out, Clock& clock);

/// Failed exchanges in a row after which the run ends as STOPPED.
constexpr int kMaxFailedExchanges = 10;

}  // namespace zg::drive
