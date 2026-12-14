#include "zg/simulator/mission_manager.hpp"

#include <algorithm>
#include <stdexcept>

namespace zg::simulator {

zg::domain::Mission MissionManager::create_supply_delivery(
    const std::string&                    destination_id,
    const std::vector<zg::domain::ZoneId>& authorized_zones,
    zg::domain::MissionPriority            priority)
{
    zg::domain::Mission m;
    m.mission_id        = { "mission-" + std::to_string(next_mission_seq_++) };
    m.destination_id    = destination_id;
    m.mission_type      = zg::domain::MissionType::SUPPLY_DELIVERY;
    m.priority          = priority;
    m.authorized_zone_ids = authorized_zones;
    m.status            = zg::domain::MissionStatus::PENDING;

    missions_.push_back(m);
    return m;
}

std::optional<zg::domain::Mission> MissionManager::get_mission(
    const zg::domain::MissionId& id) const
{
    auto it = std::find_if(missions_.begin(), missions_.end(),
                           [&id](const zg::domain::Mission& m) {
                               return m.mission_id == id;
                           });
    if (it == missions_.end()) return std::nullopt;
    return *it;
}

void MissionManager::activate(const zg::domain::MissionId& id) {
    for (auto& m : missions_) {
        if (m.mission_id == id) {
            m.status = zg::domain::MissionStatus::ACTIVE;
            return;
        }
    }
}

void MissionManager::cancel(const zg::domain::MissionId& id) {
    for (auto& m : missions_) {
        if (m.mission_id == id) {
            m.status = zg::domain::MissionStatus::CANCELLED;
            return;
        }
    }
}

void MissionManager::complete(const zg::domain::MissionId& id) {
    for (auto& m : missions_) {
        if (m.mission_id == id) {
            m.status = zg::domain::MissionStatus::COMPLETE;
            return;
        }
    }
}

}  // namespace zg::simulator
