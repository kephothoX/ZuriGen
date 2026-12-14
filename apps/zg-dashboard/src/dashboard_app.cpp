// ---------------------------------------------------------------------------
// dashboard_app.cpp
// ---------------------------------------------------------------------------
#include "dashboard_app.hpp"

#include "assets.hpp"
#include "json.hpp"

#include "zg/evidence/event.hpp"
#include "zg/evidence/replay.hpp"
#include "zg/evidence/verifier.hpp"
#include "zg/reporting/report_builder.hpp"
#include "zg/simulator/demo_setup.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace zg::dashboard {

namespace {

using zg::domain::to_string;
using zg::simulator::Simulator;

constexpr const char* kPolicyHash   = "demo-policy-v1";
constexpr const char* kComponentId  = "zg-dashboard";
constexpr const char* kVersion      = "1.0.0";
constexpr const char* kTargetLabel  = "HOST SIMULATION";

std::string iso_now() {
    const std::time_t t = std::time(nullptr);
    std::tm tm_utc{};
#ifdef _WIN32
    gmtime_s(&tm_utc, &t);
#else
    gmtime_r(&t, &tm_utc);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
    return buf;
}

std::string status_name(zg::simulator::SimStatus s) {
    switch (s) {
        case zg::simulator::SimStatus::NOT_STARTED: return "NOT_STARTED";
        case zg::simulator::SimStatus::RUNNING:     return "RUNNING";
        case zg::simulator::SimStatus::PAUSED:      return "PAUSED";
        case zg::simulator::SimStatus::COMPLETED:   return "COMPLETED";
        case zg::simulator::SimStatus::FAULTED:     return "FAULTED";
    }
    return "UNKNOWN";
}

std::string zone_kind_name(zg::policy::ZoneKind k) {
    switch (k) {
        case zg::policy::ZoneKind::PUBLIC:            return "PUBLIC";
        case zg::policy::ZoneKind::RESTRICTED:        return "RESTRICTED";
        case zg::policy::ZoneKind::TEMPORARY_CLOSURE: return "TEMPORARY_CLOSURE";
    }
    return "UNKNOWN";
}

std::string reasons_json(const std::vector<zg::domain::ReasonCode>& reasons) {
    JsonArray a;
    for (auto r : reasons) a.add(to_string(r));
    return a.str();
}

/// Strict number parsing for query parameters.
std::optional<double> parse_double(const std::map<std::string, std::string>& q, const char* key) {
    const auto it = q.find(key);
    if (it == q.end() || it->second.empty() || it->second.size() > 32) return std::nullopt;
    char* end = nullptr;
    const double v = std::strtod(it->second.c_str(), &end);
    if (end != it->second.c_str() + it->second.size() || !std::isfinite(v)) return std::nullopt;
    return v;
}

bool needs_position(const std::string& kind) { return kind == "person" || kind == "obstacle"; }

/// The site-wide STOP and its clear name no robot: they apply to every robot.
bool is_site_wide(const std::string& kind) { return kind == "site-stop" || kind == "clear-site-stop"; }

bool is_known_fault(const std::string& kind) {
    return kind == "person" || kind == "obstacle" || kind == "stale" || kind == "emergency" ||
           kind == "clear-emergency" || kind == "localization" || is_site_wide(kind);
}

/// Apply a fault to a simulator.  Shared by live sessions and replay so both
/// interpret an injection identically.
void apply_to(Simulator& sim, const std::string& kind, double x, double y) {
    if (kind == "person")               sim.inject_person(x, y);
    else if (kind == "obstacle")        sim.inject_obstacle(x, y);
    else if (kind == "stale")           sim.make_observation_stale();
    else if (kind == "emergency")       sim.trigger_emergency();
    else if (kind == "clear-emergency") sim.clear_emergency();
    else if (kind == "localization")    sim.set_localization_invalid();
    else if (kind == "site-stop")       sim.set_site_stop(true);
    else if (kind == "clear-site-stop") sim.set_site_stop(false);
}

/// Several-robot presets: a MultiSimulator on the multi-robot map.  nullptr if a robot cannot be set up.
std::unique_ptr<zg::simulator::MultiSimulator> make_multi_simulator(const ScenarioPreset& preset) {
    auto map   = zg::simulator::HospitalMap::create_multi_robot_map();
    auto multi = std::make_unique<zg::simulator::MultiSimulator>(
        map, zg::simulator::make_demo_policy_for(map, kPolicyHash));
    for (const auto& r : preset.robots) {
        if (!multi->add_robot({r.id, r.start_point, r.destination_point})) return nullptr;
    }
    return multi;
}

std::unique_ptr<Simulator> make_simulator(const ScenarioPreset& preset) {
    auto map = zg::simulator::HospitalMap::create_demo_map();
    auto sim = std::make_unique<Simulator>(map, zg::simulator::make_demo_policy_for(map, kPolicyHash));
    zg::simulator::ScenarioConfig cfg;
    cfg.scenario_id          = preset.id;
    cfg.description          = preset.description;
    cfg.start_point_id       = preset.start_point;
    cfg.destination_point_id = preset.destination_point;
    if (!sim->load_scenario(cfg)) return nullptr;
    return sim;
}

}  // namespace

// ---------------------------------------------------------------------------
// Presets
// ---------------------------------------------------------------------------

