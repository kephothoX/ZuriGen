#include "zg/evidence/verifier.hpp"
#include "zg/evidence/sha256.hpp"
#include "zg/evidence/event.hpp"
#include "zg/domain/enums.hpp"
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <cstddef>

// ---------------------------------------------------------------------------
// Minimal JSON value extractor — no third-party dependency.
// Only handles the flat key:string/number/array schema produced by
// canonical_serialize().  Keys are always double-quoted strings; values are
// strings, integers, arrays of strings, or absent (optional fields).
// ---------------------------------------------------------------------------
namespace zg::evidence {

namespace {

// Returns the raw (un-unescaped) string value for a key, or empty string if
// the key is absent.  Works on the compact JSON produced by canonical_serialize.
// key must NOT include quotes.
std::string extract_string(const std::string& json, const std::string& key) {
    // Search for "key":
    const std::string needle = "\"" + key + "\":\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos += needle.size();

    std::string out;
    bool escaped = false;
    for (size_t i = pos; i < json.size(); ++i) {
        char c = json[i];
        if (escaped) {
            switch (c) {
                case '"':  out += '"';  break;
                case '\\': out += '\\'; break;
                case 'n':  out += '\n'; break;
                case 'r':  out += '\r'; break;
                case 't':  out += '\t'; break;
                case 'b':  out += '\b'; break;
                case 'f':  out += '\f'; break;
                default:   out += c;    break;
            }
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == '"') {
            break;
        } else {
            out += c;
        }
    }
    return out;
}

// Extract integer field (stored as bare number in canonical JSON).
int64_t extract_int64(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\":";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return 0;
    pos += needle.size();
    if (pos >= json.size()) return 0;
    // Skip optional minus sign and digits
    bool negative = false;
    if (json[pos] == '-') { negative = true; ++pos; }
    int64_t val = 0;
    while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') {
        val = val * 10 + (json[pos] - '0');
        ++pos;
    }
    return negative ? -val : val;
}

// Convert Verdict string to enum value; returns nullopt on unknown.
std::optional<zg::domain::Verdict> parse_verdict(const std::string& s) {
    if (s == "PERMIT")        return zg::domain::Verdict::PERMIT;
    if (s == "REJECT")        return zg::domain::Verdict::REJECT;
    if (s == "STOP_REQUESTED") return zg::domain::Verdict::STOP_REQUESTED;
    if (s == "INDETERMINATE") return zg::domain::Verdict::INDETERMINATE;
    return std::nullopt;
}

// Convert EventKind string to enum; returns PROPOSAL on unknown (best-effort).
EventKind parse_kind(const std::string& s) {
    if (s == "PROPOSAL")          return EventKind::PROPOSAL;
    if (s == "OBSERVATION_BATCH") return EventKind::OBSERVATION_BATCH;
    if (s == "DECISION")          return EventKind::DECISION;
    if (s == "EXECUTION")         return EventKind::EXECUTION;
    if (s == "FAULT_INJECTION")   return EventKind::FAULT_INJECTION;
    if (s == "RESET")             return EventKind::RESET;
    if (s == "SERVICE_HEALTH")    return EventKind::SERVICE_HEALTH;
    if (s == "REPLAY_RESULT")     return EventKind::REPLAY_RESULT;
    if (s == "EVIDENCE_INTEGRITY") return EventKind::EVIDENCE_INTEGRITY;
    return EventKind::PROPOSAL;
}

// Convert ReasonCode string to enum; skips unknown codes.
std::optional<zg::domain::ReasonCode> parse_reason_code(const std::string& s) {
    if (s == "INVALID_REQUEST")               return zg::domain::ReasonCode::INVALID_REQUEST;
    if (s == "UNSUPPORTED_PROTOCOL")          return zg::domain::ReasonCode::UNSUPPORTED_PROTOCOL;
    if (s == "REQUEST_EXPIRED")               return zg::domain::ReasonCode::REQUEST_EXPIRED;
    if (s == "DUPLICATE_SEQUENCE")            return zg::domain::ReasonCode::DUPLICATE_SEQUENCE;
    if (s == "EMERGENCY_LATCHED")             return zg::domain::ReasonCode::EMERGENCY_LATCHED;
    if (s == "ROBOT_FAULT")                   return zg::domain::ReasonCode::ROBOT_FAULT;
    if (s == "LOCALIZATION_INVALID")          return zg::domain::ReasonCode::LOCALIZATION_INVALID;
    if (s == "MISSION_NOT_ACTIVE")            return zg::domain::ReasonCode::MISSION_NOT_ACTIVE;
    if (s == "DESTINATION_UNKNOWN")           return zg::domain::ReasonCode::DESTINATION_UNKNOWN;
    if (s == "ZONE_UNAUTHORIZED")             return zg::domain::ReasonCode::ZONE_UNAUTHORIZED;
    if (s == "RESTRICTED_ZONE_INTERSECTION")  return zg::domain::ReasonCode::RESTRICTED_ZONE_INTERSECTION;
    if (s == "PERSON_IN_PROTECTIVE_ENVELOPE") return zg::domain::ReasonCode::PERSON_IN_PROTECTIVE_ENVELOPE;
    if (s == "OBSTACLE_IN_PROTECTIVE_ENVELOPE") return zg::domain::ReasonCode::OBSTACLE_IN_PROTECTIVE_ENVELOPE;
    if (s == "OBSERVATION_MISSING")           return zg::domain::ReasonCode::OBSERVATION_MISSING;
    if (s == "OBSERVATION_STALE")             return zg::domain::ReasonCode::OBSERVATION_STALE;
    if (s == "OBSERVATION_LOW_CONFIDENCE")    return zg::domain::ReasonCode::OBSERVATION_LOW_CONFIDENCE;
    if (s == "SPEED_LIMIT_EXCEEDED")          return zg::domain::ReasonCode::SPEED_LIMIT_EXCEEDED;
    if (s == "OUT_OF_MAP_BOUNDS")             return zg::domain::ReasonCode::OUT_OF_MAP_BOUNDS;
    if (s == "PERMIT_EXPIRED")                return zg::domain::ReasonCode::PERMIT_EXPIRED;
    if (s == "TARGET_SERVICE_UNAVAILABLE")    return zg::domain::ReasonCode::TARGET_SERVICE_UNAVAILABLE;
    if (s == "DETECTION_UNLOCALIZED")         return zg::domain::ReasonCode::DETECTION_UNLOCALIZED;
    if (s == "SITE_STOP_ACTIVE")             return zg::domain::ReasonCode::SITE_STOP_ACTIVE;
    return std::nullopt;
}

// Extract array of quoted strings from e.g. "reason_codes":["FOO","BAR"]
std::vector<std::string> extract_string_array(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\":[";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos += needle.size();

    std::vector<std::string> result;
    while (pos < json.size() && json[pos] != ']') {
        if (json[pos] == '"') {
            ++pos;
            std::string item;
            bool esc = false;
            while (pos < json.size()) {
                char c = json[pos++];
                if (esc) {
                    item += c; esc = false;
                } else if (c == '\\') {
                    esc = true;
                } else if (c == '"') {
                    break;
                } else {
                    item += c;
                }
            }
            result.push_back(std::move(item));
        } else {
            ++pos;
        }
    }
    return result;
}

// Check whether the JSON object contains a given key at all (including optional fields).
bool has_key(const std::string& json, const std::string& key) {
    return json.find("\"" + key + "\":") != std::string::npos;
}

// Parse a single JSONL line into an EvidenceEvent.
// Returns false and leaves ev in an indeterminate state on failure.
bool parse_event(const std::string& line, EvidenceEvent& ev) {
    if (line.empty() || line.front() != '{') return false;

    ev.schema_version          = extract_string(line, "schema_version");
    ev.event_id                = extract_string(line, "event_id");
    ev.kind                    = parse_kind(extract_string(line, "kind"));
    ev.monotonic_timestamp_ns  = extract_int64(line, "monotonic_timestamp_ns");
    ev.wall_clock_iso          = extract_string(line, "wall_clock_iso");
    ev.component_version       = extract_string(line, "component_version");
    ev.component_id            = extract_string(line, "component_id");
    ev.payload_json            = extract_string(line, "payload_json");
    ev.payload_hash            = extract_string(line, "payload_hash");
    ev.previous_event_hash     = extract_string(line, "previous_event_hash");
    ev.event_hash              = extract_string(line, "event_hash");

    if (has_key(line, "action_id"))      ev.action_id      = extract_string(line, "action_id");
    if (has_key(line, "decision_id"))    ev.decision_id    = extract_string(line, "decision_id");
    if (has_key(line, "robot_id"))       ev.robot_id       = extract_string(line, "robot_id");
    if (has_key(line, "mission_id"))     ev.mission_id     = extract_string(line, "mission_id");
    if (has_key(line, "observation_id")) ev.observation_id = extract_string(line, "observation_id");
    if (has_key(line, "policy_version")) ev.policy_version = extract_string(line, "policy_version");
    if (has_key(line, "policy_hash"))    ev.policy_hash    = extract_string(line, "policy_hash");

    if (has_key(line, "verdict")) {
        ev.verdict = parse_verdict(extract_string(line, "verdict"));
    }

    for (const auto& rc_str : extract_string_array(line, "reason_codes")) {
        auto rc = parse_reason_code(rc_str);
        if (rc) ev.reason_codes.push_back(*rc);
    }

    return !ev.event_id.empty();
}

// ---------------------------------------------------------------------------
// Core verification logic shared by both overloads
// ---------------------------------------------------------------------------
VerificationResult verify_sequence(const std::vector<EvidenceEvent>& events) {
    VerificationResult result;
    result.total_events = events.size();

    static constexpr const char* GENESIS_HASH =
        "0000000000000000000000000000000000000000000000000000000000000000";

    std::string expected_prev_hash = GENESIS_HASH;

    for (size_t i = 0; i < events.size(); ++i) {
        const EvidenceEvent& ev = events[i];

        // 1. Basic validity
        if (!ev.is_valid()) {
            result.chain_intact        = false;
            result.first_invalid_index = i;
            result.first_invalid_event_id = ev.event_id;
            result.error_description   = "Event at index " + std::to_string(i) +
                                         " failed is_valid() check";
            return result;
        }

        // 2. Check previous_event_hash matches expected
        if (ev.previous_event_hash != expected_prev_hash) {
            result.chain_intact        = false;
            result.first_invalid_index = i;
            result.first_invalid_event_id = ev.event_id;
            result.error_description   = "Event at index " + std::to_string(i) +
                                         " has wrong previous_event_hash";
            return result;
        }

        // 3. Recompute event_hash and compare
        const std::string recomputed = sha256_hex(canonical_serialize_for_hash(ev));
        if (recomputed != ev.event_hash) {
            result.chain_intact        = false;
            result.first_invalid_index = i;
            result.first_invalid_event_id = ev.event_id;
            result.error_description   = "Event at index " + std::to_string(i) +
                                         " has wrong event_hash (possible tampering)";
            return result;
        }

        expected_prev_hash = ev.event_hash;
    }

    result.chain_intact = true;
    return result;
}

}  // namespace

// ---------------------------------------------------------------------------
// EvidenceVerifier — file overload
// ---------------------------------------------------------------------------
VerificationResult EvidenceVerifier::verify(const std::string& file_path) const {
    VerificationResult result;

    std::ifstream f(file_path);
    if (!f.is_open()) {
        result.chain_intact       = false;
        result.error_description  = "Cannot open file: " + file_path;
        return result;
    }

    std::vector<EvidenceEvent> events;
    std::string line;
    size_t line_no = 0;
    while (std::getline(f, line)) {
        ++line_no;
        if (line.empty()) continue;

        EvidenceEvent ev;
        if (!parse_event(line, ev)) {
            result.chain_intact        = false;
            result.first_invalid_index = events.size();
            result.error_description   = "Failed to parse JSON at line " +
                                         std::to_string(line_no);
            return result;
        }
        events.push_back(std::move(ev));
    }

    return verify_sequence(events);
}

// ---------------------------------------------------------------------------
// EvidenceVerifier — in-memory overload
// ---------------------------------------------------------------------------
VerificationResult EvidenceVerifier::verify(const std::vector<EvidenceEvent>& events) const {
    return verify_sequence(events);
}

}  // namespace zg::evidence
