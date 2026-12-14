// MultiSimulator: several robots on one map, each seen by the others as an
// obstacle, per-robot emergency stop, the site-wide STOP, bounded robot table.
#include <gtest/gtest.h>

#include "zg/domain/enums.hpp"
#include "zg/simulator/demo_setup.hpp"
#include "zg/simulator/multi_scenarios.hpp"
#include "zg/simulator/multi_simulator.hpp"

#include <algorithm>
#include <cmath>
#include <string>

using namespace zg::simulator;
using zg::domain::ReasonCode;
using zg::domain::Verdict;

namespace {

MultiSimulator make() {
    auto map = HospitalMap::create_multi_robot_map();
    auto cfg = make_demo_policy_for(map);
    return MultiSimulator(std::move(map), std::move(cfg));
}

const RobotSpec kLane1{"robot-01", "dispatch", "delivery-station"};
const RobotSpec kLane2{"robot-02", "dispatch-north", "delivery-north"};

void run(MultiSimulator& m, int steps) {
    for (int i = 0; i < steps; ++i) m.step();
}

Verdict verdict_of(const MultiSimulator& m, const std::string& id) {
    const auto* r = m.robot(id);
    EXPECT_NE(r, nullptr) << id;
    EXPECT_TRUE(r && r->state().last_decision.has_value());
    return r->state().last_decision->verdict;
}

bool has(const std::vector<ReasonCode>& v, ReasonCode c) {
    return std::find(v.begin(), v.end(), c) != v.end();
}

double dist(const MultiSimulator& m, const std::string& a, const std::string& b) {
    const auto& ra = m.robot(a)->state().robot;
    const auto& rb = m.robot(b)->state().robot;
    return std::hypot(ra.x_m - rb.x_m, ra.y_m - rb.y_m);
}

}  // namespace

TEST(MultiSimulator, RobotsAreDistinctAndEachHasItsOwnState) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    ASSERT_TRUE(m.add_robot(kLane2));
    EXPECT_EQ(m.robot_count(), 2u);
    EXPECT_EQ(m.robot("robot-01")->state().robot.robot_id.value, "robot-01");
    EXPECT_EQ(m.robot("robot-02")->state().robot.robot_id.value, "robot-02");
    EXPECT_DOUBLE_EQ(m.robot("robot-01")->state().robot.y_m, 7.5);
    EXPECT_DOUBLE_EQ(m.robot("robot-02")->state().robot.y_m, 9.0);
    EXPECT_EQ(m.robot("nobody"), nullptr);
}

TEST(MultiSimulator, TwoRobotsInParallelLanesBothArriveWithPermitsOnly) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    ASSERT_TRUE(m.add_robot(kLane2));
    for (int i = 0; i < 200 && m.step(); ++i) {
        for (const char* id : {"robot-01", "robot-02"}) {
            const auto v = verdict_of(m, id);
            EXPECT_EQ(v, Verdict::PERMIT) << id << " step " << i;
        }
    }
    EXPECT_EQ(m.robot("robot-01")->state().status, SimStatus::COMPLETED);
    EXPECT_EQ(m.robot("robot-02")->state().status, SimStatus::COMPLETED);
}

TEST(MultiSimulator, EachRobotSeesTheOthersAsAnObstacle) {
    auto m = make();
    ASSERT_TRUE(m.add_robot({"robot-01", "dispatch", "delivery-station"}));
    ASSERT_TRUE(m.add_robot({"robot-02", "delivery-station", "dispatch"}));   // head on, same lane
    run(m, 120);
    for (const char* id : {"robot-01", "robot-02"}) {
        EXPECT_EQ(verdict_of(m, id), Verdict::STOP_REQUESTED) << id;
        EXPECT_TRUE(has(m.last_reasons(id), ReasonCode::OBSTACLE_IN_PROTECTIVE_ENVELOPE)) << id;
        EXPECT_NE(m.robot(id)->state().status, SimStatus::COMPLETED) << id;
    }
    // They never met: the supervisor stopped both first.  (Both judge on the
    // other's position at the start of the step, so a gap can shrink by up to
    // one step of each robot before the stop.)
    EXPECT_GT(dist(m, "robot-01", "robot-02"), 0.5);
    EXPECT_LT(m.robot("robot-01")->state().robot.x_m, m.robot("robot-02")->state().robot.x_m);
}

TEST(MultiSimulator, NoCoordinationARobotNeverRerouteOrYields) {
    // Both robots stay on their own straight line (y does not change).
    auto m = make();
    ASSERT_TRUE(m.add_robot({"robot-01", "dispatch", "delivery-station"}));
    ASSERT_TRUE(m.add_robot({"robot-02", "delivery-station", "dispatch"}));
    run(m, 120);
    EXPECT_DOUBLE_EQ(m.robot("robot-01")->state().robot.y_m, 7.5);
    EXPECT_DOUBLE_EQ(m.robot("robot-02")->state().robot.y_m, 7.5);
}

