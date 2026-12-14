#include "zg/reporting/report_builder.hpp"
#include "zg/evidence/event.hpp"
#include "zg/evidence/verifier.hpp"
#include "zg/domain/enums.hpp"
#include <sstream>
#include <string>
#include <vector>
#include <cstddef>

namespace zg::reporting {

namespace {

// HTML-escape a string for safe embedding in HTML text content.
std::string html_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        switch (c) {
            case '&':  out += "&amp;";  break;
            case '<':  out += "&lt;";   break;
            case '>':  out += "&gt;";   break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&#39;";  break;
            default:   out += static_cast<char>(c); break;
        }
    }
    return out;
}

// JSON-escape a string for embedding as a JSON string value.
std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20u) {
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

std::string json_str(const std::string& s) {
    return "\"" + json_escape(s) + "\"";
}

const char* verdict_icon(zg::domain::Verdict v) noexcept {
    switch (v) {
        case zg::domain::Verdict::PERMIT:        return "✓";
        case zg::domain::Verdict::REJECT:        return "✗";
        case zg::domain::Verdict::STOP_REQUESTED: return "⚠";
        case zg::domain::Verdict::INDETERMINATE: return "?";
    }
    return "?";
}

const char* verdict_css_class(zg::domain::Verdict v) noexcept {
    switch (v) {
        case zg::domain::Verdict::PERMIT:        return "verdict-permit";
        case zg::domain::Verdict::REJECT:        return "verdict-reject";
        case zg::domain::Verdict::STOP_REQUESTED: return "verdict-stop";
        case zg::domain::Verdict::INDETERMINATE: return "verdict-indet";
    }
    return "verdict-indet";
}

const char* event_kind_name(zg::evidence::EventKind k) noexcept {
    switch (k) {
        case zg::evidence::EventKind::PROPOSAL:          return "PROPOSAL";
        case zg::evidence::EventKind::OBSERVATION_BATCH: return "OBSERVATION_BATCH";
        case zg::evidence::EventKind::DECISION:          return "DECISION";
        case zg::evidence::EventKind::EXECUTION:         return "EXECUTION";
        case zg::evidence::EventKind::FAULT_INJECTION:   return "FAULT_INJECTION";
        case zg::evidence::EventKind::RESET:             return "RESET";
        case zg::evidence::EventKind::SERVICE_HEALTH:    return "SERVICE_HEALTH";
        case zg::evidence::EventKind::REPLAY_RESULT:     return "REPLAY_RESULT";
        case zg::evidence::EventKind::EVIDENCE_INTEGRITY:return "EVIDENCE_INTEGRITY";
    }
    return "UNKNOWN";
}

// Count verdicts across all DECISION events.
struct VerdictCounts {
    size_t permit{0};
    size_t reject{0};
    size_t stop{0};
    size_t indet{0};
    size_t total{0};
};

VerdictCounts count_verdicts(const std::vector<zg::evidence::EvidenceEvent>& events) {
    VerdictCounts c;
    for (const auto& ev : events) {
        if (ev.kind != zg::evidence::EventKind::DECISION) continue;
        ++c.total;
        if (!ev.verdict) { ++c.indet; continue; }
        switch (*ev.verdict) {
            case zg::domain::Verdict::PERMIT:        ++c.permit; break;
            case zg::domain::Verdict::REJECT:        ++c.reject; break;
            case zg::domain::Verdict::STOP_REQUESTED: ++c.stop;  break;
            case zg::domain::Verdict::INDETERMINATE: ++c.indet;  break;
        }
    }
    return c;
}

}  // namespace

// ---------------------------------------------------------------------------
// ReportBuilder
// ---------------------------------------------------------------------------
ReportBuilder::ReportBuilder(ReportMetadata metadata)
    : metadata_(std::move(metadata))
{}

// ---------------------------------------------------------------------------
// format_verdict_summary (Markdown helper)
// ---------------------------------------------------------------------------
std::string ReportBuilder::format_verdict_summary(
    const std::vector<zg::evidence::EvidenceEvent>& events) const
{
    const auto vc = count_verdicts(events);
    std::ostringstream ss;
    ss << "| Verdict | Count |\n"
       << "|---------|-------|\n"
       << "| ✓ PERMIT | " << vc.permit << " |\n"
       << "| ✗ REJECT | " << vc.reject << " |\n"
       << "| ⚠ STOP_REQUESTED | " << vc.stop << " |\n"
       << "| ? INDETERMINATE | " << vc.indet << " |\n"
       << "| **Total decisions** | **" << vc.total << "** |\n";
    return ss.str();
}

