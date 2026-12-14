#pragma once
#include <string>
#include <vector>
#include <optional>
#include <cstdint>
#include "zg/domain/enums.hpp"

namespace zg::evidence {

enum class EventKind {
    PROPOSAL,          // A ProposedAction was submitted
    OBSERVATION_BATCH, // An observation was recorded
    DECISION,          // A Decision was returned
    EXECUTION,         // Simulator executed (or rejected) a movement
    FAULT_INJECTION,   // A fault was injected
    RESET,             // Scenario was reset
    SERVICE_HEALTH,    // QNX service status change
    REPLAY_RESULT,     // Replay verification result
    EVIDENCE_INTEGRITY // Integrity check result
};

struct EvidenceEvent {
    std::string schema_version{"1.0"};
    std::string event_id;         // UUID-like, unique
    EventKind kind{EventKind::PROPOSAL};
    int64_t monotonic_timestamp_ns{0};
    std::string wall_clock_iso;   // ISO-8601, best-effort
    std::string component_version;
    std::string component_id;

    // Correlation IDs
    std::optional<std::string> action_id;
    std::optional<std::string> decision_id;
    std::optional<std::string> robot_id;
    std::optional<std::string> mission_id;
    std::optional<std::string> observation_id;

    // Policy metadata
    std::optional<std::string> policy_version;
    std::optional<std::string> policy_hash;

    // Verdict (for DECISION events)
    std::optional<zg::domain::Verdict> verdict;

    // Reason codes (for DECISION events)
    std::vector<zg::domain::ReasonCode> reason_codes;

    // Generic payload (JSON string of event-specific data)
    std::string payload_json;
    std::string payload_hash;  // SHA-256 of payload_json (hex string)

    // Hash chain
    std::string previous_event_hash;  // SHA-256 of previous serialized record (hex)
    std::string event_hash;           // SHA-256 of this record excluding event_hash field (hex)

    [[nodiscard]] bool is_valid() const;
};

// Canonical serialization for hashing (deterministic key ordering)
[[nodiscard]] std::string canonical_serialize(const EvidenceEvent& event);

// Canonical serialization excluding the event_hash field (used to compute event_hash)
[[nodiscard]] std::string canonical_serialize_for_hash(const EvidenceEvent& event);

}  // namespace zg::evidence
