// Regression (cppcheck danglingLifetime): run_scenario() used to leave a
// callback installed that referenced its own local event vector, so any
// event after it returned wrote into destroyed memory.  Under ASan the
// second test below failed with stack-use-after-return / heap-use-after-free.
#include "zg/simulator/scenario_runner.hpp"

#include <gtest/gtest.h>

using zg::simulator::ScenarioEventRecord;
using zg::simulator::ScenarioRunner;

namespace {
ScenarioRunner make_runner() {
    return ScenarioRunner(zg::simulator::make_demo_hospital_map(), "hash", "1.0.0");
}
}  // namespace

TEST(ScenarioRunnerCallback, EventsAfterRunScenarioAreSafe) {
    auto runner = make_runner();
    const auto events = runner.run_scenario("person-in-path", 1);
    EXPECT_FALSE(events.empty());
    // These emit events after run_scenario() returned.
    runner.inject_person({4.0, 5.0});
    runner.inject_emergency();
    runner.reset();
    SUCCEED();
}

TEST(ScenarioRunnerCallback, CallerCallbackIsForwardedAndRestored) {
    auto runner = make_runner();
    int seen = 0;
    runner.set_event_callback([&seen](const ScenarioEventRecord&) { ++seen; });

    const auto events = runner.run_scenario("normal-delivery", 1);
    // +1: run_scenario() starts with reset(), whose RESET event is emitted
    // before the run starts capturing into `events`.
    EXPECT_EQ(seen, static_cast<int>(events.size()) + 1) << "events reach the caller during the run";

    const int before = seen;
    runner.inject_obstacle({6.0, 5.0});
    EXPECT_EQ(seen, before + 1) << "the caller's callback is back in place afterwards";
}
