#pragma once
#include <string>
#include <vector>
#include "zg/evidence/event.hpp"
#include "zg/evidence/verifier.hpp"

namespace zg::reporting {

struct ReportMetadata {
    std::string commit_hash;
    std::string build_date;
    std::string host_os;
    std::string compiler;
    std::string cmake_version;
    std::string target_identity;  // "HOST SIMULATION" or "QNX 8.0 / QEMU"
    std::string policy_id;
    std::string policy_version;
    std::string policy_hash;
    std::string scenario_id;
    std::string limitations;  // mandatory safety disclaimer
};

class ReportBuilder {
public:
    explicit ReportBuilder(ReportMetadata metadata);

    // Build Markdown report from evidence events
    [[nodiscard]] std::string build_markdown(
        const std::vector<zg::evidence::EvidenceEvent>& events,
        const zg::evidence::VerificationResult& integrity) const;

    // Build HTML report (single self-contained file)
    [[nodiscard]] std::string build_html(
        const std::vector<zg::evidence::EvidenceEvent>& events,
        const zg::evidence::VerificationResult& integrity) const;

    // Build machine-readable JSON evidence export
    [[nodiscard]] std::string build_json_export(
        const std::vector<zg::evidence::EvidenceEvent>& events,
        const zg::evidence::VerificationResult& integrity) const;

private:
    ReportMetadata metadata_;

    [[nodiscard]] std::string format_verdict_summary(
        const std::vector<zg::evidence::EvidenceEvent>& events) const;

    [[nodiscard]] std::string format_event_timeline(
        const std::vector<zg::evidence::EvidenceEvent>& events) const;
};

}  // namespace zg::reporting