// ---------------------------------------------------------------------------
// format_event_timeline (Markdown helper)
// ---------------------------------------------------------------------------
std::string ReportBuilder::format_event_timeline(
    const std::vector<zg::evidence::EvidenceEvent>& events) const
{
    std::ostringstream ss;
    ss << "| # | Kind | Timestamp (ns) | Verdict | Event ID |\n"
       << "|---|------|----------------|---------|----------|\n";

    for (size_t i = 0; i < events.size(); ++i) {
        const auto& ev = events[i];
        std::string verdict_str = "-";
        if (ev.verdict) {
            verdict_str = std::string(verdict_icon(*ev.verdict)) + " " +
                          std::string(zg::domain::to_string(*ev.verdict));
        }
        ss << "| " << i
           << " | " << event_kind_name(ev.kind)
           << " | " << ev.monotonic_timestamp_ns
           << " | " << verdict_str
           << " | `" << ev.event_id << "` |\n";
    }
    return ss.str();
}

// ---------------------------------------------------------------------------
// build_markdown
// ---------------------------------------------------------------------------
std::string ReportBuilder::build_markdown(
    const std::vector<zg::evidence::EvidenceEvent>& events,
    const zg::evidence::VerificationResult& integrity) const
{
    std::ostringstream md;
    md << "# ZuriGen MedAssist — Evidence Report\n\n";

    // Simulation banner
    md << "> **⚠ SIMULATION — NO PHYSICAL ROBOT CONTROL**\n"
       << "> " << metadata_.limitations << "\n\n";

    // Build metadata
    md << "## Build & Environment\n\n"
       << "| Field | Value |\n"
       << "|-------|-------|\n"
       << "| Target identity | " << metadata_.target_identity << " |\n"
       << "| Commit hash | `" << metadata_.commit_hash << "` |\n"
       << "| Build date | " << metadata_.build_date << " |\n"
       << "| Host OS | " << metadata_.host_os << " |\n"
       << "| Compiler | " << metadata_.compiler << " |\n"
       << "| CMake version | " << metadata_.cmake_version << " |\n\n";

    // Policy metadata
    md << "## Policy\n\n"
       << "| Field | Value |\n"
       << "|-------|-------|\n"
       << "| Policy ID | " << metadata_.policy_id << " |\n"
       << "| Policy version | " << metadata_.policy_version << " |\n"
       << "| Policy hash | `" << metadata_.policy_hash << "` |\n"
       << "| Scenario ID | " << metadata_.scenario_id << " |\n\n";

    // Integrity check
    md << "## Evidence Integrity\n\n";
    if (integrity.chain_intact) {
        md << "**Status: INTACT** — all " << integrity.total_events
           << " records verified.\n\n";
    } else {
        md << "**Status: ⚠ COMPROMISED** — chain broken at index "
           << integrity.first_invalid_index;
        if (!integrity.first_invalid_event_id.empty()) {
            md << " (event ID `" << integrity.first_invalid_event_id << "`)";
        }
        md << "\n\n> " << integrity.error_description << "\n\n";
    }

    // Verdict summary
    md << "## Verdict Summary\n\n" << format_verdict_summary(events) << "\n";

    // Event timeline
    md << "## Event Timeline\n\n" << format_event_timeline(events) << "\n";

    // Safety disclaimer
    md << "---\n\n"
       << "_This prototype demonstrates policy-enforced supervision in a controlled "
          "simulation and records the evidence behind each decision. "
          "It is NOT a certified medical device and must not be used to control "
          "physical equipment._\n";

    return md.str();
}

