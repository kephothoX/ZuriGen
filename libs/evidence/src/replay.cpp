#include "zg/evidence/replay.hpp"
#include "zg/evidence/verifier.hpp"
#include "zg/evidence/event.hpp"
#include "zg/domain/enums.hpp"
#include <fstream>
#include <string>
#include <vector>

namespace zg::evidence {

namespace {

// Pull DECISION events from a list in encounter order.
std::vector<const EvidenceEvent*> decision_events(const std::vector<EvidenceEvent>& events) {
    std::vector<const EvidenceEvent*> out;
    for (const auto& ev : events) {
        if (ev.kind == EventKind::DECISION) {
            out.push_back(&ev);
        }
    }
    return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// load_replay_input
// ---------------------------------------------------------------------------
ReplayInput load_replay_input(const std::string& file_path) {
    ReplayInput input;

    // Verify first so we only load a chain-intact file
    EvidenceVerifier verifier;
    const VerificationResult vr = verifier.verify(file_path);
    if (!vr.chain_intact) {
        // Return empty input; caller must handle chain_intact == false
        return input;
    }

    // Re-read the file to populate original_events
    std::ifstream f(file_path);
    if (!f.is_open()) return input;

    // We need the parse_event helper from verifier.cpp — but that is in an
    // anonymous namespace there.  Instead, we re-open the already-verified
    // file and use the verifier to load events.  The simplest approach that
    // avoids duplication: expose nothing extra; just re-verify which also
    // populates the VerificationResult.  For replay we need the actual event
    // structs.  Since verifier.cpp's parse_event is anonymous we cannot call
    // it.  We work around this by writing the JSONL to a temporary in-memory
    // buffer and use the in-memory verify overload to get back the events.
    //
    // Practical solution: re-read lines and populate a local events vector
    // using only the PUBLIC EvidenceEvent fields that the writer set.
    // This duplicates the parse logic minimally.

    // --- minimal parser inline (same logic as verifier.cpp anonymous ns) ---
    auto extract = [](const std::string& json, const std::string& key) -> std::string {
        const std::string needle = "\"" + key + "\":\"";
        auto pos = json.find(needle);
        if (pos == std::string::npos) return {};
        pos += needle.size();
        std::string out;
        bool esc = false;
        for (size_t i = pos; i < json.size(); ++i) {
            char c = json[i];
            if (esc) { out += c; esc = false; }
            else if (c == '\\') { esc = true; }
            else if (c == '"') { break; }
            else { out += c; }
        }
        return out;
    };

    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line.front() != '{') continue;

        EvidenceEvent ev;
        // Fill the fields we care about for replay metadata
        ev.schema_version = extract(line, "schema_version");
        if (ev.schema_version.empty()) ev.schema_version = "1.0";
        ev.event_id = extract(line, "event_id");
        ev.event_hash = extract(line, "event_hash");
        ev.previous_event_hash = extract(line, "previous_event_hash");
        ev.wall_clock_iso = extract(line, "wall_clock_iso");
        ev.component_id = extract(line, "component_id");
        ev.component_version = extract(line, "component_version");
        ev.payload_json = extract(line, "payload_json");
        ev.payload_hash = extract(line, "payload_hash");

        const std::string kind_str = extract(line, "kind");
        if      (kind_str == "PROPOSAL")          ev.kind = EventKind::PROPOSAL;
        else if (kind_str == "OBSERVATION_BATCH")  ev.kind = EventKind::OBSERVATION_BATCH;
        else if (kind_str == "DECISION")           ev.kind = EventKind::DECISION;
        else if (kind_str == "EXECUTION")          ev.kind = EventKind::EXECUTION;
        else if (kind_str == "FAULT_INJECTION")    ev.kind = EventKind::FAULT_INJECTION;
        else if (kind_str == "RESET")              ev.kind = EventKind::RESET;
        else if (kind_str == "SERVICE_HEALTH")     ev.kind = EventKind::SERVICE_HEALTH;
        else if (kind_str == "REPLAY_RESULT")      ev.kind = EventKind::REPLAY_RESULT;
        else if (kind_str == "EVIDENCE_INTEGRITY") ev.kind = EventKind::EVIDENCE_INTEGRITY;
        else                                        ev.kind = EventKind::PROPOSAL;

        // Reconstruct timestamp (bare integer field)
        {
            const std::string tkey = "\"monotonic_timestamp_ns\":";
            auto pos = line.find(tkey);
            if (pos != std::string::npos) {
                pos += tkey.size();
                bool neg = false;
                if (line[pos] == '-') { neg = true; ++pos; }
                int64_t val = 0;
                while (pos < line.size() && line[pos] >= '0' && line[pos] <= '9') {
                    val = val * 10 + (line[pos] - '0');
                    ++pos;
                }
                ev.monotonic_timestamp_ns = neg ? -val : val;
            }
        }

        // Optional fields
        auto has = [&](const std::string& k) {
            return line.find("\"" + k + "\":") != std::string::npos;
        };
        if (has("action_id"))      ev.action_id      = extract(line, "action_id");
        if (has("decision_id"))    ev.decision_id    = extract(line, "decision_id");
        if (has("robot_id"))       ev.robot_id       = extract(line, "robot_id");
        if (has("mission_id"))     ev.mission_id     = extract(line, "mission_id");
        if (has("observation_id")) ev.observation_id = extract(line, "observation_id");
        if (has("policy_version")) ev.policy_version = extract(line, "policy_version");
        if (has("policy_hash"))    ev.policy_hash    = extract(line, "policy_hash");

        const std::string verdict_str = extract(line, "verdict");
        if (!verdict_str.empty()) {
            if      (verdict_str == "PERMIT")        ev.verdict = zg::domain::Verdict::PERMIT;
            else if (verdict_str == "REJECT")        ev.verdict = zg::domain::Verdict::REJECT;
            else if (verdict_str == "STOP_REQUESTED") ev.verdict = zg::domain::Verdict::STOP_REQUESTED;
            else if (verdict_str == "INDETERMINATE") ev.verdict = zg::domain::Verdict::INDETERMINATE;
        }

        // Capture policy metadata for the replay input from first event that has it
        if (input.policy_version.empty() && ev.policy_version) {
            input.policy_version = *ev.policy_version;
        }
        if (input.policy_hash.empty() && ev.policy_hash) {
            input.policy_hash = *ev.policy_hash;
        }
        if (input.scenario_id.empty() && ev.mission_id) {
            input.scenario_id = *ev.mission_id;
        }

        input.original_events.push_back(std::move(ev));
    }

