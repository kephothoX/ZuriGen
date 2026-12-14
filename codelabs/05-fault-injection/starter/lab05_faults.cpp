// ---------------------------------------------------------------------------
// Lab 05 (STARTER) -- fault injection and fail-closed behaviour.  Write step().
//
// For each fault: start from the clear-corridor baseline, drive a few
// steps, inject the fault, keep stepping, and prove two things:
//   1. the verdict is the expected non-PERMIT one with a stable reason code;
//   2. the robot does not move while the fault is active.
// Then reset through the logged operator action and replay the run to show
// the outcome is reproducible.
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"

#include "zg/simulator/demo_setup.hpp"
#include "zg/simulator/simulator.hpp"

#include <algorithm>
#include <functional>
#include <vector>

using namespace zg::domain;
using zg::simulator::Simulator;

namespace {

Simulator make_simulator() {
    auto map = zg::simulator::HospitalMap::create_demo_map();
    Simulator sim(map, zg::simulator::make_demo_policy_for(map));
    zg::simulator::ScenarioConfig s;
    s.scenario_id          = "lab05";
    s.start_point_id       = "dispatch";
    s.destination_point_id = "delivery-station";
    (void)sim.load_scenario(s);
    return sim;
}

struct StepResult {
    Verdict                 verdict;
    std::vector<ReasonCode> reasons;
    double                  x_before;
    double                  x_after;
};

/// TODO (Step 1): advance the simulator by one step and report what happened.
///   1. remember the robot's x before:      sim.state().robot.x_m
///   2. call sim.step()
///   3. read the decision of that step:     *sim.state().last_decision  (verdict, reason_codes)
///   4. return {verdict, reasons, x_before, x_after}
/// Every check below is built on this helper, so none of them can pass until you write it.
StepResult step(Simulator& sim) {
    (void)sim;
    return {Verdict::INDETERMINATE, {}, 0.0, 0.0};
}
struct Fault {
    const char*                     name;
    std::function<void(Simulator&)> inject;
    Verdict                         verdict;
    ReasonCode                      reason;
    int                             steps_affected;   ///< how long the fault lasts
};

}  // namespace

int main() {
    lab::step("Step 1: baseline -- the clear corridor is permitted");
    {
        Simulator sim = make_simulator();
        int permits = 0;
        for (int i = 0; i < 6; ++i) permits += step(sim).verdict == Verdict::PERMIT;
        lab::check("6 of 6 steps PERMIT and the robot advances",
                   permits == 6 && sim.state().robot.x_m > 2.0);
    }

    lab::step("Step 2: one fault at a time");
    const Fault faults[] = {
        {"person enters the protective envelope",
         [](Simulator& s) { s.inject_person(s.state().robot.x_m + 0.8, 7.5); },
         Verdict::STOP_REQUESTED, ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE, 5},
        {"obstacle on the path",
         [](Simulator& s) { s.inject_obstacle(s.state().robot.x_m + 0.8, 7.5); },
         Verdict::STOP_REQUESTED, ReasonCode::OBSTACLE_IN_PROTECTIVE_ENVELOPE, 5},
        {"observation becomes stale (one frame)",
         [](Simulator& s) { s.make_observation_stale(); },
         Verdict::INDETERMINATE, ReasonCode::OBSERVATION_STALE, 1},
        {"localization becomes invalid",
         [](Simulator& s) { s.set_localization_invalid(); },
         Verdict::REJECT, ReasonCode::LOCALIZATION_INVALID, 5},
        {"emergency stop asserted",
         [](Simulator& s) { s.trigger_emergency(); },
         Verdict::STOP_REQUESTED, ReasonCode::EMERGENCY_LATCHED, 5},
    };
    for (const auto& fault : faults) {
        Simulator sim = make_simulator();
        for (int i = 0; i < 4; ++i) (void)step(sim);   // drive a little first
        fault.inject(sim);

        bool all_expected = true, never_moved = true;
        for (int i = 0; i < fault.steps_affected; ++i) {
            const StepResult r = step(sim);
            all_expected &= r.verdict == fault.verdict &&
                            std::find(r.reasons.begin(), r.reasons.end(), fault.reason) != r.reasons.end();
            never_moved  &= r.x_after == r.x_before;
        }
        lab::check(fault.name, all_expected && never_moved,
                   std::string(to_string(fault.verdict)) + " " + std::string(to_string(fault.reason)) +
                   (never_moved ? ", robot held" : ", ROBOT MOVED"));

        // The simulator logs every fault: that log becomes evidence.
        const auto& log = sim.state().event_log;
        lab::check(std::string("  ...and the fault is in the event log"),
                   std::any_of(log.begin(), log.end(),
                               [](const std::string& e) { return e.rfind("FAULT:", 0) == 0; }));
    }

    lab::step("Step 3: the emergency latch needs an explicit operator reset");
    {
        Simulator sim = make_simulator();
        sim.trigger_emergency();
        bool held = true;
        for (int i = 0; i < 20; ++i) held &= step(sim).verdict == Verdict::STOP_REQUESTED;
        lab::check("20 steps later the latch still holds (it never times out)", held);
        sim.clear_emergency();   // the logged operator action
        const auto log = sim.state().event_log;
        lab::check("the operator reset is logged",
                   std::find(log.begin(), log.end(), "FAULT: emergency cleared") != log.end());
        lab::check("after the reset, movement is permitted again", step(sim).verdict == Verdict::PERMIT);
    }

    lab::step("Step 4: replay -- the same faults give the same decisions");
    auto run = [] {
        Simulator sim = make_simulator();
        std::vector<std::pair<Verdict, std::vector<ReasonCode>>> trace;
        for (int i = 0; i < 30; ++i) {
            if (i == 5)  sim.inject_person(5.0, 7.5);
            if (i == 12) sim.make_observation_stale();
            if (i == 20) sim.trigger_emergency();
            const StepResult r = step(sim);
            trace.emplace_back(r.verdict, r.reasons);
        }
        return trace;
    };
    lab::check("two runs with identical injections produce identical verdicts and reason codes",
               run() == run());

    return lab::finish("LAB05");
}
