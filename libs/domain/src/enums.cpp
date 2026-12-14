#include "zg/domain/enums.hpp"

namespace zg::domain {

std::string_view to_string(RobotMode v) {
    switch (v) {
        case RobotMode::IDLE:        return "IDLE";
        case RobotMode::NAVIGATING:  return "NAVIGATING";
        case RobotMode::DELIVERING:  return "DELIVERING";
        case RobotMode::PAUSED:      return "PAUSED";
        case RobotMode::FAULT:       return "FAULT";
        case RobotMode::E_STOP:      return "E_STOP";
    }
    return "UNKNOWN_ROBOT_MODE";
}

std::string_view to_string(RobotHealth v) {
    switch (v) {
        case RobotHealth::OK:       return "OK";
        case RobotHealth::DEGRADED: return "DEGRADED";
        case RobotHealth::FAULT:    return "FAULT";
    }
    return "UNKNOWN_ROBOT_HEALTH";
}

std::string_view to_string(MissionType v) {
    switch (v) {
        case MissionType::SUPPLY_DELIVERY: return "SUPPLY_DELIVERY";
    }
    return "UNKNOWN_MISSION_TYPE";
}

std::string_view to_string(MissionPriority v) {
    switch (v) {
        case MissionPriority::NORMAL: return "NORMAL";
        case MissionPriority::URGENT: return "URGENT";
    }
    return "UNKNOWN_MISSION_PRIORITY";
}

std::string_view to_string(MissionStatus v) {
    switch (v) {
        case MissionStatus::PENDING:   return "PENDING";
        case MissionStatus::ACTIVE:    return "ACTIVE";
        case MissionStatus::PAUSED:    return "PAUSED";
        case MissionStatus::COMPLETE:  return "COMPLETE";
        case MissionStatus::CANCELLED: return "CANCELLED";
    }
    return "UNKNOWN_MISSION_STATUS";
}

std::string_view to_string(ActionKind v) {
    switch (v) {
        case ActionKind::MOVE_SEGMENT: return "MOVE_SEGMENT";
        case ActionKind::WAIT:         return "WAIT";
        case ActionKind::STOP:         return "STOP";
    }
    return "UNKNOWN_ACTION_KIND";
}

std::string_view to_string(ObservationSource v) {
    switch (v) {
        case ObservationSource::SIMULATOR:        return "SIMULATOR";
        case ObservationSource::OPENCV:           return "OPENCV";
        case ObservationSource::MANUAL_INJECTION: return "MANUAL_INJECTION";
    }
    return "UNKNOWN_OBSERVATION_SOURCE";
}

std::string_view to_string(DetectionClass v) {
    switch (v) {
        case DetectionClass::PERSON:            return "PERSON";
        case DetectionClass::CART:              return "CART";
        case DetectionClass::STATIC_OBSTACLE:   return "STATIC_OBSTACLE";
        case DetectionClass::DOORWAY_BLOCKED:   return "DOORWAY_BLOCKED";
    }
    return "UNKNOWN_DETECTION_CLASS";
}

std::string_view to_string(Verdict v) {
    switch (v) {
        case Verdict::PERMIT:        return "PERMIT";
        case Verdict::REJECT:        return "REJECT";
        case Verdict::STOP_REQUESTED: return "STOP_REQUESTED";
        case Verdict::INDETERMINATE: return "INDETERMINATE";
    }
    return "UNKNOWN_VERDICT";
}

std::string_view to_string(ReasonCode v) {
    switch (v) {
        case ReasonCode::INVALID_REQUEST:                return "INVALID_REQUEST";
        case ReasonCode::UNSUPPORTED_PROTOCOL:           return "UNSUPPORTED_PROTOCOL";
        case ReasonCode::REQUEST_EXPIRED:                return "REQUEST_EXPIRED";
        case ReasonCode::DUPLICATE_SEQUENCE:             return "DUPLICATE_SEQUENCE";
        case ReasonCode::EMERGENCY_LATCHED:              return "EMERGENCY_LATCHED";
        case ReasonCode::ROBOT_FAULT:                    return "ROBOT_FAULT";
        case ReasonCode::LOCALIZATION_INVALID:           return "LOCALIZATION_INVALID";
        case ReasonCode::MISSION_NOT_ACTIVE:             return "MISSION_NOT_ACTIVE";
        case ReasonCode::DESTINATION_UNKNOWN:            return "DESTINATION_UNKNOWN";
        case ReasonCode::ZONE_UNAUTHORIZED:              return "ZONE_UNAUTHORIZED";
        case ReasonCode::RESTRICTED_ZONE_INTERSECTION:   return "RESTRICTED_ZONE_INTERSECTION";
        case ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE:  return "PERSON_IN_PROTECTIVE_ENVELOPE";
        case ReasonCode::OBSTACLE_IN_PROTECTIVE_ENVELOPE: return "OBSTACLE_IN_PROTECTIVE_ENVELOPE";
        case ReasonCode::OBSERVATION_MISSING:            return "OBSERVATION_MISSING";
        case ReasonCode::OBSERVATION_STALE:              return "OBSERVATION_STALE";
        case ReasonCode::OBSERVATION_LOW_CONFIDENCE:     return "OBSERVATION_LOW_CONFIDENCE";
        case ReasonCode::SPEED_LIMIT_EXCEEDED:           return "SPEED_LIMIT_EXCEEDED";
        case ReasonCode::OUT_OF_MAP_BOUNDS:              return "OUT_OF_MAP_BOUNDS";
        case ReasonCode::PERMIT_EXPIRED:                 return "PERMIT_EXPIRED";
        case ReasonCode::TARGET_SERVICE_UNAVAILABLE:     return "TARGET_SERVICE_UNAVAILABLE";
        case ReasonCode::DETECTION_UNLOCALIZED:          return "DETECTION_UNLOCALIZED";
        case ReasonCode::SITE_STOP_ACTIVE:               return "SITE_STOP_ACTIVE";
    }
    return "UNKNOWN_REASON_CODE";
}

} // namespace zg::domain
