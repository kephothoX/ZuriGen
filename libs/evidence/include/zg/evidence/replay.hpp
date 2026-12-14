#pragma once
#include <string>
#include <vector>
#include "zg/evidence/event.hpp"

namespace zg::evidence {

struct ReplayInput {
    std::string scenario_id;
    std::string policy_hash;
    std::string policy_version;
    std::vector<EvidenceEvent> original_events;
};

struct ReplayResult {
    bool verdicts_match{false};
    bool reason_codes_match{false};
    std::vector<std::string> mismatches;  // descriptions of any mismatches
    size_t compared_decisions{0};
};

// Extract replay-relevant inputs from a verified evidence file
[[nodiscard]] ReplayInput load_replay_input(const std::string& file_path);

// Compare replay result to recorded decisions
[[nodiscard]] ReplayResult compare_replay(
    const std::vector<EvidenceEvent>& original,
    const std::vector<EvidenceEvent>& replayed);

}  // namespace zg::evidence