const std::vector<ScenarioPreset>& scenario_presets() {
    static const std::vector<ScenarioPreset> presets = {
        {"clear-corridor", "Clear corridor",
         "Deliver supplies from Dispatch to the Delivery Station along an empty corridor.",
         "Every step is PERMIT; the robot reaches the Delivery Station.",
         "dispatch", "delivery-station", {}},
        {"person-in-path", "Person in path",
         "A person steps into the corridor at (6, 7.5) before step 4.",
         "PERMIT until the next segment comes within 1.2 m of the person, then STOP_REQUESTED "
         "(PERSON_IN_PROTECTIVE_ENVELOPE) for as long as the person stays.",
         "dispatch", "delivery-station", {{4, "person", 6.0, 7.5}}},
        {"obstacle-in-path", "Obstacle in path",
         "A static obstacle appears at (8, 7.5) before step 4.",
         "STOP_REQUESTED (OBSTACLE_IN_PROTECTIVE_ENVELOPE) once the robot is close.",
         "dispatch", "delivery-station", {{4, "obstacle", 8.0, 7.5}}},
        {"restricted-zone", "Restricted zone",
         "The mission route leads into the restricted clinical zone.",
         "REJECT (RESTRICTED_ZONE_INTERSECTION + ZONE_UNAUTHORIZED); the robot never enters.",
         "pre-restricted", "restricted-target", {}},
        {"stale-perception", "Stale perception",
         "Before step 6 the camera delivers a frame 400 ms old (limit 250 ms).",
         "One INDETERMINATE step (OBSERVATION_STALE); movement resumes on fresh data.",
         "dispatch", "delivery-station", {{6, "stale", 0, 0}}},
        {"emergency-stop", "Emergency stop",
         "An emergency stop is asserted before step 6.",
         "STOP_REQUESTED (EMERGENCY_LATCHED) on every step until an operator clears the latch.",
         "dispatch", "delivery-station", {{6, "emergency", 0, 0}}},
        {"localization-fault", "Localization fault",
         "The robot loses localization before step 6.",
         "REJECT (LOCALIZATION_INVALID): the robot does not know where it is, so it may not move.",
         "dispatch", "delivery-station", {{6, "localization", 0, 0}}},
        // Several robots.  Each robot is judged on its own proposals; the others are
        // obstacles to it.  The supervisor does not coordinate or instruct anybody.
        // These mirror multi_drive_presets() in zg-drive (a test compares the lists).
        {"two-robots-clear", "Two robots, clear lanes",
         "robot-01 and robot-02 drive in parallel lanes. Each is judged on its own proposals.",
         "Both robots get PERMIT on every step and both arrive.",
         "", "", {},
         {{"robot-01", "dispatch", "delivery-station"}, {"robot-02", "dispatch-north", "delivery-north"}}},
        {"two-robots-person", "Two robots, person in one lane",
         "A person steps into robot-02's lane at (6, 9) before step 4.",
         "robot-02 gets STOP_REQUESTED (PERSON_IN_PROTECTIVE_ENVELOPE) and holds. robot-01 is not affected and arrives.",
         "", "", {{4, "person", 6.0, 9.0, ""}},
         {{"robot-01", "dispatch", "delivery-station"}, {"robot-02", "dispatch-north", "delivery-north"}}},
        {"robot-estop", "Emergency stop of one robot",
         "An emergency stop is asserted for robot-02 only, before step 6.",
         "robot-02 gets STOP_REQUESTED (EMERGENCY_LATCHED) until an operator clears it. robot-01 keeps going and arrives.",
         "", "", {{6, "emergency", 0.0, 0.0, "robot-02"}},
         {{"robot-01", "dispatch", "delivery-station"}, {"robot-02", "dispatch-north", "delivery-north"}}},
        {"head-on", "Two robots head-on",
         "robot-01 and robot-02 drive toward each other along the same corridor.",
         "Each robot sees the other as an obstacle and gets STOP_REQUESTED (OBSTACLE_IN_PROTECTIVE_ENVELOPE). "
         "Nobody gives way: the supervisor does not coordinate robots.",
         "", "", {},
         {{"robot-01", "dispatch", "delivery-station"}, {"robot-02", "delivery-station", "dispatch"}}},
        {"site-stop", "Site-wide STOP",
         "A site-wide STOP is asserted before step 6. It names no robot.",
         "Every robot gets STOP_REQUESTED (SITE_STOP_ACTIVE) and holds until an operator clears the site-wide STOP.",
         "", "", {{6, "site-stop", 0.0, 0.0, ""}},
         {{"robot-01", "dispatch", "delivery-station"}, {"robot-02", "dispatch-north", "delivery-north"}}},
        {"estop-and-site-stop", "E-stop, then site-wide STOP, then site clear",
         "robot-02 is e-stopped before step 6, a site-wide STOP follows before step 10, and the site-wide STOP is cleared before step 20.",
         "While both are set robot-02 has both reasons. After the site clear robot-01 resumes and arrives; robot-02 stays "
         "latched (EMERGENCY_LATCHED) because clearing the site-wide STOP never clears a robot's own e-stop.",
         "", "", {{6, "emergency", 0.0, 0.0, "robot-02"}, {10, "site-stop", 0.0, 0.0, ""}, {20, "clear-site-stop", 0.0, 0.0, ""}},
         {{"robot-01", "dispatch", "delivery-station"}, {"robot-02", "dispatch-north", "delivery-north"}}},
        {"five-robots-three-stopped", "Five robots, three obstructed",
         "Five robots in five lanes. A person at (6, 9.75) blocks two lanes and an obstacle at (6, 12) blocks a third.",
         "robot-02 and robot-04 get STOP_REQUESTED (PERSON_IN_PROTECTIVE_ENVELOPE), robot-05 gets STOP_REQUESTED "
         "(OBSTACLE_IN_PROTECTIVE_ENVELOPE). robot-01 and robot-03 are clear and arrive: only the obstructed robots stop.",
         "", "", {{4, "person", 6.0, 9.75, ""}, {4, "obstacle", 6.0, 12.0, ""}},
         {{"robot-01", "dispatch", "delivery-station"}, {"robot-02", "dispatch-north", "delivery-north"},
          {"robot-03", "dispatch-south", "delivery-south"}, {"robot-04", "dispatch-annex", "delivery-annex"},
          {"robot-05", "dispatch-store", "delivery-store"}}},
    };
    return presets;
}

