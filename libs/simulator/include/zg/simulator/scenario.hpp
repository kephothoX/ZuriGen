#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include "zg/domain/enums.hpp"

namespace zg::simulator {

enum class FaultKind {
    NONE,
    INJECT_PERSON,      ///< inject a person at a position near the robot path
    INJECT_OBSTACLE,    ///< inject a static obstacle
    STALE_OBSERVATION,  ///< make next observation appear stale (old timestamp)
    LOCALIZATION_FAULT, ///< set localization_valid = false
    EMERGENCY           ///< trigger emergency latch
};

struct FaultInjection {
    FaultKind   kind{FaultKind::NONE};
    double      inject_x_m{0.0};
    double      inject_y_m{0.0};
    std::string description; ///< operator-visible label
};

struct ScenarioConfig {
    std::string scenario_id;
    std::string description;
    std::string start_point_id;       ///< named point on the HospitalMap
    std::string destination_point_id; ///< named point on the HospitalMap
    zg::domain::MissionPriority priority{zg::domain::MissionPriority::NORMAL};
    std::vector<FaultInjection> faults; ///< scheduled fault injections
    zg::domain::Verdict expected_verdict{zg::domain::Verdict::PERMIT};
};

} // namespace zg::simulator