TEST(MultiSimulator, APersonInOneLaneStopsOnlyThatRobot) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    ASSERT_TRUE(m.add_robot(kLane2));
    m.inject_person(10.0, 9.0);
    run(m, 100);
    EXPECT_EQ(verdict_of(m, "robot-02"), Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(m.last_reasons("robot-02"), ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE));
    EXPECT_EQ(m.robot("robot-01")->state().status, SimStatus::COMPLETED);
    EXPECT_NE(m.robot("robot-02")->state().status, SimStatus::COMPLETED);
}

TEST(MultiSimulator, EmergencyStopIsPerRobot) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    ASSERT_TRUE(m.add_robot(kLane2));
    run(m, 6);
    ASSERT_TRUE(m.trigger_emergency("robot-02"));
    const double stopped_x = m.robot("robot-02")->state().robot.x_m;
    run(m, 100);
    EXPECT_EQ(m.robot("robot-01")->state().status, SimStatus::COMPLETED);
    EXPECT_EQ(verdict_of(m, "robot-02"), Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(m.last_reasons("robot-02"), ReasonCode::EMERGENCY_LATCHED));
    EXPECT_DOUBLE_EQ(m.robot("robot-02")->state().robot.x_m, stopped_x) << "it did not move";
    ASSERT_TRUE(m.clear_emergency("robot-02"));
    run(m, 100);
    EXPECT_EQ(m.robot("robot-02")->state().status, SimStatus::COMPLETED);
}

TEST(MultiSimulator, ARobotAddedAfterAnEmergencyIsNotStopped) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    ASSERT_TRUE(m.trigger_emergency("robot-01"));
    ASSERT_TRUE(m.add_robot(kLane2));
    run(m, 100);
    EXPECT_EQ(m.robot("robot-02")->state().status, SimStatus::COMPLETED);
    EXPECT_NE(m.robot("robot-01")->state().status, SimStatus::COMPLETED);
    EXPECT_TRUE(m.emergency_latched("robot-01"));
    EXPECT_FALSE(m.emergency_latched("robot-02"));
}

TEST(MultiSimulator, StaleFrameAffectsOnlyThatRobotForOneStep) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    ASSERT_TRUE(m.add_robot(kLane2));
    run(m, 3);
    ASSERT_TRUE(m.make_observation_stale("robot-02"));
    m.step();
    EXPECT_EQ(verdict_of(m, "robot-02"), Verdict::INDETERMINATE);
    EXPECT_EQ(verdict_of(m, "robot-01"), Verdict::PERMIT);
    m.step();
    EXPECT_EQ(verdict_of(m, "robot-02"), Verdict::PERMIT);
}

TEST(MultiSimulator, LocalizationFaultIsPerRobot) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    ASSERT_TRUE(m.add_robot(kLane2));
    ASSERT_TRUE(m.set_localization_invalid("robot-02"));
    run(m, 5);
    EXPECT_EQ(verdict_of(m, "robot-02"), Verdict::REJECT);
    EXPECT_EQ(verdict_of(m, "robot-01"), Verdict::PERMIT);
}

TEST(MultiSimulator, UnknownRobotFaultsAreRefusedAndChangeNothing) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    EXPECT_FALSE(m.trigger_emergency("ghost"));
    EXPECT_FALSE(m.clear_emergency("ghost"));
    EXPECT_FALSE(m.make_observation_stale("ghost"));
    EXPECT_FALSE(m.set_localization_invalid("ghost"));
    EXPECT_FALSE(m.emergency_latched("ghost"));
    run(m, 100);
    EXPECT_EQ(m.robot("robot-01")->state().status, SimStatus::COMPLETED);
}

TEST(MultiSimulator, TableIsBounded) {
    auto m = make();
    for (std::size_t i = 0; i < MultiSimulator::kMaxRobots; ++i) {
        ASSERT_TRUE(m.add_robot({"r" + std::to_string(i), "dispatch", "delivery-station"})) << i;
    }
    EXPECT_FALSE(m.add_robot({"one-too-many", "dispatch", "delivery-station"}));
    EXPECT_EQ(m.robot_count(), MultiSimulator::kMaxRobots);
}

TEST(MultiSimulator, BadDuplicateAndUnknownPointAreRefused) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    EXPECT_FALSE(m.add_robot(kLane1)) << "duplicate id";
    EXPECT_FALSE(m.add_robot({"", "dispatch", "delivery-station"}));
    EXPECT_FALSE(m.add_robot({"bad id", "dispatch", "delivery-station"}));
    EXPECT_FALSE(m.add_robot({"x", "nowhere", "delivery-station"}));
    EXPECT_FALSE(m.add_robot({"y", "dispatch", "nowhere"}));
    EXPECT_EQ(m.robot_count(), 1u);
}

TEST(MultiSimulator, TheDemoMapIsUnchangedByTheMultiRobotMap) {
    EXPECT_EQ(HospitalMap::create_demo_map().named_points.size(), 4u);
    EXPECT_EQ(HospitalMap::create_multi_robot_map().named_points.size(), 12u) << "five lanes";
}

// ── Site-wide STOP ──────────────────────────────────────────────────────────

