#pragma once
// ---------------------------------------------------------------------------
// zg/simulator/multi_scenarios.hpp
//
// Named scenarios with several robots on one map, and a runner for them.
// zg-cli's run-multi command runs these; the tests check their outcomes.
// They mirror the multi-robot presets of zg-drive (libs/drive).
//
// Each scenario states what must happen to each robot, so a run is judged
// per robot: "robot-01 arrives, robot-02 is stopped by a person" is one
// scenario, not two.  SIMULATION ONLY.
// ---------------------------------------------------------------------------

#include "zg/domain/enums.hpp"
#include "zg/simulator/multi_simulator.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace zg::simulator {

struct MultiFault {
    int64_t     at_step;   ///< applied just before this step runs (0 = first step)
    std::string kind;      ///< person | obstacle | emergency | clear-emergency | stale | localization | site-stop | clear-site-stop
    std::string robot;     ///< robot for per-robot faults; empty for world and site-wide faults
    double      x_m{0.0};
    double      y_m{0.0};
};

/// What must be true of one robot when the run ends.
struct RobotExpectation {
    std::string                           robot_id;
    bool                                  arrives{true};
    std::optional<zg::domain::ReasonCode> stopped_by;   ///< a reason in its last decision, when it does not arrive
                                                        ///< (SITE_STOP_ACTIVE for "stopped by the site-wide STOP")
};

struct MultiScenario {
    std::string                   id;
    std::string                   summary;
    std::vector<RobotSpec>        robots;
    std::vector<MultiFault>       faults;
    std::vector<RobotExpectation> expected;
    int                           max_steps{120};
};

struct RobotOutcome {
    std::string                         robot_id;
    bool                                arrived{false};
    zg::domain::Verdict                 last_verdict{zg::domain::Verdict::INDETERMINATE};
    std::vector<zg::domain::ReasonCode> last_reasons;
    double                              x_m{0.0};
    double                              y_m{0.0};
    bool                                as_expected{false};
};

struct MultiRunResult {
    std::string                 scenario_id;
    std::vector<RobotOutcome>   robots;
    int64_t                     steps{0};
    bool                        all_as_expected{false};
};

[[nodiscard]] const std::vector<MultiScenario>& multi_scenarios();
/// nullptr when unknown.
[[nodiscard]] const MultiScenario* find_multi_scenario(const std::string& id);

/// Runs the scenario for at most `max_steps` steps (0 = the scenario's own).
[[nodiscard]] MultiRunResult run_multi_scenario(const MultiScenario& scenario, int max_steps = 0);

}  // namespace zg::simulator