// ---------------------------------------------------------------------------
// build_html
// ---------------------------------------------------------------------------
std::string ReportBuilder::build_html(
    const std::vector<zg::evidence::EvidenceEvent>& events,
    const zg::evidence::VerificationResult& integrity) const
{
    const auto vc = count_verdicts(events);

    std::ostringstream h;
    h << R"(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ZuriGen MedAssist &mdash; Evidence Report</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:-apple-system,"Segoe UI",system-ui,sans-serif;font-size:14px;
  line-height:1.6;background:#f7f8fa;color:#1f2328}
.container{max-width:900px;margin:0 auto;padding:24px}
.banner{background:#b91c1c;color:#fff;padding:12px 20px;border-radius:6px;
  font-size:15px;font-weight:700;text-align:center;margin-bottom:20px;
  letter-spacing:.5px}
.banner-warn{background:#d97706;color:#fff;padding:10px 18px;border-radius:6px;
  font-size:13px;text-align:center;margin-bottom:20px}
h1{font-size:22px;font-weight:700;margin-bottom:4px}
h2{font-size:16px;font-weight:600;margin:24px 0 10px;border-bottom:1px solid #e5e7eb;
  padding-bottom:4px}
.subtitle{font-size:13px;color:#57606a;margin-bottom:20px}
table{width:100%;border-collapse:collapse;font-size:13px;margin-bottom:16px}
th{background:#f7f8fa;text-align:left;padding:7px 10px;border:1px solid #e5e7eb;
  font-weight:600}
td{padding:6px 10px;border:1px solid #e5e7eb;vertical-align:top;word-break:break-all}
tr:nth-child(even) td{background:#fafafa}
.chip{display:inline-block;padding:2px 8px;border-radius:12px;font-size:12px;
  font-weight:600}
.verdict-permit{background:#dcfce7;color:#166534}
.verdict-reject{background:#fee2e2;color:#991b1b}
.verdict-stop{background:#fef9c3;color:#854d0e}
.verdict-indet{background:#ede9fe;color:#4c1d95}
.integrity-ok{background:#dcfce7;color:#166534;padding:10px 14px;border-radius:6px;
  font-weight:600;margin-bottom:12px}
.integrity-fail{background:#fee2e2;color:#991b1b;padding:10px 14px;border-radius:6px;
  font-weight:600;margin-bottom:12px}
.meta-grid{display:grid;grid-template-columns:1fr 1fr;gap:16px;margin-bottom:16px}
.meta-card{background:#fff;border:1px solid #e5e7eb;border-radius:6px;padding:14px}
.meta-card dt{font-weight:600;font-size:12px;color:#57606a;text-transform:uppercase;
  letter-spacing:.4px}
.meta-card dd{font-size:13px;word-break:break-all;margin-top:2px}
.summary-row{display:flex;gap:12px;flex-wrap:wrap;margin-bottom:16px}
.summary-card{background:#fff;border:1px solid #e5e7eb;border-radius:6px;
  padding:12px 20px;text-align:center;min-width:100px}
.summary-card .num{font-size:28px;font-weight:700;line-height:1.1}
.summary-card .lbl{font-size:11px;color:#57606a;text-transform:uppercase;
  letter-spacing:.4px;margin-top:2px}
.disclaimer{background:#fff;border:1px solid #e5e7eb;border-radius:6px;
  padding:14px;font-size:12px;color:#57606a;margin-top:24px}
code{font-family:monospace;font-size:12px;background:#f1f5f9;
  padding:1px 4px;border-radius:3px;word-break:break-all}
.footer{text-align:center;font-size:11px;color:#57606a;margin-top:32px;
  padding-top:12px;border-top:1px solid #e5e7eb}
</style>
</head>
<body>
<div class="container">
)";

    // Simulation banner
    h << "<div class=\"banner\">⚠ SIMULATION &mdash; NO PHYSICAL ROBOT CONTROL</div>\n";

    // Title
    h << "<h1>ZuriGen MedAssist &mdash; Evidence Report</h1>\n"
      << "<p class=\"subtitle\">Target: "
      << html_escape(metadata_.target_identity)
      << " &nbsp;|&nbsp; Scenario: "
      << html_escape(metadata_.scenario_id)
      << " &nbsp;|&nbsp; Generated: "
      << html_escape(metadata_.build_date)
      << "</p>\n";

    // Integrity banner
    if (integrity.chain_intact) {
        h << "<div class=\"integrity-ok\">&#10003; Evidence chain INTACT &mdash; "
          << integrity.total_events << " records verified</div>\n";
    } else {
        h << "<div class=\"integrity-fail\">&#9888; Evidence chain COMPROMISED &mdash; "
          << "first invalid index: " << integrity.first_invalid_index;
        if (!integrity.first_invalid_event_id.empty()) {
            h << " (event <code>"
              << html_escape(integrity.first_invalid_event_id) << "</code>)";
        }
        h << "<br><small>" << html_escape(integrity.error_description) << "</small></div>\n";
    }

    // Verdict summary cards
    h << "<h2>Verdict Summary</h2>\n<div class=\"summary-row\">\n";
    h << "<div class=\"summary-card\"><div class=\"num verdict-permit\">" << vc.permit
      << "</div><div class=\"lbl\">&#10003; Permit</div></div>\n";
    h << "<div class=\"summary-card\"><div class=\"num verdict-reject\">" << vc.reject
      << "</div><div class=\"lbl\">&#10007; Reject</div></div>\n";
    h << "<div class=\"summary-card\"><div class=\"num verdict-stop\">" << vc.stop
      << "</div><div class=\"lbl\">&#9888; Stop</div></div>\n";
    h << "<div class=\"summary-card\"><div class=\"num verdict-indet\">" << vc.indet
      << "</div><div class=\"lbl\">? Indet.</div></div>\n";
    h << "<div class=\"summary-card\"><div class=\"num\">" << vc.total
      << "</div><div class=\"lbl\">Total decisions</div></div>\n";
    h << "</div>\n";

    // Build & Policy metadata
    h << "<h2>Build &amp; Policy</h2>\n<div class=\"meta-grid\">\n";

    // Build card
    h << "<div class=\"meta-card\"><dl>\n";
    h << "<dt>Commit</dt><dd><code>" << html_escape(metadata_.commit_hash) << "</code></dd>\n";
    h << "<dt>Build date</dt><dd>" << html_escape(metadata_.build_date) << "</dd>\n";
    h << "<dt>Host OS</dt><dd>" << html_escape(metadata_.host_os) << "</dd>\n";
    h << "<dt>Compiler</dt><dd>" << html_escape(metadata_.compiler) << "</dd>\n";
    h << "<dt>CMake</dt><dd>" << html_escape(metadata_.cmake_version) << "</dd>\n";
    h << "</dl></div>\n";

    // Policy card
    h << "<div class=\"meta-card\"><dl>\n";
    h << "<dt>Policy ID</dt><dd>" << html_escape(metadata_.policy_id) << "</dd>\n";
    h << "<dt>Policy version</dt><dd>" << html_escape(metadata_.policy_version) << "</dd>\n";
    h << "<dt>Policy hash</dt><dd><code>" << html_escape(metadata_.policy_hash) << "</code></dd>\n";
    h << "<dt>Scenario ID</dt><dd>" << html_escape(metadata_.scenario_id) << "</dd>\n";
    h << "</dl></div>\n";
    h << "</div>\n";

    // Event timeline table
    h << "<h2>Event Timeline (" << events.size() << " events)</h2>\n"
      << "<table>\n"
      << "<thead><tr><th>#</th><th>Kind</th><th>Timestamp (ns)</th>"
         "<th>Verdict</th><th>Event ID</th></tr></thead>\n"
      << "<tbody>\n";

    for (size_t i = 0; i < events.size(); ++i) {
        const auto& ev = events[i];
        h << "<tr><td>" << i << "</td>"
          << "<td>" << event_kind_name(ev.kind) << "</td>"
          << "<td>" << ev.monotonic_timestamp_ns << "</td><td>";

        if (ev.verdict) {
            const char* cls  = verdict_css_class(*ev.verdict);
            const char* icon = verdict_icon(*ev.verdict);
            h << "<span class=\"chip " << cls << "\">"
              << icon << " "
              << zg::domain::to_string(*ev.verdict)
              << "</span>";
        } else {
            h << "<span style=\"color:#57606a\">-</span>";
        }
        h << "</td><td><code>" << html_escape(ev.event_id) << "</code></td></tr>\n";
    }

    h << "</tbody></table>\n";

    // Safety disclaimer
    h << "<div class=\"disclaimer\">"
      << "<strong>Safety Disclaimer:</strong> "
      << "This prototype demonstrates policy-enforced supervision in a controlled "
         "simulation and records the evidence behind each decision. "
         "It is NOT a certified medical device and must not be used to control "
         "physical equipment. "
      << html_escape(metadata_.limitations)
      << "</div>\n";

    h << "<div class=\"footer\">Made with IBM Bob</div>\n";
    h << "</div>\n</body>\n</html>\n";

    return h.str();
}

// ---------------------------------------------------------------------------
// build_json_export
// ---------------------------------------------------------------------------
std::string ReportBuilder::build_json_export(
    const std::vector<zg::evidence::EvidenceEvent>& events,
    const zg::evidence::VerificationResult& integrity) const
{
    std::ostringstream j;
    j << "{\n"
      << "  \"report_format_version\": \"1.0\",\n"
      << "  \"metadata\": {\n"
      << "    \"commit_hash\": "    << json_str(metadata_.commit_hash)    << ",\n"
      << "    \"build_date\": "     << json_str(metadata_.build_date)     << ",\n"
      << "    \"host_os\": "        << json_str(metadata_.host_os)        << ",\n"
      << "    \"compiler\": "       << json_str(metadata_.compiler)       << ",\n"
      << "    \"cmake_version\": "  << json_str(metadata_.cmake_version)  << ",\n"
      << "    \"target_identity\": "<< json_str(metadata_.target_identity)<< ",\n"
      << "    \"policy_id\": "      << json_str(metadata_.policy_id)      << ",\n"
      << "    \"policy_version\": " << json_str(metadata_.policy_version) << ",\n"
      << "    \"policy_hash\": "    << json_str(metadata_.policy_hash)    << ",\n"
      << "    \"scenario_id\": "    << json_str(metadata_.scenario_id)    << ",\n"
      << "    \"limitations\": "    << json_str(metadata_.limitations)    << "\n"
      << "  },\n"
      << "  \"integrity\": {\n"
      << "    \"chain_intact\": "   << (integrity.chain_intact ? "true" : "false") << ",\n"
      << "    \"total_events\": "   << integrity.total_events  << ",\n"
      << "    \"first_invalid_index\": "
      << (integrity.first_invalid_index == SIZE_MAX
              ? "null"
              : std::to_string(integrity.first_invalid_index))
      << ",\n"
      << "    \"first_invalid_event_id\": "
      << json_str(integrity.first_invalid_event_id) << ",\n"
      << "    \"error_description\": " << json_str(integrity.error_description) << "\n"
      << "  },\n"
      << "  \"verdict_summary\": {\n";

    const auto vc = count_verdicts(events);
    j << "    \"permit\": "        << vc.permit << ",\n"
      << "    \"reject\": "        << vc.reject << ",\n"
      << "    \"stop_requested\": "<< vc.stop   << ",\n"
      << "    \"indeterminate\": " << vc.indet  << ",\n"
      << "    \"total_decisions\": "<< vc.total << "\n"
      << "  },\n"
      << "  \"events\": [\n";

    for (size_t i = 0; i < events.size(); ++i) {
        const auto& ev = events[i];
        if (i != 0) j << ",\n";
        j << "    {\n"
          << "      \"index\": "            << i                              << ",\n"
          << "      \"event_id\": "         << json_str(ev.event_id)          << ",\n"
          << "      \"kind\": "             << json_str(event_kind_name(ev.kind)) << ",\n"
          << "      \"monotonic_timestamp_ns\": " << ev.monotonic_timestamp_ns << ",\n"
          << "      \"wall_clock_iso\": "   << json_str(ev.wall_clock_iso)    << ",\n"
          << "      \"component_id\": "     << json_str(ev.component_id)      << ",\n"
          << "      \"payload_hash\": "     << json_str(ev.payload_hash)      << ",\n"
          << "      \"previous_event_hash\":" << json_str(ev.previous_event_hash) << ",\n"
          << "      \"event_hash\": "       << json_str(ev.event_hash);

        if (ev.verdict) {
            j << ",\n      \"verdict\": "
              << json_str(std::string(zg::domain::to_string(*ev.verdict)));
        }
        if (ev.action_id)      j << ",\n      \"action_id\": "   << json_str(*ev.action_id);
        if (ev.decision_id)    j << ",\n      \"decision_id\": " << json_str(*ev.decision_id);
        if (ev.robot_id)       j << ",\n      \"robot_id\": "    << json_str(*ev.robot_id);
        if (ev.mission_id)     j << ",\n      \"mission_id\": "  << json_str(*ev.mission_id);
        if (ev.policy_version) j << ",\n      \"policy_version\": " << json_str(*ev.policy_version);
        if (ev.policy_hash)    j << ",\n      \"policy_hash\": " << json_str(*ev.policy_hash);

        if (!ev.reason_codes.empty()) {
            j << ",\n      \"reason_codes\": [";
            for (size_t ri = 0; ri < ev.reason_codes.size(); ++ri) {
                if (ri != 0) j << ",";
                j << json_str(std::string(zg::domain::to_string(ev.reason_codes[ri])));
            }
            j << "]";
        }

        j << "\n    }";
    }

    j << "\n  ]\n}\n";
    return j.str();
}

}  // namespace zg::reporting