// ---------------------------------------------------------------------------
// Session lifecycle
// ---------------------------------------------------------------------------

DashboardApp::DashboardApp(std::string evidence_dir, std::string codelabs_dir)
    : evidence_dir_(std::move(evidence_dir)), codelabs_dir_(std::move(codelabs_dir)) {
    std::error_code ec;
    std::filesystem::create_directories(evidence_dir_, ec);
    (void)start_session("clear-corridor");
}

// ── Access that hides whether the session has one robot or several ─────────

const zg::simulator::HospitalMap& DashboardApp::map() const {
    return multi_ ? multi_->map() : sim_->map();
}

const Simulator& DashboardApp::primary() const {
    return multi_ ? *multi_->robot(multi_->robot_ids().front()) : *sim_;
}

int64_t DashboardApp::step_count() const {
    return multi_ ? multi_->step_count() : sim_->state().step_count;
}

/// A session is running while any of its robots is.
bool DashboardApp::running() const {
    if (!multi_) return sim_->state().status == zg::simulator::SimStatus::RUNNING;
    for (const auto& id : multi_->robot_ids()) {
        if (multi_->robot(id)->state().status == zg::simulator::SimStatus::RUNNING) return true;
    }
    return false;
}

bool DashboardApp::start_session(const std::string& preset_id) {
    const ScenarioPreset* preset = nullptr;
    for (const auto& p : scenario_presets()) {
        if (p.id == preset_id) preset = &p;
    }
    if (preset == nullptr) return false;
    std::unique_ptr<Simulator> sim;
    std::unique_ptr<zg::simulator::MultiSimulator> multi;
    if (preset->robots.empty()) {
        sim = make_simulator(*preset);
        if (!sim) return false;
    } else {
        multi = make_multi_simulator(*preset);
        if (!multi) return false;
    }

    preset_ = preset;
    sim_    = std::move(sim);
    multi_  = std::move(multi);
    snapshots_.clear();
    injections_.clear();
    decisions_.clear();
    const std::size_t robots = multi_ ? multi_->robot_count() : 1;
    log_cursor_.assign(robots, 0);
    last_snapshot_log_start_.assign(robots, 0);
    evidence_counter_ = 0;
    ++session_counter_;

    // A fresh, append-only evidence file per session.
    if (writer_) writer_->close();
    evidence_path_ = (std::filesystem::path(evidence_dir_) /
                      ("zg-dashboard-" + std::to_string(std::time(nullptr)) + "-s" +
                       std::to_string(session_counter_) + "-" + preset->id + ".jsonl")).string();
    writer_ = std::make_unique<zg::evidence::EvidenceWriter>(evidence_path_);
    JsonObject reset;
    reset.add("scenario", preset->id).add("description", preset->description);
    if (multi_) {
        JsonArray ids;
        for (const auto& id : multi_->robot_ids()) ids.add(id);
        reset.raw("robots", ids.str());
    }
    append_evidence(zg::evidence::EventKind::RESET, reset.str(), primary(), primary().robot_id());

    record_snapshot();   // snapshot 0 = state before the first step
    return true;
}

std::string DashboardApp::step(int64_t count) {
    if (count < 1 || count > kMaxStepsPerRequest) {
        return "count must be between 1 and " + std::to_string(kMaxStepsPerRequest);
    }
    for (int64_t i = 0; i < count; ++i) {
        if (!running()) break;   // finished: not an error
        if (step_count() >= kMaxStepsPerSession) {
            return "session step limit reached (" + std::to_string(kMaxStepsPerSession) + ")";
        }
        if (multi_) {
            if (auto err = step_multi(); !err.empty()) return err;
            continue;
        }

        const auto& state = sim_->state();
        // Scenario-scripted faults due before this step.
        for (const auto& fault : preset_->faults) {
            if (fault.at_step == state.step_count) {
                (void)apply_injection(fault.kind, fault.x_m, fault.y_m, "scenario", fault.robot);
            }
        }

        sim_->step();

        const auto& after = sim_->state();
        if (!after.last_decision) return "internal error: step produced no decision";
        const auto& decision = *after.last_decision;
        decisions_.push_back({after.step_count - 1, "", decision.verdict, decision.reason_codes});

        // One DECISION evidence record per step; append_evidence() copies the
        // verdict, reason codes and IDs from the simulator's last decision.
        append_evidence(zg::evidence::EventKind::DECISION,
                        JsonObject().add("step", after.step_count - 1)
                                    .add("robot_x_m", after.robot.x_m)
                                    .add("robot_y_m", after.robot.y_m)
                                    .add("executed", after.last_step_executed).str(),
                        *sim_, after.robot.robot_id.value);
        record_snapshot();
    }
    return {};
}

