#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include "zg/domain/types.hpp"
#include "zg/simulator/actors.hpp"
#include "zg/simulator/hospital_map.hpp"
#include "zg/simulator/mission_manager.hpp"
#include "zg/simulator/robot_sim.hpp"

namespace zg::simulator {

enum class ScenarioEvent {
    PROPOSAL, OBSERVATION, DECISION, EXECUTION, FAULT_INJECTION, RESET, TICK
};

struct ScenarioEventRecord {
    ScenarioEvent type;
    int64_t       timestamp_ns;
    std::string   description;
    // Optional payload references
    std::optional<std::string>        action_id;
    std::optional<std::string>        decision_id;
    std::optional<zg::domain::Verdict> verdict;
};

// Callback invoked after each significant event
using EventCallback = std::function<void(const ScenarioEventRecord&)>;

class ScenarioRunner {
public:
    explicit ScenarioRunner(
        HospitalMap map,
        std::string policy_hash,
        std::string policy_version);

    void set_event_callback(EventCallback cb);

    // Run a named scenario to completion or max_ticks.
    // Returns all events that occurred.
    [[nodiscard]] std::vector<ScenarioEventRecord> run_scenario(
        const std::string& scenario_id,
        int max_ticks = 1000);

    // Fault injectors
    void inject_person(zg::geometry::Point2D position,
                       std::string actor_id = "injected-person");
    void inject_obstacle(zg::geometry::Point2D position,
                         std::string actor_id = "injected-obstacle");
    void inject_emergency();
    void inject_localization_fault();
    void inject_stale_observation();  // stops updating observations for 500ms

    void reset();

private:
    HospitalMap   map_;
    std::string   policy_hash_;
    std::string   policy_version_;
    RobotSimulator robot_;
    ActorManager  actors_;
    MissionManager missions_;
    EventCallback on_event_;
    int64_t       sim_time_ns_{0};
    bool          stale_observation_injected_{false};
    int64_t       stale_until_ns_{0};
    int64_t       observation_sequence_{0};

    [[nodiscard]] zg::domain::ProposedAction make_move_proposal(
        int64_t               sequence,
        zg::geometry::Point2D from,
        zg::geometry::Point2D to,
        double                speed = 0.5) const;

    void emit_event(ScenarioEventRecord rec);
};

}  // namespace zg::simulator
