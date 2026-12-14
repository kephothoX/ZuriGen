#include "zg/simulator/multi_simulator.hpp"

#include <algorithm>

namespace zg::simulator {

namespace {

constexpr int64_t kStaleOffsetNs = 400'000'000LL;   // as in Simulator: older than the 250 ms limit

bool valid_id(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '-' || c == '_' || c == '.' || c == ':';
    });
}

}  // namespace

MultiSimulator::MultiSimulator(HospitalMap map, zg::policy::PolicyConfig policy_config)
    : map_(std::move(map)), policy_config_(std::move(policy_config)) {}

MultiSimulator::Entry* MultiSimulator::find(const std::string& id) {
    for (auto& e : robots_) {
        if (e.id == id) return &e;
    }
    return nullptr;
}

const MultiSimulator::Entry* MultiSimulator::find(const std::string& id) const {
    for (const auto& e : robots_) {
        if (e.id == id) return &e;
    }
    return nullptr;
}

bool MultiSimulator::add_robot(const RobotSpec& spec) {
    if (!valid_id(spec.robot_id) || find(spec.robot_id) != nullptr) return false;
    if (robots_.size() >= kMaxRobots) return false;
    Entry e;
    e.id  = spec.robot_id;
    e.sim = std::make_unique<Simulator>(map_, policy_config_);
    e.sim->set_robot_id(spec.robot_id);
    e.sim->set_observation_mode(Simulator::ObservationMode::EXTERNAL);

    ScenarioConfig sc;
    sc.scenario_id          = "multi-" + spec.robot_id;
    sc.description          = "robot " + spec.robot_id + " on a shared map";
    sc.start_point_id       = spec.start_point_id;
    sc.destination_point_id = spec.destination_point_id;
    if (!e.sim->load_scenario(sc)) return false;
    robots_.push_back(std::move(e));
    return true;
}

std::vector<std::string> MultiSimulator::robot_ids() const {
    std::vector<std::string> ids;
    for (const auto& e : robots_) ids.push_back(e.id);
    return ids;
}

const Simulator* MultiSimulator::robot(const std::string& robot_id) const {
    const Entry* e = find(robot_id);
    return e ? e->sim.get() : nullptr;
}

bool MultiSimulator::emergency_latched(const std::string& robot_id) const {
    const Entry* e = find(robot_id);
    return e != nullptr && e->emergency;
}

void MultiSimulator::inject_person(double x, double y) {
    Actor a;
    a.actor_id        = "actor-person-" + std::to_string(next_actor_id_++);
    a.detection_class = zg::domain::DetectionClass::PERSON;
    a.position        = {x, y};
    a.active          = true;
    actors_.push_back(std::move(a));
}

void MultiSimulator::inject_obstacle(double x, double y) {
    Actor a;
    a.actor_id        = "actor-obstacle-" + std::to_string(next_actor_id_++);
    a.detection_class = zg::domain::DetectionClass::STATIC_OBSTACLE;
    a.position        = {x, y};
    a.active          = true;
    actors_.push_back(std::move(a));
}

bool MultiSimulator::trigger_emergency(const std::string& robot_id) {
    Entry* e = find(robot_id);
    if (e == nullptr) return false;
    e->emergency = true;
    return true;
}

bool MultiSimulator::clear_emergency(const std::string& robot_id) {
    Entry* e = find(robot_id);
    if (e == nullptr) return false;
    e->emergency = false;
    return true;
}

bool MultiSimulator::make_observation_stale(const std::string& robot_id) {
    Entry* e = find(robot_id);
    if (e == nullptr) return false;
    e->stale_next = true;
    return true;
}

bool MultiSimulator::set_localization_invalid(const std::string& robot_id) {
    Entry* e = find(robot_id);
    if (e == nullptr) return false;
    e->sim->set_localization_invalid();
    return true;
}

void MultiSimulator::trigger_site_stop() {
    site_stop_ = true;
}
void MultiSimulator::clear_site_stop() {
    site_stop_ = false;   // per-robot emergency flags are not touched
}
void MultiSimulator::submit_observation_for(Entry& e) {
    // The robot is judged on what it would see: people and obstacles, and
    // every OTHER robot as a cart.  Timestamped for the step it is consumed by.
    const SimState& st = e.sim->state();
    zg::domain::Observation obs;
    obs.observation_id       = { "obs-" + e.id + "-" + std::to_string(st.step_count) };
    obs.source               = zg::domain::ObservationSource::SIMULATOR;
    obs.capture_timestamp_ns = st.sim_time_ns + Simulator::kStepDurationNs -
                               (e.stale_next ? kStaleOffsetNs : 0);
    obs.frame_sequence       = st.step_count;
    obs.sensor_healthy       = true;
    obs.confidence           = 0.95;
    e.stale_next = false;   // a stale frame lasts one step

    int64_t idx = 0;
    auto add = [&](zg::domain::DetectionClass cls, double x, double y) {
        zg::domain::Detection d;
        d.detection_id    = { "det-" + e.id + "-" + std::to_string(st.step_count) + "-" +
                              std::to_string(idx++) };
        d.detection_class = cls;
        d.map_x_m         = x;
        d.map_y_m         = y;
        d.confidence      = 0.95;
        obs.detections.push_back(std::move(d));
    };
    for (const auto& a : actors_) {
        if (a.active) add(a.detection_class, a.position.x, a.position.y);
    }
    for (const auto& other : robots_) {
        if (other.id == e.id) continue;
        const auto& r = other.sim->state().robot;
        add(zg::domain::DetectionClass::CART, r.x_m, r.y_m);
    }
    e.sim->submit_observation(std::move(obs));
}

bool MultiSimulator::step() {
    // Everyone sees the others where they were at the start of the step.
    // Positions are read while the observations are built, before any robot moves.
    for (auto& e : robots_) {
        if (e.sim->state().status == SimStatus::RUNNING) submit_observation_for(e);
    }
    bool any_running = false;
    for (auto& e : robots_) {
        if (e.sim->state().status != SimStatus::RUNNING) continue;
        // The robot's emergency flag is its own latch and nobody else's.
        if (e.emergency && !e.sim->state().emergency_active) e.sim->trigger_emergency();
        if (!e.emergency && e.sim->state().emergency_active) e.sim->clear_emergency();
        // The site-wide STOP reaches every robot, also one added after it was set.
        if (e.sim->state().site_stop_active != site_stop_) e.sim->set_site_stop(site_stop_);
        if (e.sim->step()) any_running = true;
    }
    ++step_count_;
    return any_running;
}

std::vector<zg::domain::ReasonCode> MultiSimulator::last_reasons(const std::string& robot_id) const {
    const Entry* e = find(robot_id);
    if (e == nullptr || !e->sim->state().last_decision) return {};
    return e->sim->state().last_decision->reason_codes;
}

}  // namespace zg::simulator
