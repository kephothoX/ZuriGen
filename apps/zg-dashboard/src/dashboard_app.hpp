#pragma once
// ---------------------------------------------------------------------------
// dashboard_app.hpp -- everything behind the dashboard's HTTP API.
//
// One interactive session at a time:
//   * a deterministic Simulator loaded from a scenario preset (or, for a
//     preset that lists several robots, a MultiSimulator: one simulated robot
//     each, every robot judged on its own proposals, no coordination),
//   * a per-step snapshot history (drives the UI's replay slider),
//   * a log of every fault injection with the step it happened before,
//   * a hash-chained evidence file written as the session runs.
//
// "Replay" re-runs the preset in a fresh Simulator, re-applies the logged
// injections at the same steps and checks that every verdict and reason
// code matches what was recorded.
//
// The UI is a client of this class.  Its requests can steer the simulation
// only through the same calls a scenario script uses; nothing here bypasses
// the policy or the permit gate.
// ---------------------------------------------------------------------------

#include "http.hpp"

#include "zg/evidence/writer.hpp"
#include "zg/simulator/multi_simulator.hpp"
#include "zg/simulator/simulator.hpp"

#include <memory>
#include <string>
#include <vector>

namespace zg::dashboard {

struct ScheduledFault {
    int64_t     at_step;   ///< applied just before this step runs
    std::string kind;      ///< person | obstacle | stale | emergency | clear-emergency | localization | site-stop | clear-site-stop
    double      x_m{0.0};
    double      y_m{0.0};
    std::string robot{};   ///< robot a per-robot fault applies to (several-robot presets only)
};

/// One robot of a several-robot preset.
struct PresetRobot {
    std::string id;
    std::string start_point;
    std::string destination_point;
};

struct ScenarioPreset {
    std::string id;
    std::string title;
    std::string description;
    std::string expected;               ///< what a reviewer should see
    std::string start_point;
    std::string destination_point;
    std::vector<ScheduledFault> faults;
    std::vector<PresetRobot>    robots{};   ///< empty = one robot (robot-01) on the demo map
};

[[nodiscard]] const std::vector<ScenarioPreset>& scenario_presets();

class DashboardApp {
public:
    static constexpr int64_t kMaxStepsPerSession = 600;
    static constexpr int64_t kMaxStepsPerRequest = 200;

    /// `evidence_dir` receives one evidence file per session.  `codelabs_dir`
    /// (optional) is the generated codelab site served read-only at /codelabs;
    /// GET /api/labs returns `<codelabs_dir>/../curriculum.json`.
    explicit DashboardApp(std::string evidence_dir, std::string codelabs_dir = "");

    /// Route one API or asset request.
    [[nodiscard]] HttpResponse handle(const HttpRequest& request);

    // ── Operations (public so tests and the CLI can drive them directly) ─
    [[nodiscard]] bool        start_session(const std::string& preset_id);
    [[nodiscard]] std::string step(int64_t count);        ///< "" or an error
    /// `robot` names the robot a per-robot fault (emergency, clear-emergency, stale,
    /// localization) applies to.  Empty is accepted only when the session has one robot.
    [[nodiscard]] std::string inject(const std::string& kind, double x, double y,
                                     const std::string& robot = "");
    [[nodiscard]] std::string state_json() const;
    [[nodiscard]] std::string history_json() const;
    [[nodiscard]] std::string meta_json() const;
    [[nodiscard]] std::string verify_json() const;
    [[nodiscard]] std::string replay_json() const;
    [[nodiscard]] HttpResponse export_evidence(const std::string& format) const;

private:
    struct Injection {
        int64_t     at_step;
        std::string kind;
        double      x_m, y_m;
        std::string origin;   ///< "scenario" or "operator"
        std::string robot;    ///< robot the fault names ("" for world faults)
    };
    struct RecordedDecision {
        int64_t                             step{0};
        std::string                         robot;      ///< "" in a one-robot session
        zg::domain::Verdict                 verdict;
        std::vector<zg::domain::ReasonCode> reasons;
    };

    std::string apply_injection(const std::string& kind, double x, double y,
                                const std::string& origin, const std::string& robot);
    void        record_snapshot();
    void        append_evidence(zg::evidence::EventKind kind, const std::string& payload_json,
                                const zg::simulator::Simulator& sim, const std::string& robot_id);
    [[nodiscard]] std::string step_multi();
    [[nodiscard]] std::string replay_multi_json() const;
    [[nodiscard]] bool        multi() const { return multi_ != nullptr; }
    [[nodiscard]] const zg::simulator::HospitalMap& map() const;
    [[nodiscard]] const zg::simulator::Simulator&   primary() const;
    [[nodiscard]] int64_t                           step_count() const;
    [[nodiscard]] bool                              running() const;
    /// New event-log lines of robot `index` (and advances its cursor), as display strings.
    void collect_events(const zg::simulator::Simulator& sim, std::size_t index,
                        const std::string& prefix, std::vector<std::string>& out);

    [[nodiscard]] HttpResponse codelab_response(const std::string& path) const;
    [[nodiscard]] HttpResponse labs_response() const;

    std::string evidence_dir_;
    std::string codelabs_dir_;
    int         session_counter_{0};

    const ScenarioPreset*                       preset_{nullptr};
    std::unique_ptr<zg::simulator::Simulator>   sim_;        ///< one-robot sessions
    std::unique_ptr<zg::simulator::MultiSimulator> multi_;   ///< several-robot sessions
    std::vector<std::string>                    snapshots_;
    std::vector<Injection>                      injections_;
    std::vector<RecordedDecision>               decisions_;
    std::vector<std::size_t>                    log_cursor_;                 ///< per robot: event_log lines already shown
    std::vector<std::size_t>                    last_snapshot_log_start_;    ///< per robot: cursor when the last snapshot began

    std::string                                 evidence_path_;
    std::unique_ptr<zg::evidence::EvidenceWriter> writer_;
    int64_t                                     evidence_counter_{0};
};

}  // namespace zg::dashboard
