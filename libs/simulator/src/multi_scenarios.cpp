#include "zg/simulator/multi_scenarios.hpp"

#include "zg/simulator/demo_setup.hpp"

#include <algorithm>

namespace zg::simulator {

using zg::domain::ReasonCode;

namespace {

const RobotSpec kRobot1{"robot-01", "dispatch", "delivery-station"};
const RobotSpec kRobot2{"robot-02", "dispatch-north", "delivery-north"};
const RobotSpec kRobot3{"robot-03", "dispatch-south", "delivery-south"};
const RobotSpec kRobot4{"robot-04", "dispatch-annex", "delivery-annex"};
const RobotSpec kRobot5{"robot-05", "dispatch-store", "delivery-store"};

}  // namespace

const std::vector<MultiScenario>& multi_scenarios() {
    static const std::vector<MultiScenario> all = {
        {"two-robots-clear", "two robots in parallel lanes: both PERMIT, both arrive",
         {kRobot1, kRobot2}, {},
         {{"robot-01", true, std::nullopt}, {"robot-02", true, std::nullopt}}, 120},

        {"two-robots-person", "a person steps into robot-02's lane: only robot-02 is stopped",
         {kRobot1, kRobot2}, {{4, "person", "", 6.0, 9.0}},
         {{"robot-01", true, std::nullopt},
          {"robot-02", false, ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE}}, 120},

        {"robot-estop", "emergency stop of robot-02 only: robot-01 keeps going",
         {kRobot1, kRobot2}, {{6, "emergency", "robot-02", 0.0, 0.0}},
         {{"robot-01", true, std::nullopt}, {"robot-02", false, ReasonCode::EMERGENCY_LATCHED}}, 120},

        {"head-on", "two robots head toward each other: each sees the other as an obstacle, nobody gives way",
         {kRobot1, {"robot-02", "delivery-station", "dispatch"}}, {},
         {{"robot-01", false, ReasonCode::OBSTACLE_IN_PROTECTIVE_ENVELOPE},
          {"robot-02", false, ReasonCode::OBSTACLE_IN_PROTECTIVE_ENVELOPE}}, 120},
        {"site-stop", "a site-wide STOP before step 6: every robot is stopped with SITE_STOP_ACTIVE",
         {kRobot1, kRobot2}, {{6, "site-stop", "", 0.0, 0.0}},
         {{"robot-01", false, ReasonCode::SITE_STOP_ACTIVE},
          {"robot-02", false, ReasonCode::SITE_STOP_ACTIVE}}, 120},
        {"estop-and-site-stop", "robot-02 is e-stopped, then a site-wide STOP, then a site clear: robot-02 stays latched, robot-01 resumes",
         {kRobot1, kRobot2},
         {{6, "emergency", "robot-02", 0.0, 0.0}, {10, "site-stop", "", 0.0, 0.0}, {20, "clear-site-stop", "", 0.0, 0.0}},
         {{"robot-01", true, std::nullopt}, {"robot-02", false, ReasonCode::EMERGENCY_LATCHED}}, 120},
        {"five-robots-three-stopped", "five robots in five lanes: a person and an obstacle obstruct three, the other two keep moving and arrive",
         {kRobot1, kRobot2, kRobot3, kRobot4, kRobot5},
         {{4, "person", "", 6.0, 9.75}, {4, "obstacle", "", 6.0, 12.0}},
         {{"robot-01", true, std::nullopt}, {"robot-03", true, std::nullopt},
          {"robot-02", false, ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE},
          {"robot-04", false, ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE},
          {"robot-05", false, ReasonCode::OBSTACLE_IN_PROTECTIVE_ENVELOPE}}, 120},
    };
    return all;
}

const MultiScenario* find_multi_scenario(const std::string& id) {
    for (const auto& s : multi_scenarios()) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

MultiRunResult run_multi_scenario(const MultiScenario& scenario, int max_steps) {
    auto map = HospitalMap::create_multi_robot_map();
    auto cfg = make_demo_policy_for(map);
    MultiSimulator sim(std::move(map), std::move(cfg));
    MultiRunResult result;
    result.scenario_id = scenario.id;
    for (const auto& r : scenario.robots) {
        if (!sim.add_robot(r)) return result;   // a scenario that cannot be set up is not "as expected"
    }
    const int limit = max_steps > 0 ? max_steps : scenario.max_steps;
    for (int step = 0; step < limit; ++step) {
        for (const auto& f : scenario.faults) {
            if (f.at_step != step) continue;
            if (f.kind == "person")               sim.inject_person(f.x_m, f.y_m);
            else if (f.kind == "obstacle")        sim.inject_obstacle(f.x_m, f.y_m);
            else if (f.kind == "emergency")       (void)sim.trigger_emergency(f.robot);
            else if (f.kind == "clear-emergency") (void)sim.clear_emergency(f.robot);
            else if (f.kind == "site-stop")       sim.trigger_site_stop();
            else if (f.kind == "clear-site-stop")      sim.clear_site_stop();
            else if (f.kind == "stale")           (void)sim.make_observation_stale(f.robot);
            else if (f.kind == "localization")    (void)sim.set_localization_invalid(f.robot);
        }
        if (!sim.step()) { ++result.steps; break; }
        ++result.steps;
    }
    result.all_as_expected  = true;
    for (const auto& id : sim.robot_ids()) {
        const Simulator* r = sim.robot(id);
        RobotOutcome o;
        o.robot_id     = id;
        o.arrived      = r->state().status == SimStatus::COMPLETED;
        o.last_verdict = r->state().last_decision ? r->state().last_decision->verdict
                                                  : zg::domain::Verdict::INDETERMINATE;
        o.last_reasons = sim.last_reasons(id);
        o.x_m          = r->state().robot.x_m;
        o.y_m          = r->state().robot.y_m;
        const auto want = std::find_if(scenario.expected.begin(), scenario.expected.end(),
                                       [&](const RobotExpectation& e) { return e.robot_id == id; });
        o.as_expected = want != scenario.expected.end() && want->arrives == o.arrived &&
                        (want->arrives || !want->stopped_by ||
                         std::find(o.last_reasons.begin(), o.last_reasons.end(), *want->stopped_by) !=
                             o.last_reasons.end());
        if (!o.as_expected) result.all_as_expected = false;
        result.robots.push_back(std::move(o));
    }
    if (result.robots.size() != scenario.expected.size()) result.all_as_expected = false;
    return result;
}

}  // namespace zg::simulator