TEST(MultiSimulator, SiteStopStopsEveryRobotIncludingOneAddedLater) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    ASSERT_TRUE(m.add_robot(kLane2));
    run(m, 4);
    m.trigger_site_stop();
    EXPECT_TRUE(m.site_stop_active());
    ASSERT_TRUE(m.add_robot({"robot-03", "dispatch-south", "delivery-south"}));
    const double x1 = m.robot("robot-01")->state().robot.x_m;
    const double x3 = m.robot("robot-03")->state().robot.x_m;
    run(m, 20);
    for (const char* id : {"robot-01", "robot-02", "robot-03"}) {
        EXPECT_EQ(verdict_of(m, id), Verdict::STOP_REQUESTED) << id;
        EXPECT_TRUE(has(m.last_reasons(id), ReasonCode::SITE_STOP_ACTIVE)) << id;
        EXPECT_FALSE(m.emergency_latched(id)) << id << ": not a per-robot latch";
    }
    EXPECT_DOUBLE_EQ(m.robot("robot-01")->state().robot.x_m, x1) << "it did not move";
    EXPECT_DOUBLE_EQ(m.robot("robot-03")->state().robot.x_m, x3) << "the late robot did not move";
    m.clear_site_stop();
    run(m, 100);
    for (const char* id : {"robot-01", "robot-02", "robot-03"}) {
        EXPECT_EQ(m.robot(id)->state().status, SimStatus::COMPLETED) << id;
    }
}

TEST(MultiSimulator, SiteClearAndEmergencyClearAreIndependent) {
    auto m = make();
    ASSERT_TRUE(m.add_robot(kLane1));
    ASSERT_TRUE(m.add_robot(kLane2));
    run(m, 3);
    ASSERT_TRUE(m.trigger_emergency("robot-02"));
    m.trigger_site_stop();
    m.step();
    EXPECT_TRUE(has(m.last_reasons("robot-02"), ReasonCode::EMERGENCY_LATCHED));
    EXPECT_TRUE(has(m.last_reasons("robot-02"), ReasonCode::SITE_STOP_ACTIVE));
    // A per-robot clear does not lift the site-wide STOP ...
    ASSERT_TRUE(m.clear_emergency("robot-02"));
    m.step();
    EXPECT_EQ(verdict_of(m, "robot-02"), Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(m.last_reasons("robot-02"), ReasonCode::SITE_STOP_ACTIVE));
    // ... and a site clear does not clear a per-robot latch.
    ASSERT_TRUE(m.trigger_emergency("robot-02"));
    m.clear_site_stop();
    m.step();
    EXPECT_FALSE(m.site_stop_active());
    EXPECT_EQ(verdict_of(m, "robot-01"), Verdict::PERMIT);
    EXPECT_EQ(verdict_of(m, "robot-02"), Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(m.last_reasons("robot-02"), ReasonCode::EMERGENCY_LATCHED));
    EXPECT_FALSE(has(m.last_reasons("robot-02"), ReasonCode::SITE_STOP_ACTIVE));
    EXPECT_TRUE(m.emergency_latched("robot-02"));
}

TEST(MultiScenarios, SiteWideScenariosAreListed) {
    for (const char* id : {"site-stop", "estop-and-site-stop", "five-robots-three-stopped"}) {
        EXPECT_NE(find_multi_scenario(id), nullptr) << id;
    }
    const MultiScenario* site = find_multi_scenario("site-stop");
    ASSERT_NE(site, nullptr);
    for (const auto& e : site->expected) {
        EXPECT_FALSE(e.arrives) << e.robot_id;
        EXPECT_EQ(e.stopped_by, ReasonCode::SITE_STOP_ACTIVE) << e.robot_id;
    }
    EXPECT_EQ(find_multi_scenario("five-robots-three-stopped")->robots.size(), 5u);
}

// ── Named scenarios (zg-cli run-multi) ──────────────────────────────────────

TEST(MultiScenarios, EveryScenarioEndsAsExpectedForEachRobot) {
    ASSERT_GE(multi_scenarios().size(), 4u);
    for (const auto& s : multi_scenarios()) {
        const MultiRunResult r = run_multi_scenario(s);
        EXPECT_TRUE(r.all_as_expected) << s.id;
        EXPECT_EQ(r.robots.size(), s.robots.size()) << s.id;
        for (const auto& o : r.robots) EXPECT_TRUE(o.as_expected) << s.id << " " << o.robot_id;
    }
    EXPECT_EQ(find_multi_scenario("nope"), nullptr);
}

TEST(MultiScenarios, AnUnexpectedOutcomeIsReportedNotHidden) {
    MultiScenario s = *find_multi_scenario("two-robots-clear");
    s.expected[1].arrives = false;                 // wrong on purpose
    s.expected[1].stopped_by = ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE;
    const MultiRunResult r = run_multi_scenario(s);
    EXPECT_FALSE(r.all_as_expected);
    EXPECT_TRUE(r.robots[0].as_expected);
    EXPECT_FALSE(r.robots[1].as_expected);
}