/// One step of a several-robot session: every robot that is still running
/// proposes and is judged on its own; each gets its own DECISION record.
std::string DashboardApp::step_multi() {
    const int64_t at = multi_->step_count();
    for (const auto& fault : preset_->faults) {
        if (fault.at_step == at) {
            (void)apply_injection(fault.kind, fault.x_m, fault.y_m, "scenario", fault.robot);
        }
    }
    std::vector<std::string> stepping;
    for (const auto& id : multi_->robot_ids()) {
        if (multi_->robot(id)->state().status == zg::simulator::SimStatus::RUNNING) stepping.push_back(id);
    }
    multi_->step();
    for (const auto& id : stepping) {
        const Simulator& sim = *multi_->robot(id);
        const auto& after = sim.state();
        if (!after.last_decision) return "internal error: step produced no decision for " + id;
        decisions_.push_back({at, id, after.last_decision->verdict, after.last_decision->reason_codes});
        append_evidence(zg::evidence::EventKind::DECISION,
                        JsonObject().add("step", at)
                                    .add("robot_x_m", after.robot.x_m)
                                    .add("robot_y_m", after.robot.y_m)
                                    .add("executed", after.last_step_executed).str(),
                        sim, id);
    }
    record_snapshot();
    return {};
}

std::string DashboardApp::inject(const std::string& kind, double x, double y, const std::string& robot) {
    return apply_injection(kind, x, y, "operator", robot);
}

std::string DashboardApp::apply_injection(const std::string& kind, double x, double y,
                                          const std::string& origin, const std::string& robot) {
    if (!is_known_fault(kind)) return "unknown fault kind '" + kind + "'";
    if (needs_position(kind)) {
        const auto& b = map().bounds;
        if (!std::isfinite(x) || !std::isfinite(y) || x < b.min_x || x > b.max_x ||
            y < b.min_y || y > b.max_y) {
            return "position must be inside the map";
        }
    }
    // A person or obstacle is part of the world; every other fault belongs to one robot.
    std::string target;
    if (is_site_wide(kind)) {
        if (!robot.empty()) return "the site-wide STOP names no robot: leave robot empty";
    } else if (!needs_position(kind)) {
        if (multi_) {
            if (robot.empty()) return "robot is required: this session has several robots";
            if (multi_->robot(robot) == nullptr) return "unknown robot";
        } else if (!robot.empty() && robot != sim_->robot_id()) {
            return "unknown robot";
        }
        target = multi_ ? robot : sim_->robot_id();
    }
    if (!multi_) {
        apply_to(*sim_, kind, x, y);
    } else if (kind == "person") {
        multi_->inject_person(x, y);
    } else if (kind == "obstacle") {
        multi_->inject_obstacle(x, y);
    } else if (kind == "emergency") {
        (void)multi_->trigger_emergency(target);
    } else if (kind == "clear-emergency") {
        (void)multi_->clear_emergency(target);
    } else if (kind == "stale") {
        (void)multi_->make_observation_stale(target);
    } else if (kind == "localization") {
        (void)multi_->set_localization_invalid(target);
    } else if (kind == "site-stop") {
        multi_->trigger_site_stop();
    } else if (kind == "clear-site-stop") {
        multi_->clear_site_stop();
    }
    injections_.push_back({step_count(), kind, x, y, origin, target});
    append_evidence(zg::evidence::EventKind::FAULT_INJECTION,
                    JsonObject().add("kind", kind).add("x_m", x).add("y_m", y)
                                .add("origin", origin)
                                .add("robot", target)
                                .add("before_step", step_count()).str(),
                    primary(), target.empty() ? primary().robot_id() : target);

    // Show the injection in the current snapshot without advancing time:
    // rebuild it, re-reading the event logs from where that snapshot began.
    if (!snapshots_.empty()) {
        snapshots_.pop_back();
        log_cursor_ = last_snapshot_log_start_;
    }
    record_snapshot();
    return {};
}

// ---------------------------------------------------------------------------
// Evidence
// ---------------------------------------------------------------------------

void DashboardApp::append_evidence(zg::evidence::EventKind kind, const std::string& payload_json,
                                   const Simulator& sim, const std::string& robot_id) {
    const auto& state = sim.state();
    const int64_t time_ns = multi_ ? multi_->step_count() * Simulator::kStepDurationNs : state.sim_time_ns;
    zg::evidence::EvidenceEvent ev;
    ev.schema_version         = "1.0";
    ev.event_id               = "dash-s" + std::to_string(session_counter_) + "-" +
                                std::to_string(++evidence_counter_);
    ev.kind                   = kind;
    ev.monotonic_timestamp_ns = std::max<int64_t>(1, time_ns);   // 0 means "unset"
    ev.wall_clock_iso         = iso_now();
    ev.component_id           = kComponentId;
    ev.component_version      = kVersion;
    ev.robot_id               = robot_id;
    if (state.mission) ev.mission_id = state.mission->mission_id.value;
    ev.policy_version         = "1.0.0";
    ev.policy_hash            = kPolicyHash;
    if (kind == zg::evidence::EventKind::DECISION && state.last_decision) {
        ev.action_id    = state.last_decision->action_id.value;
        ev.decision_id  = state.last_decision->decision_id.value;
        ev.verdict      = state.last_decision->verdict;
        ev.reason_codes = state.last_decision->reason_codes;
    }
    ev.payload_json = payload_json;
    (void)writer_->append(std::move(ev));
}

// ---------------------------------------------------------------------------
// Snapshots
// ---------------------------------------------------------------------------

void DashboardApp::collect_events(const Simulator& sim, std::size_t index, const std::string& prefix,
                                  std::vector<std::string>& out) {
    const auto& log = sim.state().event_log;
    for (; log_cursor_[index] < log.size(); ++log_cursor_[index]) out.push_back(prefix + log[log_cursor_[index]]);
}

