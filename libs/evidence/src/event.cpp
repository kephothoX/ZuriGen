#include "zg/evidence/event.hpp"
#include "zg/evidence/sha256.hpp"
#include "zg/domain/enums.hpp"
#include <sstream>
#include <string>

namespace zg::evidence {

namespace {

// Escapes a string value for JSON (handles backslash, quote, and control chars).
std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20u) {
                    // Unicode escape for control characters
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
                break;
        }
    }
    return out;
}

std::string quoted(const std::string& s) {
    return "\"" + json_escape(s) + "\"";
}

// Convert EventKind to its stable string name.
const char* event_kind_name(EventKind k) noexcept {
    switch (k) {
        case EventKind::PROPOSAL:          return "PROPOSAL";
        case EventKind::OBSERVATION_BATCH: return "OBSERVATION_BATCH";
        case EventKind::DECISION:          return "DECISION";
        case EventKind::EXECUTION:         return "EXECUTION";
        case EventKind::FAULT_INJECTION:   return "FAULT_INJECTION";
        case EventKind::RESET:             return "RESET";
        case EventKind::SERVICE_HEALTH:    return "SERVICE_HEALTH";
        case EventKind::REPLAY_RESULT:     return "REPLAY_RESULT";
        case EventKind::EVIDENCE_INTEGRITY:return "EVIDENCE_INTEGRITY";
    }
    return "UNKNOWN";
}

}  // namespace

// ---------------------------------------------------------------------------
// EvidenceEvent::is_valid
// ---------------------------------------------------------------------------
bool EvidenceEvent::is_valid() const {
    if (event_id.empty()) return false;
    if (schema_version.empty()) return false;
    if (monotonic_timestamp_ns == 0) return false;
    return true;
}

// ---------------------------------------------------------------------------
// canonical_serialize_for_hash — excludes the event_hash field
// Keys are sorted alphabetically; no extra whitespace.
// ---------------------------------------------------------------------------
std::string canonical_serialize_for_hash(const EvidenceEvent& ev) {
    // All keys in strict alphabetical order, event_hash excluded.
    // Optional fields are included only when present.
    std::string out;
    out.reserve(512);
    out += '{';

    // action_id (optional)
    if (ev.action_id) {
        out += "\"action_id\":"; out += quoted(*ev.action_id); out += ',';
    }

    // component_id
    out += "\"component_id\":"; out += quoted(ev.component_id); out += ',';

    // component_version
    out += "\"component_version\":"; out += quoted(ev.component_version); out += ',';

    // decision_id (optional)
    if (ev.decision_id) {
        out += "\"decision_id\":"; out += quoted(*ev.decision_id); out += ',';
    }

    // event_id
    out += "\"event_id\":"; out += quoted(ev.event_id); out += ',';

    // kind
    out += "\"kind\":"; out += quoted(event_kind_name(ev.kind)); out += ',';

    // mission_id (optional)
    if (ev.mission_id) {
        out += "\"mission_id\":"; out += quoted(*ev.mission_id); out += ',';
    }

    // monotonic_timestamp_ns
    out += "\"monotonic_timestamp_ns\":";
    out += std::to_string(ev.monotonic_timestamp_ns); out += ',';

    // observation_id (optional)
    if (ev.observation_id) {
        out += "\"observation_id\":"; out += quoted(*ev.observation_id); out += ',';
    }

    // payload_hash
    out += "\"payload_hash\":"; out += quoted(ev.payload_hash); out += ',';

    // payload_json
    out += "\"payload_json\":"; out += quoted(ev.payload_json); out += ',';

    // policy_hash (optional)
    if (ev.policy_hash) {
        out += "\"policy_hash\":"; out += quoted(*ev.policy_hash); out += ',';
    }

    // policy_version (optional)
    if (ev.policy_version) {
        out += "\"policy_version\":"; out += quoted(*ev.policy_version); out += ',';
    }

    // previous_event_hash
    out += "\"previous_event_hash\":"; out += quoted(ev.previous_event_hash); out += ',';

    // reason_codes
    out += "\"reason_codes\":[";
    for (size_t i = 0; i < ev.reason_codes.size(); ++i) {
        if (i != 0) out += ',';
        out += quoted(std::string(zg::domain::to_string(ev.reason_codes[i])));
    }
    out += "],";

    // robot_id (optional)
    if (ev.robot_id) {
        out += "\"robot_id\":"; out += quoted(*ev.robot_id); out += ',';
    }

    // schema_version
    out += "\"schema_version\":"; out += quoted(ev.schema_version); out += ',';

    // verdict (optional)
    if (ev.verdict) {
        out += "\"verdict\":";
        out += quoted(std::string(zg::domain::to_string(*ev.verdict)));
        out += ',';
    }

    // wall_clock_iso
    out += "\"wall_clock_iso\":"; out += quoted(ev.wall_clock_iso);

    out += '}';
    return out;
}

// ---------------------------------------------------------------------------
// canonical_serialize — full record including event_hash
// ---------------------------------------------------------------------------
std::string canonical_serialize(const EvidenceEvent& ev) {
    // Build the for-hash version, strip trailing '}', append event_hash.
    std::string base = canonical_serialize_for_hash(ev);
    // base ends with '}'; replace with ',<event_hash>}'
    base.pop_back();
    base += ",\"event_hash\":";
    base += quoted(ev.event_hash);
    base += '}';
    return base;
}

}  // namespace zg::evidence
