#pragma once

#include <string>

namespace zg::domain {

/// Strongly-typed ID wrapper for RobotId.
struct RobotId       { std::string value; bool operator==(const RobotId&)       const = default; };
/// Strongly-typed ID wrapper for MissionId.
struct MissionId     { std::string value; bool operator==(const MissionId&)     const = default; };
/// Strongly-typed ID wrapper for ActionId.
struct ActionId      { std::string value; bool operator==(const ActionId&)      const = default; };
/// Strongly-typed ID wrapper for ObservationId.
struct ObservationId { std::string value; bool operator==(const ObservationId&) const = default; };
/// Strongly-typed ID wrapper for DecisionId.
struct DecisionId    { std::string value; bool operator==(const DecisionId&)    const = default; };
/// Strongly-typed ID wrapper for ZoneId.
struct ZoneId        { std::string value; bool operator==(const ZoneId&)        const = default; };
/// Strongly-typed ID wrapper for DetectionId.
struct DetectionId   { std::string value; bool operator==(const DetectionId&)   const = default; };

/// Returns true iff the string is non-empty and has no leading or trailing whitespace.
[[nodiscard]] bool is_valid_id(const std::string& s);

} // namespace zg::domain