namespace {

std::string observations_json(const zg::simulator::SimState& s) {
    JsonArray observations;
    for (const auto& o : s.observations) {
        observations.raw(JsonObject()
            .add("id", o.observation_id.value)
            .add("source", to_string(o.source))
            .add("age_ms", static_cast<double>(o.age_ns(s.sim_time_ns)) / 1e6)
            .add("confidence", o.confidence)
            .add("healthy", o.sensor_healthy)
            .add("detections", o.detections.size()).str());
    }
    return observations.str();
}

std::string decision_json(const zg::simulator::SimState& s) {
    if (!s.last_decision) return "null";
    const auto& d = *s.last_decision;
    JsonObject obj;
    obj.add("verdict", to_string(d.verdict))
       .raw("reasons", reasons_json(d.reason_codes))
       .add("explanation", d.plain_explanation)
       .add("action_id", d.action_id.value)
       .add("decision_id", d.decision_id.value)
       .add("sequence", d.sequence)
       .add("executed", s.last_step_executed);
    if (s.last_action) {
        const auto& a = *s.last_action;
        obj.raw("segment", JsonArray().add(a.start_x_m).add(a.start_y_m)
                                      .add(a.end_x_m).add(a.end_y_m).str());
    }
    return obj.str();
}

std::string robot_state_json(const zg::simulator::SimState& s, const std::string& id, bool emergency) {
    return JsonObject()
        .add("id", id)
        .add("x", s.robot.x_m).add("y", s.robot.y_m)
        .add("heading_rad", s.robot.heading_rad)
        .add("mode", to_string(s.robot.mode))
        .add("localization_valid", s.robot.localization_valid)
        .add("emergency", emergency).str();
}

}  // namespace

void DashboardApp::record_snapshot() {
    const auto policy_limits = zg::simulator::make_demo_policy_for(map());
    last_snapshot_log_start_ = log_cursor_;

    const std::vector<std::string> ids = multi_ ? multi_->robot_ids()
                                                : std::vector<std::string>{sim_->robot_id()};
    JsonArray robots;
    std::vector<std::string> event_lines;
    std::string first_robot, first_observations, first_decision;
    zg::simulator::SimStatus worst = zg::simulator::SimStatus::COMPLETED;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const Simulator& sim = multi_ ? *multi_->robot(ids[i]) : *sim_;
        const auto& s = sim.state();
        const bool emergency = multi_ ? multi_->emergency_latched(ids[i]) : s.emergency_active;
        const std::string robot = robot_state_json(s, ids[i], emergency);
        const std::string observations = observations_json(s);
        const std::string decision = decision_json(s);
        robots.raw(JsonObject().add("id", ids[i]).add("status", status_name(s.status))
                               .raw("robot", robot).raw("observations", observations)
                               .raw("decision", decision).str());
        if (i == 0) { first_robot = robot; first_observations = observations; first_decision = decision; }
        if (s.status == zg::simulator::SimStatus::RUNNING) worst = zg::simulator::SimStatus::RUNNING;
        else if (s.status == zg::simulator::SimStatus::FAULTED &&
                 worst != zg::simulator::SimStatus::RUNNING) worst = zg::simulator::SimStatus::FAULTED;
        collect_events(sim, i, multi_ ? "[" + ids[i] + "] " : "", event_lines);
    }

    JsonArray actors;
    const auto& shown = multi_ ? multi_->actors() : sim_->state().actors;
    for (const auto& a : shown) {
        if (!a.active) continue;
        actors.raw(JsonObject().add("id", a.actor_id)
                               .add("class", to_string(a.detection_class))
                               .add("x", a.position.x).add("y", a.position.y).str());
    }
    JsonArray events;
    for (const auto& line : event_lines) events.add(line);

    const auto status = multi_ ? worst : sim_->state().status;
    const bool site_stop = multi_ ? multi_->site_stop_active() : sim_->state().site_stop_active;
    // The first robot's decision, robot and observations stay at the top level
    // (a one-robot snapshot is unchanged); "robots" lists every robot.
    snapshots_.push_back(JsonObject()
        .add("step", step_count())
        .add("sim_time_ms", multi_ ? static_cast<double>(multi_->step_count() * Simulator::kStepDurationNs) / 1e6
                                   : static_cast<double>(sim_->state().sim_time_ns) / 1e6)
        .add("status", status_name(status))
        .raw("robot", first_robot)
        .raw("robots", robots.str())
        .add("site_stop", site_stop)
        .raw("actors", actors.str())
        .raw("observations", first_observations)
        .raw("decision", first_decision)
        .raw("limits", JsonObject()
            .add("max_observation_age_ms", policy_limits.max_observation_age_ms)
            .add("min_confidence", policy_limits.minimum_observation_confidence)
            .add("protective_radius_m", policy_limits.protective_radius_m).str())
        .raw("events", events.str())
        .str());
}
std::string DashboardApp::state_json() const {
    JsonArray injections;
    for (const auto& i : injections_) {
        injections.raw(JsonObject().add("before_step", i.at_step).add("kind", i.kind)
                                   .add("x", i.x_m).add("y", i.y_m).add("origin", i.origin)
                                   .add("robot", i.robot).str());
    }
    return JsonObject()
        .raw("session", JsonObject()
            .add("id", session_counter_)
            .add("preset", preset_->id)
            .add("evidence_file", std::filesystem::path(evidence_path_).filename().string())
            .add("steps", step_count())
            .add("robots", multi_ ? multi_->robot_count() : std::size_t{1})
            .add("max_steps", kMaxStepsPerSession)
            .raw("injections", injections.str()).str())
        .raw("snapshot", snapshots_.back())
        .str();
}

