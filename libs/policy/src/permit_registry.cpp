#include "zg/policy/permit_registry.hpp"

namespace zg::policy {

void PermitRegistry::store(const zg::domain::Permit& permit) {
    permits_[permit.robot_id.value] = permit;
}

bool PermitRegistry::has_valid_permit(const zg::domain::ProposedAction& action,
                                       const std::string&                 policy_hash,
                                       int64_t                            now_ns) const
{
    auto it = permits_.find(action.robot_id.value);
    if (it == permits_.end()) return false;
    return it->second.is_current(action, policy_hash, now_ns);
}

std::optional<zg::domain::Permit> PermitRegistry::get(
    const zg::domain::RobotId& robot_id) const
{
    auto it = permits_.find(robot_id.value);
    if (it == permits_.end()) return std::nullopt;
    return it->second;
}

void PermitRegistry::invalidate(const zg::domain::RobotId& robot_id) {
    permits_.erase(robot_id.value);
}

void PermitRegistry::invalidate_all() {
    permits_.clear();
}

}  // namespace zg::policy
