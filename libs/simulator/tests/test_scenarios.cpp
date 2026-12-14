// Simulator integration tests — verify all 5 acceptance scenarios using the
// new Simulator API and the 20×15 m demo hospital map.

#include <gtest/gtest.h>
#include "zg/simulator/simulator.hpp"
#include "zg/simulator/hospital_map.hpp"
#include "zg/simulator/scenario.hpp"
#include "zg/domain/enums.hpp"
#include "zg/policy/policy_config.hpp"

// ── Test-fixture helpers ──────────────────────────────────────────────────────

static zg::policy::PolicyConfig make_policy_config(
    const zg::simulator::HospitalMap& map)
{
    zg::policy::PolicyConfig cfg;
    cfg.schema_version                 = "1.0";
    cfg.policy_id                      = "demo-policy";
    cfg.policy_version                 = "1.0.0";
    cfg.simulation_only                = true;
    cfg.max_observation_age_ms         = 250;
    cfg.minimum_observation_confidence = 0.65;
    cfg.max_linear_speed_mps           = 0.6;
    cfg.protective_radius_m            = 1.2;
    cfg.default_on_stale_observation   = "INDETERMINATE";
    cfg.policy_hash                    = "sim-demo-policy-hash-v1";
    cfg.map_bounds                     = map.bounds;

    // Mirror map zones into policy zones
    for (const auto& zi : map.zones) {
        zg::policy::ZoneDefinition zd;
        zd.zone_id = zi.zone_id;
        zd.kind    = zi.kind;
        zd.boundary = zi.boundary;
        zd.authorized_mission_types = { "SUPPLY_DELIVERY" };
        cfg.zones.push_back(zd);
    }

    return cfg;
}

static zg::simulator::Simulator make_simulator() {
    auto map = zg::simulator::HospitalMap::create_demo_map();
    auto cfg = make_policy_config(map);
    return zg::simulator::Simulator(std::move(map), std::move(cfg));
}

// Return a default clear-corridor scenario config
static zg::simulator::ScenarioConfig clear_corridor_scenario() {
    zg::simulator::ScenarioConfig s;
    s.scenario_id            = "clear-corridor";
    s.description            = "Clear corridor, no obstacles";
    s.start_point_id         = "dispatch";
    s.destination_point_id   = "delivery-station";
    s.priority               = zg::domain::MissionPriority::NORMAL;
    s.expected_verdict        = zg::domain::Verdict::PERMIT;
    return s;
}

// ── Helpers ───────────────────────────────────────────────────────────────────

// Run at most max_steps steps; return the first non-PERMIT decision found,
// or the last decision if all are PERMIT.
static zg::domain::Verdict run_until_non_permit(
    zg::simulator::Simulator& sim, int max_steps = 60)
{
    zg::domain::Verdict last = zg::domain::Verdict::INDETERMINATE;
    for (int i = 0; i < max_steps; ++i) {
        sim.step();
        if (sim.state().last_decision.has_value()) {
            last = sim.state().last_decision->verdict;
            if (last != zg::domain::Verdict::PERMIT) return last;
        }
        if (sim.state().status == zg::simulator::SimStatus::COMPLETED) break;
    }
    return last;
}

// ── TEST 1: ClearCorridorPermits ─────────────────────────────────────────────

TEST(SimulatorScenarios, ClearCorridorPermits) {
    // scenario "clear-corridor": should eventually get PERMIT
    auto sim = make_simulator();
    ASSERT_TRUE(sim.load_scenario(clear_corridor_scenario()));

    // Run steps until we see a decision; a permit may come on step 2
    // (step 1 issues the permit, step 2 executes it)
    int permit_count = 0;
    for (int i = 0; i < 60; ++i) {
        sim.step();
        const auto& state = sim.state();
        if (state.last_decision.has_value()) {
            if (state.last_decision->verdict == zg::domain::Verdict::PERMIT) {
                ++permit_count;
                if (permit_count >= 2) break;  // seen issue + execute
            }
        }
        if (state.status == zg::simulator::SimStatus::COMPLETED) break;
    }

    ASSERT_TRUE(sim.state().last_decision.has_value());
    EXPECT_EQ(sim.state().last_decision->verdict, zg::domain::Verdict::PERMIT);
}

// ── TEST 2: PersonInjectionStopsRobot ────────────────────────────────────────

