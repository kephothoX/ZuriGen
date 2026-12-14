#pragma once
#include <optional>
#include <string>
#include <unordered_map>
#include "zg/domain/ids.hpp"
#include "zg/domain/types.hpp"

namespace zg::policy {

/// Tracks outstanding permits, keyed by RobotId::value.
///
/// NOT thread-safe — the caller must synchronise access when the registry is
/// shared across threads.
///
/// Emergency state must be communicated by calling invalidate_all() before the
/// next evaluation loop; the registry itself does not monitor external state.
class PermitRegistry {
public:
    PermitRegistry()  = default;
    ~PermitRegistry() = default;

    // Non-copyable, movable.
    PermitRegistry(const PermitRegistry&)            = delete;
    PermitRegistry& operator=(const PermitRegistry&) = delete;
    PermitRegistry(PermitRegistry&&)                 = default;
    PermitRegistry& operator=(PermitRegistry&&)      = default;

    /// Store a permit, overwriting any existing permit for the same robot.
    void store(const zg::domain::Permit& permit);

    /// Return the current permit for the robot, or std::nullopt if none.
    [[nodiscard]] std::optional<zg::domain::Permit>
    get(const zg::domain::RobotId& robot_id) const;

    /// Remove the permit for a single robot (e.g. after action completion).
    void invalidate(const zg::domain::RobotId& robot_id);

    /// Remove ALL permits (e.g. on emergency latch).
    void invalidate_all();

    /// Returns true iff there is a stored permit for action.robot_id that
    /// matches action.action_id, action.sequence, the given policy_hash, and
    /// has not expired at time now_ns.
    ///
    /// Equivalent to: get(action.robot_id) && permit->is_current(action, policy_hash, now_ns)
    [[nodiscard]] bool has_valid_permit(const zg::domain::ProposedAction& action,
                                        const std::string&                 policy_hash,
                                        int64_t                            now_ns) const;

    /// Return the number of permits currently stored.
    [[nodiscard]] std::size_t size() const noexcept { return permits_.size(); }

private:
    // Key: RobotId::value string.
    std::unordered_map<std::string, zg::domain::Permit> permits_;
};

}  // namespace zg::policy
