#pragma once
#include <string>
#include <memory>
#include "zg/evidence/event.hpp"

namespace zg::evidence {

class EvidenceWriter {
public:
    // Open or create a JSONL evidence file.
    // Each line is one canonical-serialized EvidenceEvent.
    explicit EvidenceWriter(std::string file_path);
    ~EvidenceWriter();

    // Non-copyable, movable
    EvidenceWriter(const EvidenceWriter&) = delete;
    EvidenceWriter& operator=(const EvidenceWriter&) = delete;
    EvidenceWriter(EvidenceWriter&&) noexcept;
    EvidenceWriter& operator=(EvidenceWriter&&) noexcept;

    // Append event to chain (sets event_hash and previous_event_hash).
    // Returns false if write fails.
    bool append(EvidenceEvent event);

    // Flush and close
    void close();

    [[nodiscard]] size_t event_count() const;
    [[nodiscard]] const std::string& last_event_hash() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace zg::evidence