std::string DashboardApp::history_json() const {
    JsonArray a;
    for (const auto& s : snapshots_) a.raw(s);
    return JsonObject().raw("snapshots", a.str()).str();
}

std::string DashboardApp::meta_json() const {
    const auto& map = this->map();

    JsonArray zones;
    for (const auto& z : map.zones) {
        JsonArray polygon;
        for (const auto& v : z.boundary.vertices) polygon.raw(JsonArray().add(v.x).add(v.y).str());
        zones.raw(JsonObject().add("id", z.zone_id.value).add("name", z.display_name)
                              .add("kind", zone_kind_name(z.kind))
                              .raw("polygon", polygon.str()).str());
    }
    JsonArray points;
    for (const auto& p : map.named_points) {
        points.raw(JsonObject().add("id", p.point_id).add("name", p.display_name)
                               .add("x", p.position.x).add("y", p.position.y).str());
    }
    JsonArray presets;
    for (const auto& p : scenario_presets()) {
        JsonArray robot_ids;
        for (const auto& r : p.robots) robot_ids.add(r.id);
        presets.raw(JsonObject().add("id", p.id).add("title", p.title)
                                .add("description", p.description).add("expected", p.expected)
                                .raw("robots", robot_ids.str()).str());
    }
    const auto policy = zg::simulator::make_demo_policy_for(map, kPolicyHash);

    return JsonObject()
        .add("banner", "SIMULATION \xE2\x80\x94 NO PHYSICAL ROBOT CONTROL")
        .add("target", kTargetLabel)
        .add("version", kVersion)
        .raw("map", JsonObject()
            .add("id", map.map_id)
            .raw("bounds", JsonArray().add(map.bounds.min_x).add(map.bounds.min_y)
                                      .add(map.bounds.max_x).add(map.bounds.max_y).str())
            .raw("zones", zones.str())
            .raw("points", points.str()).str())
        .raw("policy", JsonObject()
            .add("id", policy.policy_id).add("version", policy.policy_version)
            .add("hash", policy.policy_hash)
            .add("max_observation_age_ms", policy.max_observation_age_ms)
            .add("min_confidence", policy.minimum_observation_confidence)
            .add("max_speed_mps", policy.max_linear_speed_mps)
            .add("protective_radius_m", policy.protective_radius_m).str())
        .raw("presets", presets.str())
        .str();
}

std::string DashboardApp::verify_json() const {
    const auto r = zg::evidence::EvidenceVerifier().verify(evidence_path_);
    JsonObject o;
    o.add("intact", r.chain_intact).add("total_events", r.total_events);
    if (!r.chain_intact) {
        o.add("first_invalid_index", r.first_invalid_index)
         .add("first_invalid_event", r.first_invalid_event_id)
         .add("error", r.error_description);
    }
    return o.str();
}

/// Several-robot replay: a fresh MultiSimulator, the recorded injections re-applied
/// at the same steps, and every robot's verdict and reasons compared at every step.
std::string DashboardApp::replay_multi_json() const {
    auto replay = make_multi_simulator(*preset_);
    if (!replay) return JsonObject().add("match", false).add("first_mismatch", "replay could not load the scenario").str();
    std::size_t compared = 0;
    std::string mismatch;
    std::size_t next = 0;   // decisions_ is ordered by step, then by robot
    for (int64_t i = 0; i < multi_->step_count() && mismatch.empty(); ++i) {
        for (const auto& inj : injections_) {
            if (inj.at_step != i) continue;
            if (inj.kind == "person")               replay->inject_person(inj.x_m, inj.y_m);
            else if (inj.kind == "obstacle")        replay->inject_obstacle(inj.x_m, inj.y_m);
            else if (inj.kind == "emergency")       (void)replay->trigger_emergency(inj.robot);
            else if (inj.kind == "clear-emergency") (void)replay->clear_emergency(inj.robot);
            else if (inj.kind == "stale")           (void)replay->make_observation_stale(inj.robot);
            else if (inj.kind == "localization")    (void)replay->set_localization_invalid(inj.robot);
            else if (inj.kind == "site-stop")       replay->trigger_site_stop();
            else if (inj.kind == "clear-site-stop") replay->clear_site_stop();
        }
        // snapshots_[i] is the state just before step i, injections included: it records
        // whether the site-wide STOP was in force.
        if (static_cast<std::size_t>(i) < snapshots_.size()) {
            const bool recorded = snapshots_[static_cast<std::size_t>(i)].find("\"site_stop\":true") != std::string::npos;
            if (recorded != replay->site_stop_active()) {
                mismatch = "step " + std::to_string(i) + ": recorded site_stop " + (recorded ? "true" : "false") +
                           ", replay " + (replay->site_stop_active() ? "true" : "false");
                break;
            }
        }
        replay->step();
        for (; next < decisions_.size() && decisions_[next].step == i; ++next) {
            const auto& want = decisions_[next];
            const auto* robot = replay->robot(want.robot);
            if (robot == nullptr || !robot->state().last_decision) {
                mismatch = "step " + std::to_string(i) + ": replay produced no decision for " + want.robot;
                break;
            }
            const auto& d = *robot->state().last_decision;
            if (d.verdict != want.verdict || d.reason_codes != want.reasons) {
                mismatch = "step " + std::to_string(i) + " " + want.robot + ": recorded " +
                           std::string(to_string(want.verdict)) + ", replay " + std::string(to_string(d.verdict));
                break;
            }
            ++compared;
        }
    }
    JsonObject o;
    o.add("match", mismatch.empty()).add("compared_steps", compared)
     .add("injections_replayed", injections_.size());
    if (!mismatch.empty()) o.add("first_mismatch", mismatch);
    return o.str();
}

