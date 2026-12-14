// End-to-end rules for the perception path:
//
//   vision Observation -> Simulator (EXTERNAL mode) -> PolicyEvaluator -> permit gate
//
// Vision output is only data.  These tests show the robot moves only when the
// policy permits, and that missing, stale, low-confidence or unhealthy
// perception never results in movement.
#include "zg/simulator/simulator.hpp"
#include "zg/vision/observation_builder.hpp"

#include <gtest/gtest.h>

using zg::domain::DetectionClass;
using zg::domain::ReasonCode;
using zg::domain::Verdict;
using zg::simulator::Simulator;

namespace {

zg::policy::PolicyConfig policy_for(const zg::simulator::HospitalMap& map) {
    zg::policy::PolicyConfig cfg;
    cfg.schema_version                 = "1.0";
    cfg.policy_id                      = "vision-test-policy";
    cfg.policy_version                 = "1.0.0";
    cfg.policy_hash                    = "vision-test-hash";
    cfg.max_observation_age_ms         = 250;
    cfg.minimum_observation_confidence = 0.65;
    cfg.max_linear_speed_mps           = 0.6;
    cfg.protective_radius_m            = 1.2;
    cfg.default_on_stale_observation   = "INDETERMINATE";
    cfg.map_bounds                     = map.bounds;
    for (const auto& zone : map.zones) {
        cfg.zones.push_back({zone.zone_id, zone.kind, zone.boundary, {"SUPPLY_DELIVERY"}});
    }
    return cfg;
}

zg::vision::Calibration corridor_calibration() {
    zg::vision::Calibration cal;
    cal.camera_id    = "cam";
    cal.image_width  = 400;
    cal.image_height = 100;
    cal.homography   = {0.05, 0, 0, 0, -0.05, 10, 0, 0, 1};
    cal.valid_region = {0, 5, 20, 10};
    return cal;
}

/// A simulator driving dispatch (2, 7.5) -> delivery (18, 7.5), fed by "vision".
class VisionDrivenSimulator : public ::testing::Test {
protected:
    VisionDrivenSimulator()
        : sim_(zg::simulator::HospitalMap::create_demo_map(),
               policy_for(zg::simulator::HospitalMap::create_demo_map())),
          builder_(corridor_calibration()) {
        zg::simulator::ScenarioConfig scenario;
        scenario.scenario_id          = "vision";
        scenario.start_point_id       = "dispatch";
        scenario.destination_point_id = "delivery-station";
        EXPECT_TRUE(sim_.load_scenario(scenario));
        sim_.set_observation_mode(Simulator::ObservationMode::EXTERNAL);
    }

    /// A frame as the camera would deliver it just before the next step.
    zg::vision::FrameDetections frame(double age_ms = 0.0) const {
        zg::vision::FrameDetections f;
        f.frame_index          = sim_.state().step_count;
        f.capture_timestamp_ns = sim_.state().sim_time_ns + Simulator::kStepDurationNs -
                                 static_cast<int64_t>(age_ms * 1e6);
        f.frame_ok             = true;
        f.frame_width          = 400;
        f.frame_height         = 100;
        return f;
    }

    /// Submit a frame, run one step, return the decision.
    zg::domain::Decision step_with(const zg::vision::FrameDetections& f) {
        sim_.submit_observation(builder_.build(f));
        sim_.step();
        return *sim_.state().last_decision;
    }

    double robot_x() const { return sim_.state().robot.x_m; }

    Simulator                       sim_;
    zg::vision::ObservationBuilder  builder_;
};

bool has_reason(const zg::domain::Decision& d, ReasonCode code) {
    for (auto r : d.reason_codes) if (r == code) return true;
    return false;
}

}  // namespace

TEST_F(VisionDrivenSimulator, ClearViewPermitsAndRobotMovesOnlyThroughPermitGate) {
    // Step 1: policy permits, the permit is stored, the robot has not moved yet.
    EXPECT_EQ(step_with(frame()).verdict, Verdict::PERMIT);
    EXPECT_DOUBLE_EQ(robot_x(), 2.0);
    // Step 2: the same action is re-proposed with a stored permit -> executed.
    EXPECT_EQ(step_with(frame()).verdict, Verdict::PERMIT);
    EXPECT_DOUBLE_EQ(robot_x(), 2.5);
}

TEST_F(VisionDrivenSimulator, PersonSeenOnPathStopsTheRobot) {
    auto f = frame();
    f.blobs.push_back({DetectionClass::PERSON, 52, 50, 12, 12, 0.9});   // (2.6 m, 7.5 m)
    const auto d = step_with(f);
    EXPECT_EQ(d.verdict, Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has_reason(d, ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE));
    EXPECT_DOUBLE_EQ(robot_x(), 2.0);
}

TEST_F(VisionDrivenSimulator, NoObservationSubmittedFailsClosed) {
    sim_.step();   // the adapter delivered nothing
    const auto& d = *sim_.state().last_decision;
    EXPECT_EQ(d.verdict, Verdict::INDETERMINATE);
    EXPECT_TRUE(has_reason(d, ReasonCode::OBSERVATION_MISSING));
    EXPECT_DOUBLE_EQ(robot_x(), 2.0);
}

TEST_F(VisionDrivenSimulator, StaleFrameFailsClosed) {
    const auto d = step_with(frame(/*age_ms=*/400));   // limit is 250 ms
    EXPECT_EQ(d.verdict, Verdict::INDETERMINATE);
    EXPECT_TRUE(has_reason(d, ReasonCode::OBSERVATION_STALE));
}

TEST_F(VisionDrivenSimulator, OccludedViewFailsClosed) {
    auto f = frame();
    f.occluded_fraction = 0.75;
    const auto d = step_with(f);
    EXPECT_EQ(d.verdict, Verdict::INDETERMINATE);
    EXPECT_TRUE(has_reason(d, ReasonCode::OBSERVATION_LOW_CONFIDENCE));
}

TEST_F(VisionDrivenSimulator, UndecodableFrameFailsClosed) {
    auto f = frame();
    f.frame_ok = false;
    const auto d = step_with(f);
    EXPECT_EQ(d.verdict, Verdict::INDETERMINATE);
    EXPECT_TRUE(has_reason(d, ReasonCode::OBSERVATION_MISSING));
}

TEST_F(VisionDrivenSimulator, ObservationsAreSingleUse) {
    // A permit followed by silence: the old "clear" frame must not be reused.
    EXPECT_EQ(step_with(frame()).verdict, Verdict::PERMIT);
    sim_.step();
    EXPECT_EQ(sim_.state().last_decision->verdict, Verdict::INDETERMINATE);
    EXPECT_DOUBLE_EQ(robot_x(), 2.0);
}
