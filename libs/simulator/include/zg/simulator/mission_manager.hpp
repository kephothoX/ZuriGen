#pragma once
#include <optional>
#include <vector>
#include "zg/domain/types.hpp"

namespace zg::simulator {

class MissionManager {
public:
    // Create and register a supply delivery mission
    [[nodiscard]] zg::domain::Mission create_supply_delivery(
        const std::string&                   destination_id,
        const std::vector<zg::domain::ZoneId>& authorized_zones,
        zg::domain::MissionPriority priority = zg::domain::MissionPriority::NORMAL);

    [[nodiscard]] std::optional<zg::domain::Mission> get_mission(
        const zg::domain::MissionId& id) const;

    void activate(const zg::domain::MissionId& id);
    void cancel(const zg::domain::MissionId& id);
    void complete(const zg::domain::MissionId& id);

private:
    std::vector<zg::domain::Mission> missions_;
    int64_t                          next_mission_seq_{0};
};

}  // namespace zg::simulator