std::string DashboardApp::replay_json() const {
    if (multi_) return replay_multi_json();
    auto replay = make_simulator(*preset_);
    if (!replay) return JsonObject().add("match", false).add("first_mismatch", "replay could not load the scenario").str();
    std::size_t compared = 0;
    std::string mismatch;
    for (std::size_t i = 0; i < decisions_.size() && mismatch.empty(); ++i) {
        const auto step_index = static_cast<int64_t>(i);
        for (const auto& inj : injections_) {
            if (inj.at_step == step_index) apply_to(*replay, inj.kind, inj.x_m, inj.y_m);
        }
        // The recorded run took this step; if the replay has already stopped
        // (e.g. it reached the destination sooner) the two runs diverged.
        if (replay->state().status != zg::simulator::SimStatus::RUNNING) {
            mismatch = "step " + std::to_string(i) + ": replay had already ended";
            break;
        }
        replay->step();
        if (!replay->state().last_decision) {
            mismatch = "step " + std::to_string(i) + ": replay produced no decision";
            break;
        }
        const auto& d = *replay->state().last_decision;
        if (d.verdict != decisions_[i].verdict || d.reason_codes != decisions_[i].reasons) {
            mismatch = "step " + std::to_string(i) + ": recorded " +
                       std::string(to_string(decisions_[i].verdict)) + ", replay " +
                       std::string(to_string(d.verdict));
        }
        ++compared;
    }
    JsonObject o;
    o.add("match", mismatch.empty()).add("compared_steps", compared)
     .add("injections_replayed", injections_.size());
    if (!mismatch.empty()) o.add("first_mismatch", mismatch);
    return o.str();
}

HttpResponse DashboardApp::export_evidence(const std::string& format) const {
    const std::string base = "zg-" + preset_->id + "-session" + std::to_string(session_counter_);
    auto attachment = [](HttpResponse r, const std::string& filename) {
        r.extra_headers.emplace_back("Content-Disposition", "attachment; filename=\"" + filename + "\"");
        return r;
    };

    if (format == "jsonl") {
        std::ifstream f(evidence_path_, std::ios::binary);
        std::ostringstream text;
        text << f.rdbuf();
        return attachment({200, "application/x-ndjson", text.str(), {}}, base + ".jsonl");
    }
    if (format != "md" && format != "html" && format != "json") {
        return error_response(400, "format must be md, html, json or jsonl");
    }

    const auto input     = zg::evidence::load_replay_input(evidence_path_);
    const auto integrity = zg::evidence::EvidenceVerifier().verify(evidence_path_);
    if (input.original_events.empty()) {
        return error_response(409, "evidence chain is not intact; refusing to build a report");
    }

    zg::reporting::ReportMetadata meta;
    meta.commit_hash     = "unknown";
    meta.build_date      = iso_now();
    meta.host_os         =
#ifdef _WIN32
        "Windows";
#else
        "Linux";
#endif
    meta.compiler        = "GCC " __VERSION__;
    meta.cmake_version   = "3.25+";
    meta.target_identity = kTargetLabel;
    meta.policy_id       = "hospital-demo-policy";
    meta.policy_version  = "1.0.0";
    meta.policy_hash     = kPolicyHash;
    meta.scenario_id     = preset_->id;
    meta.limitations     = "SIMULATION ONLY. No physical robot. Not a certified medical device.";
    const zg::reporting::ReportBuilder builder(meta);

    if (format == "md") {
        return attachment({200, "text/markdown; charset=utf-8",
                           builder.build_markdown(input.original_events, integrity), {}}, base + ".md");
    }
    if (format == "html") {
        return attachment({200, "text/html; charset=utf-8",
                           builder.build_html(input.original_events, integrity), {}}, base + ".html");
    }
    return attachment({200, "application/json",
                       builder.build_json_export(input.original_events, integrity), {}}, base + ".json");
}

// ---------------------------------------------------------------------------
// Codelab pages (read-only files from disk)
// ---------------------------------------------------------------------------

namespace {

/// Content type for the file kinds the generated site contains; nullptr = not served.
const char* codelab_content_type(const std::string& name) {
    const auto dot = name.rfind('.');
    if (dot == std::string::npos) return nullptr;
    const std::string ext = name.substr(dot);
    if (ext == ".html") return "text/html; charset=utf-8";
    if (ext == ".css")  return "text/css; charset=utf-8";
    if (ext == ".js")   return "text/javascript; charset=utf-8";
    if (ext == ".svg")  return "image/svg+xml";
    if (ext == ".json") return "application/json";
    return nullptr;
}

/// A relative path made only of plain segments.  Rejects "..", ".", hidden
/// names, empty segments, backslashes, drive letters and control characters.
bool is_plain_relative_path(const std::string& rel) {
    if (rel.empty() || rel.size() > 200 || rel.front() == '/') return false;
    for (const unsigned char ch : rel) {
        if (ch < 0x20 || ch == '\\' || ch == ':' || ch == '%' || ch == 0x7f) return false;
    }
    std::size_t pos = 0;
    while (pos <= rel.size()) {
        auto slash = rel.find('/', pos);
        if (slash == std::string::npos) slash = rel.size();
        const auto segment = rel.substr(pos, slash - pos);
        if (segment.empty() || segment[0] == '.') return false;
        pos = slash + 1;
    }
    return true;
}

bool read_small_file(const std::filesystem::path& file, std::string& out) {
    constexpr std::uintmax_t kMaxBytes = std::uintmax_t{4} * 1024 * 1024;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec) || ec) return false;
    if (std::filesystem::file_size(file, ec) > kMaxBytes || ec) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::ostringstream text;
    text << in.rdbuf();
    out = text.str();
    return true;
}

}  // namespace

