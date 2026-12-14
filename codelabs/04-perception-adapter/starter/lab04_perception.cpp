// ---------------------------------------------------------------------------
// Lab 04 (STARTER) -- from camera pixels to a policy decision.  Complete camera_frame().
//
//   detector output (pixels)  --ObservationBuilder-->  Observation (metres)
//        --Simulator.submit_observation-->  policy + permit gate  -->  robot
//
// This program uses hand-written detector output (blobs in pixels), so it
// needs no camera and no image library.  Only the portable adapter in
// libs/vision is exercised: calibration and ObservationBuilder.
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"

#include "zg/simulator/demo_setup.hpp"
#include "zg/simulator/simulator.hpp"
#include "zg/vision/calibration.hpp"
#include "zg/vision/observation_builder.hpp"

#include <algorithm>
#include <cmath>

using namespace zg::domain;
using zg::simulator::Simulator;
using zg::vision::FrameDetections;
using zg::vision::ImageBlob;

namespace {

/// A simulator driving east along the corridor, fed only by our "camera".
Simulator make_vision_simulator() {
    auto map = zg::simulator::HospitalMap::create_demo_map();
    Simulator sim(map, zg::simulator::make_demo_policy_for(map));
    zg::simulator::ScenarioConfig scenario;
    scenario.scenario_id          = "lab04";
    scenario.start_point_id       = "dispatch";           // (2, 7.5)
    scenario.destination_point_id = "delivery-station";   // (18, 7.5)
    (void)sim.load_scenario(scenario);
    sim.set_observation_mode(Simulator::ObservationMode::EXTERNAL);
    return sim;
}

/// TODO (Step 2): build what the camera delivers just before the next step.
///   f.frame_index          = sim.state().step_count;
///   f.capture_timestamp_ns = sim.state().sim_time_ns + Simulator::kStepDurationNs - age_ms * 1'000'000;
///   f.frame_ok             = true;
///   f.frame_width          = 400;      // the size the calibration was made for
///   f.frame_height         = 100;
/// Hint: zg/vision/observation_builder.hpp explains each field of FrameDetections.
FrameDetections camera_frame(const Simulator& sim, int64_t age_ms = 0) {
    (void)sim; (void)age_ms;
    return FrameDetections{};   // an empty frame: frame_ok is false
}
std::string first_reason(const Decision& d) {
    return d.reason_codes.empty() ? "-" : std::string(to_string(d.reason_codes[0]));
}

}  // namespace

int main(int argc, char** argv) {
    lab::step("Step 1: load the documented calibration");
    std::string error;
    // On the host the file is found through ZG_SOURCE_DIR; on QNX pass its path as argv[1].
    const std::string calibration_path = argc > 1 ? argv[1] : ZG_SOURCE_DIR "/config/vision/corridor-camera.json";
    const auto calibration = zg::vision::load_calibration(calibration_path, &error);
    if (!lab::check("config/vision/corridor-camera.json is valid", calibration.has_value(), error)) {
        return lab::finish("LAB04");
    }
    const auto centre = calibration->image_to_map(240, 50);
    lab::check("pixel (240, 50) is map point (12, 7.5)",
               centre && std::abs(centre->x - 12.0) < 1e-9 && std::abs(centre->y - 7.5) < 1e-9);
    lab::check("pixels outside the image are refused", !calibration->image_to_map(450, 50));

    const zg::vision::ObservationBuilder builder(*calibration);

    lab::step("Step 2: normalize a detection");
    {
        Simulator sim = make_vision_simulator();
        FrameDetections f = camera_frame(sim);
        f.blobs.push_back(ImageBlob{DetectionClass::PERSON, 52, 50, 12, 12, 0.85});   // ~(2.6, 7.5)
        const Observation obs = builder.build(f);
        lab::check("one PERSON detection with map coordinates and confidence 0.85",
                   obs.detections.size() == 1 && obs.detections[0].map_x_m &&
                   std::abs(*obs.detections[0].map_x_m - 2.6) < 1e-9 &&
                   obs.detections[0].confidence == 0.85);
        lab::check("the observation comes from the perception adapter and keeps the capture time",
                   obs.source != ObservationSource::SIMULATOR &&
                   obs.capture_timestamp_ns == f.capture_timestamp_ns);

        sim.submit_observation(obs);
        sim.step();
        const auto& d = *sim.state().last_decision;
        lab::check("the policy stops the robot for that person",
                   d.verdict == Verdict::STOP_REQUESTED, first_reason(d));
    }

    lab::step("Step 3: unreliable perception never means 'clear'");
    struct Case { const char* what; int64_t age_ms; double occluded; bool frame_ok; bool submit; ReasonCode want; };
    const Case cases[] = {
        {"stale frame (400 ms old)", 400, 0.0, true, true, ReasonCode::OBSERVATION_STALE},
        {"camera 75 % occluded", 0, 0.75, true, true, ReasonCode::OBSERVATION_LOW_CONFIDENCE},
        {"frame could not be decoded", 0, 0.0, false, true, ReasonCode::OBSERVATION_MISSING},
        {"no frame delivered at all", 0, 0.0, true, false, ReasonCode::OBSERVATION_MISSING},
    };
    for (const auto& c : cases) {
        Simulator sim = make_vision_simulator();
        FrameDetections f = camera_frame(sim, c.age_ms);
        f.occluded_fraction = c.occluded;
        f.frame_ok          = c.frame_ok;
        if (c.submit) sim.submit_observation(builder.build(f));
        sim.step();
        const auto& d = *sim.state().last_decision;
        const bool reason_ok = std::find(d.reason_codes.begin(), d.reason_codes.end(), c.want) != d.reason_codes.end();
        lab::check(c.what, d.verdict == Verdict::INDETERMINATE && reason_ok,
                   std::string(to_string(d.verdict)) + " " + first_reason(d));
    }

    lab::step("Step 4: vision cannot move the robot by itself");
    {
        Simulator sim = make_vision_simulator();
        const double start_x = sim.state().robot.x_m;
        sim.submit_observation(builder.build(camera_frame(sim)));
        sim.step();   // PERMIT issued, permit stored, robot not moved yet
        const bool held = sim.state().robot.x_m == start_x;
        sim.submit_observation(builder.build(camera_frame(sim)));
        sim.step();   // the same action re-proposed with its permit -> executed
        lab::check("a clear frame only leads to movement through the permit gate (2 steps)",
                   held && sim.state().robot.x_m > start_x && sim.state().last_step_executed);
    }

    return lab::finish("LAB04");
}
