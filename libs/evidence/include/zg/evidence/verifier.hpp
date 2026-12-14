#pragma once
#include <string>
#include <vector>
#include <cstddef>
#include "zg/evidence/event.hpp"

namespace zg::evidence {

struct VerificationResult {
    bool chain_intact{false};
    size_t total_events{0};
    size_t first_invalid_index{SIZE_MAX};  // SIZE_MAX if all valid
    std::string first_invalid_event_id;
    std::string error_description;
};

class EvidenceVerifier {
public:
    // Load and verify a JSONL evidence file.
    // Checks: sequential hash chain, non-empty IDs, schema versions.
    [[nodiscard]] VerificationResult verify(const std::string& file_path) const;

    // Verify an in-memory sequence of events.
    [[nodiscard]] VerificationResult verify(const std::vector<EvidenceEvent>& events) const;
};

}  // namespace zg::evidence