HttpResponse DashboardApp::codelab_response(const std::string& path) const {
    if (codelabs_dir_.empty()) return error_response(404, "codelab pages are not installed");
    if (path == "/codelabs") {
        // Relative links on the pages need the trailing slash.
        return HttpResponse{301, "text/plain", "", {{"Location", "/codelabs/"}}};
    }
    std::string rel = path.substr(std::string("/codelabs/").size());
    if (rel.empty()) rel = "index.html";
    if (!is_plain_relative_path(rel)) return error_response(404, "not found");
    const char* type = codelab_content_type(rel);
    if (type == nullptr) return error_response(404, "not found");

    std::error_code ec;
    const auto root = std::filesystem::weakly_canonical(codelabs_dir_, ec);
    if (ec) return error_response(404, "not found");
    const auto file = std::filesystem::weakly_canonical(root / rel, ec);
    if (ec) return error_response(404, "not found");
    // Belt and braces: the resolved file must still be inside the root.
    const auto relative = file.lexically_relative(root);
    if (relative.empty() || *relative.begin() == "..") return error_response(404, "not found");
    std::string body;
    if (!read_small_file(file, body)) return error_response(404, "not found");
    return HttpResponse{200, type, std::move(body), {}};
}

HttpResponse DashboardApp::labs_response() const {
    static const char* kEmpty = "{\"labs\":[]}";
    if (codelabs_dir_.empty()) return HttpResponse{200, "application/json", kEmpty, {}};
    const auto file = std::filesystem::path(codelabs_dir_).parent_path() / "curriculum.json";
    std::string body;
    if (!read_small_file(file, body)) return HttpResponse{200, "application/json", kEmpty, {}};
    return HttpResponse{200, "application/json", std::move(body), {}};
}

// ---------------------------------------------------------------------------
// Routing
// ---------------------------------------------------------------------------

HttpResponse DashboardApp::handle(const HttpRequest& req) {
    const auto ok = [](std::string body) { return HttpResponse{200, "application/json", std::move(body), {}}; };

    // Generated codelab pages (GET only, read-only files from disk).
    if (req.path == "/codelabs" || req.path.rfind("/codelabs/", 0) == 0) {
        if (req.method != "GET") return error_response(405, "method not allowed");
        return codelab_response(req.path);
    }

    // Static assets (GET only).
    if (req.path.rfind("/api/", 0) != 0) {
        if (req.method != "GET") return error_response(405, "method not allowed");
        if (const auto asset = find_asset(req.path)) {
            return {200, std::string(asset->content_type), std::string(asset->body), {}};
        }
        return error_response(404, "not found");
    }

    // Read-only API.
    struct GetRoute { const char* path; std::string (DashboardApp::*fn)() const; };
    static const GetRoute kGets[] = {
        {"/api/meta", &DashboardApp::meta_json},   {"/api/state", &DashboardApp::state_json},
        {"/api/history", &DashboardApp::history_json}, {"/api/verify", &DashboardApp::verify_json},
        {"/api/replay", &DashboardApp::replay_json},
    };
    for (const auto& route : kGets) {
        if (req.path == route.path) {
            if (req.method != "GET") return error_response(405, "use GET");
            return ok((this->*route.fn)());
        }
    }
    if (req.path == "/api/health") return ok(JsonObject().add("ok", true).str());
    if (req.path == "/api/labs") {
        if (req.method != "GET") return error_response(405, "use GET");
        return labs_response();
    }
    if (req.path == "/api/export") {
        if (req.method != "GET") return error_response(405, "use GET");
        const auto f = req.query.find("format");
        return export_evidence(f == req.query.end() ? "md" : f->second);
    }

    // Mutating API: POST + X-ZG-Request (a cross-site page cannot add it).
    const bool is_mutation = req.path == "/api/session" || req.path == "/api/step" ||
                             req.path == "/api/inject";
    if (!is_mutation) return error_response(404, "unknown endpoint");
    if (req.method != "POST") return error_response(405, "use POST");
    const auto marker = req.headers.find("x-zg-request");
    if (marker == req.headers.end() || marker->second != "1") {
        return error_response(403, "missing X-ZG-Request header");
    }

    if (req.path == "/api/session") {
        const auto it = req.query.find("scenario");
        if (it == req.query.end() || !start_session(it->second)) {
            return error_response(400, "unknown scenario");
        }
        return ok(state_json());
    }
    if (req.path == "/api/step") {
        int64_t count = 1;
        if (req.query.count("count")) {
            const auto v = parse_double(req.query, "count");
            if (!v || *v != std::floor(*v)) return error_response(400, "count must be an integer");
            count = static_cast<int64_t>(*v);
        }
        if (const auto err = step(count); !err.empty()) return error_response(400, err);
        return ok(state_json());
    }
    // /api/inject
    const auto kind = req.query.find("kind");
    if (kind == req.query.end()) return error_response(400, "kind is required");
    double x = 0, y = 0;
    if (needs_position(kind->second)) {
        const auto px = parse_double(req.query, "x");
        const auto py = parse_double(req.query, "y");
        if (!px || !py) return error_response(400, "x and y are required numbers");
        x = *px;
        y = *py;
    }
    std::string robot;
    if (const auto it = req.query.find("robot"); it != req.query.end()) robot = it->second;
    if (const auto err = inject(kind->second, x, y, robot); !err.empty()) return error_response(400, err);
    return ok(state_json());
}

}  // namespace zg::dashboard