TEST(SimulatorScenarios, PersonInjectionStopsRobot) {
    // scenario starts clear, then inject person at midpoint
    // After injection step: decision.verdict == STOP_REQUESTED
    auto sim = make_simulator();
    ASSERT_TRUE(sim.load_scenario(clear_corridor_scenario()));

    // Run one step so we have a valid permit in registry
    sim.step();

    // Inject person directly in the robot's path (y=7.5, midpoint x≈10)
    sim.inject_person(2.5, 7.5);  // very close, within 0.5m of start

    // This step should detect person in protective envelope
    sim.step();
    ASSERT_TRUE(sim.state().last_decision.has_value());
    EXPECT_EQ(sim.state().last_decision->verdict, zg::domain::Verdict::STOP_REQUESTED);
}

// ── TEST 3: RestrictedZoneRejects ────────────────────────────────────────────

TEST(SimulatorScenarios, RestrictedZoneRejects) {
    // Route that crosses restricted-clinical polygon.
    // Start just outside the boundary (13.6, 2.5); first step toward
    // (17.0, 2.5) will cross x=14 (restricted zone boundary).
    auto sim = make_simulator();

    zg::simulator::ScenarioConfig s;
    s.scenario_id          = "restricted-zone";
    s.description          = "Path crosses restricted zone";
    s.start_point_id       = "pre-restricted";
    s.destination_point_id = "restricted-target";
    s.priority             = zg::domain::MissionPriority::NORMAL;
    s.expected_verdict     = zg::domain::Verdict::REJECT;

    ASSERT_TRUE(sim.load_scenario(s));

    // The very first step proposes a segment from (13.6, 2.5) → (14.1, 2.5)
    // which crosses the restricted zone boundary at x=14.
    sim.step();
    ASSERT_TRUE(sim.state().last_decision.has_value());
    EXPECT_EQ(sim.state().last_decision->verdict, zg::domain::Verdict::REJECT);
}

// ── TEST 4: StaleObservationIndeterminate ────────────────────────────────────

TEST(SimulatorScenarios, StaleObservationIndeterminate) {
    // Call make_observation_stale() before next step → INDETERMINATE
    auto sim = make_simulator();
    ASSERT_TRUE(sim.load_scenario(clear_corridor_scenario()));

    sim.make_observation_stale();
    sim.step();

    ASSERT_TRUE(sim.state().last_decision.has_value());
    EXPECT_EQ(sim.state().last_decision->verdict, zg::domain::Verdict::INDETERMINATE);
}

// ── TEST 5: EmergencyLatches ──────────────────────────────────────────────────

TEST(SimulatorScenarios, EmergencyLatches) {
    // trigger_emergency() then step → STOP_REQUESTED with EMERGENCY_LATCHED
    // permit_registry cleared
    auto sim = make_simulator();
    ASSERT_TRUE(sim.load_scenario(clear_corridor_scenario()));

    sim.trigger_emergency();
    sim.step();

    ASSERT_TRUE(sim.state().last_decision.has_value());
    const auto& decision = *sim.state().last_decision;
    EXPECT_EQ(decision.verdict, zg::domain::Verdict::STOP_REQUESTED);

    bool has_emergency_code = false;
    for (const auto& code : decision.reason_codes) {
        if (code == zg::domain::ReasonCode::EMERGENCY_LATCHED) {
            has_emergency_code = true;
            break;
        }
    }
    EXPECT_TRUE(has_emergency_code);
}

// ── TEST 6: SinglePermitGate ──────────────────────────────────────────────────

TEST(SimulatorScenarios, SinglePermitGate) {
    // Verify that the robot does NOT advance on the first PERMIT step.
    // On the first PERMIT verdict the registry is empty → store permit, no move.
    // Position must be unchanged after step 1.
    auto sim = make_simulator();
    ASSERT_TRUE(sim.load_scenario(clear_corridor_scenario()));

    const double x_before = sim.state().robot.x_m;
    const double y_before = sim.state().robot.y_m;

    // Step 1: evaluator returns PERMIT but no prior permit in registry
    sim.step();
    ASSERT_TRUE(sim.state().last_decision.has_value());
    EXPECT_EQ(sim.state().last_decision->verdict, zg::domain::Verdict::PERMIT);

    // Position must be UNCHANGED — permit was stored, not yet executed
    EXPECT_DOUBLE_EQ(sim.state().robot.x_m, x_before);
    EXPECT_DOUBLE_EQ(sim.state().robot.y_m, y_before);

    // Step 2: now the registry has the permit → position advances
    sim.step();
    ASSERT_TRUE(sim.state().last_decision.has_value());
    EXPECT_EQ(sim.state().last_decision->verdict, zg::domain::Verdict::PERMIT);
    // Position must have changed
    const bool moved = (sim.state().robot.x_m != x_before) ||
                       (sim.state().robot.y_m != y_before);
    EXPECT_TRUE(moved);
}