    return input;
}

// ---------------------------------------------------------------------------
// compare_replay
// ---------------------------------------------------------------------------
ReplayResult compare_replay(
    const std::vector<EvidenceEvent>& original,
    const std::vector<EvidenceEvent>& replayed)
{
    ReplayResult result;

    const auto orig_decisions    = decision_events(original);
    const auto replayed_decisions = decision_events(replayed);

    const size_t n = std::min(orig_decisions.size(), replayed_decisions.size());
    result.compared_decisions = n;

    bool verdicts_ok = true;
    bool codes_ok    = true;

    for (size_t i = 0; i < n; ++i) {
        const EvidenceEvent& orig = *orig_decisions[i];
        const EvidenceEvent& rep  = *replayed_decisions[i];

        // Compare verdict
        if (orig.verdict != rep.verdict) {
            verdicts_ok = false;
            const auto ov = orig.verdict   ? std::string(zg::domain::to_string(*orig.verdict)) : "none";
            const auto rv = rep.verdict    ? std::string(zg::domain::to_string(*rep.verdict))  : "none";
            result.mismatches.push_back(
                "Decision[" + std::to_string(i) + "] verdict mismatch: original=" +
                ov + " replayed=" + rv);
        }

        // Compare reason_codes (order-sensitive per spec)
        if (orig.reason_codes != rep.reason_codes) {
            codes_ok = false;
            result.mismatches.push_back(
                "Decision[" + std::to_string(i) + "] reason_codes mismatch");
        }
    }

    // If the counts differ, that is itself a mismatch
    if (orig_decisions.size() != replayed_decisions.size()) {
        verdicts_ok = false;
        result.mismatches.push_back(
            "Decision count mismatch: original=" +
            std::to_string(orig_decisions.size()) +
            " replayed=" + std::to_string(replayed_decisions.size()));
    }

    result.verdicts_match     = verdicts_ok;
    result.reason_codes_match = codes_ok;
    return result;
}

}  // namespace zg::evidence
