#pragma once
#include <functional>
#include <memory>
#include <string>
#include "zg/simulator/hospital_map.hpp"
#include "zg/simulator/scenario.hpp"
#include "zg/simulator/sim_state.hpp"
#include "zg/policy/evaluator.hpp"
#include "zg/policy/permit_registry.hpp"
#include "zg/policy/policy_config.hpp"

namespace zg::simulator {

/// Callback type for evidence events (JSON string per step).
using EvidenceCallback = std::function<void(const std::string& event_json)>;

/// Deterministic hospital-robot simulator.
///
/// Maintains a hospital map with named zones and a robot position.
/// Each call to step():
///   1. Generates fresh observations from active actors.
///   2. Builds a ProposedAction for the next movement segment.
///   3. Calls the PolicyEvaluator with the current state + observations.
///   4. If PERMIT is returned AND the PermitRegistry has a matching permit:
///      advances the robot position (single-permit gate).
///   5. If PERMIT is returned but no matching permit exists yet:
///      stores the new permit for the following step.
///   6. Updates SimState and fires the evidence callback.
///
/// Constraints:
///   - NO physical robot control.
///   - Simulation-only flag is always true.
///   - All observations carry source = SIMULATOR.
///   - UI/CLI depends on the simulator, not the reverse.
class Simulator {
public:
    explicit Simulator(HospitalMap map, zg::policy::PolicyConfig policy_config);

    /// Simulated time that one step() advances (and the clock adapters must
    /// use when timestamping observations for the next step).
    static constexpr int64_t kStepDurationNs = 100'000'000LL;  // 100 ms

    // ── Scenario control ────────────────────────────────────────────────────

    /// Load and start a scenario.  Returns false if the start/destination
    /// points are not found in the map.
    [[nodiscard]] bool load_scenario(const ScenarioConfig& scenario);

    /// The ID of the robot this simulator drives (default "robot-01").  Set it
    /// BEFORE load_scenario(); several simulators then run side by side as
    /// distinct robots (see MultiSimulator).
    void set_robot_id(std::string robot_id) { robot_id_ = std::move(robot_id); }
    [[nodiscard]] const std::string& robot_id() const { return robot_id_; }

    /// Execute one simulation step.
    /// Returns false when the simulation has ended (COMPLETED / FAULTED).
    bool step();

    // ── Lifecycle ───────────────────────────────────────────────────────────
    void pause();
    void resume();
    void reset();

    // ── Fault injection ─────────────────────────────────────────────────────
    void inject_person(double x, double y);
    void inject_obstacle(double x, double y);
    void trigger_emergency();
    void clear_emergency();
    /// Site-wide STOP: while set, every decision is STOP_REQUESTED with SITE_STOP_ACTIVE
    /// (the normal evaluation still runs and keeps its own reasons).  Independent of
    /// the emergency flag: clearing one never clears the other.
    void set_site_stop(bool active);

    /// Next observation generated will carry an artificially old timestamp
    /// (older than the policy's max_observation_age_ms threshold).
    void make_observation_stale();

    void set_localization_invalid();

    // ── External observations (e.g. from the perception adapter) ────────────
    //
    // In EXTERNAL mode the simulator stops generating observations from its
    // own actors and evaluates ONLY what an adapter submitted for this step.
    // Observations are data, not commands: they reach the robot exclusively
    // through PolicyEvaluator + the single permit gate in step().
    //
    // Submissions are consumed by the next step().  A step with nothing
    // submitted is evaluated with NO observations, so the policy fails closed
    // (OBSERVATION_MISSING) instead of reusing old data.
    enum class ObservationMode { SIMULATED, EXTERNAL };
    void set_observation_mode(ObservationMode mode);
    [[nodiscard]] ObservationMode observation_mode() const;
    void submit_observation(zg::domain::Observation observation);

    // ── State access (read-only) ────────────────────────────────────────────
    [[nodiscard]] const SimState&     state() const;
    [[nodiscard]] const HospitalMap&  map()   const;

    /// Set callback fired after each step with an evidence-event JSON string.
    void set_evidence_callback(EvidenceCallback cb);

private:
    // ── Internal helpers ────────────────────────────────────────────────────

    /// Build observations from current active actors.
    /// If stale_observation_requested_ is set, the timestamp is artificially old.
    [[nodiscard]] std::vector<zg::domain::Observation> generate_observations() const;

    /// Build the next ProposedAction (MOVE_SEGMENT toward destination).
    [[nodiscard]] zg::domain::ProposedAction build_proposed_action() const;

    /// Move robot 0.5 m toward destination and update heading / mode.
    void advance_robot_position(const zg::domain::ProposedAction& action);

    /// Returns true when the robot has reached the destination (within 0.5 m).
    [[nodiscard]] bool has_reached_destination() const;

    /// Append a string to state_.event_log.
    void log_event(std::string msg);

    /// Fire the evidence callback with a minimal JSON payload.
    void fire_evidence_callback(const zg::domain::ProposedAction& action,
                                const zg::domain::Decision&       decision);

    // ── Members ─────────────────────────────────────────────────────────────
    HospitalMap                   map_;
    zg::policy::PolicyConfig      policy_config_;
    zg::policy::PolicyEvaluator   evaluator_;
    zg::policy::PermitRegistry    permit_registry_;
    SimState                      state_;
    EvidenceCallback              evidence_cb_;
    bool                          stale_observation_requested_{false};
    ObservationMode               observation_mode_{ObservationMode::SIMULATED};
    std::vector<zg::domain::Observation> external_observations_;
    int64_t                       next_actor_id_{0};
    std::string                   robot_id_{"robot-01"};
    // Destination position set by load_scenario
    zg::geometry::Point2D         destination_pos_{};
};

} // namespace zg::simulator
