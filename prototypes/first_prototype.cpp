// ---------------------------------------------------------------------------
// first_prototype.cpp -- a starting point for your own experiments.
//
// It drives the simulated delivery robot down the corridor, puts a person in
// its way part-way through, takes the person away again, and prints what the
// safety policy decided at every step.  Copy this file, change the script in
// main(), rebuild, and run:
//
//   cmake --build --preset host-release --target first_prototype
//   .\build\host-release\prototypes\first_prototype.exe
//
// SIMULATION ONLY -- nothing here can move a real robot.
// ---------------------------------------------------------------------------
#include "zg/simulator/demo_setup.hpp"
#include "zg/simulator/simulator.hpp"

#include <cstdio>
#include <string>

using zg::simulator::Simulator;

namespace {

/// Print one line describing the step that just ran.
void print_step(const Simulator& sim, double x_before) {
    const auto& state    = sim.state();
    const auto& decision = state.last_decision;
    if (!decision) return;
    const std::string reason =
        decision->reason_codes.empty() ? "-" : std::string(zg::domain::to_string(decision->reason_codes[0]));
    std::printf("step %3lld  %-15s %-32s robot x %5.2f%s\n",
                static_cast<long long>(state.step_count - 1),
                std::string(zg::domain::to_string(decision->verdict)).c_str(), reason.c_str(),
                state.robot.x_m, state.robot.x_m != x_before ? "  (moved)" : "");
}

void run_steps(Simulator& sim, int count) {
    for (int i = 0; i < count && sim.state().status == zg::simulator::SimStatus::RUNNING; ++i) {
        const double x_before = sim.state().robot.x_m;
        sim.step();
        print_step(sim, x_before);
    }
}

}  // namespace

int main() {
    // 1. The world: the 20 m x 15 m demo hospital and the demo safety policy.
    auto map = zg::simulator::HospitalMap::create_demo_map();
    Simulator sim(map, zg::simulator::make_demo_policy_for(map));

    // 2. The mission: from Dispatch (2, 7.5) to the Delivery Station (18, 7.5).
    zg::simulator::ScenarioConfig mission;
    mission.scenario_id          = "my-first-prototype";
    mission.start_point_id       = "dispatch";
    mission.destination_point_id = "delivery-station";
    if (!sim.load_scenario(mission)) {
        std::fprintf(stderr, "the map has no such start or destination point\n");
        return 1;
    }

    std::printf("*** SIMULATION ONLY ***\n");

    // 3. The script.  Change anything below.
    std::printf("-- a clear corridor\n");
    run_steps(sim, 8);

    std::printf("-- a person steps in 1 m ahead of the robot\n");
    sim.inject_person(sim.state().robot.x_m + 1.0, 7.5);
    run_steps(sim, 4);

    std::printf("-- an emergency stop, then an operator clears it\n");
    sim.trigger_emergency();
    run_steps(sim, 2);
    sim.clear_emergency();
    run_steps(sim, 2);   // still blocked: the person has not moved

    // Other things to try:
    //   sim.inject_obstacle(x, y);       a parked cart or bed
    //   sim.make_observation_stale();    the next camera frame arrives too late
    //   sim.set_localization_invalid();  the robot loses track of where it is
    //   sim.set_observation_mode(Simulator::ObservationMode::EXTERNAL) and
    //   sim.submit_observation(...)      feed your own perception data
    return 0;
}
