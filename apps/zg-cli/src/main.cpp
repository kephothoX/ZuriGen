// ---------------------------------------------------------------------------
// apps/zg-cli/src/main.cpp
//
// ZuriGen MedAssist — command-line supervisor driver.
//
// Commands:
//   run-scenario  <scenario-id>  [--ticks N] [--out evidence.jsonl]
//   run-multi     <scenario-id|list>  [--ticks N]   (several robots, one map)
//   verify        <evidence.jsonl>
//   replay        <evidence.jsonl>
//   report        <evidence.jsonl> [--format md|html|json] [--out report.html]
//
// Scenario IDs: normal-delivery | person-in-path | restricted-zone |
//               emergency-latched | stale-perception
// ---------------------------------------------------------------------------

#include "zg/simulator/hospital_map.hpp"
#include "zg/simulator/scenario_runner.hpp"
#include "zg/simulator/multi_scenarios.hpp"
#include "zg/evidence/writer.hpp"
#include "zg/evidence/verifier.hpp"
#include "zg/evidence/replay.hpp"
#include "zg/evidence/sha256.hpp"
#include "zg/reporting/report_builder.hpp"
#include "zg/domain/enums.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Demo policy constants (mirror demo-policy.json)
// ---------------------------------------------------------------------------

static constexpr const char* kPolicyId      = "demo-hospital-v1";
static constexpr const char* kPolicyVersion = "1.0.0";
static constexpr const char* kPolicyHashVal = "a3f5c2d4e1b09876543210abcdef0123456789abcdef0123456789abcdef0123";
static constexpr const char* kComponentId   = "zg-cli";
static constexpr const char* kComponentVer  = "1.0.0";
static constexpr const char* kSchemaVersion = "1.0";

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static std::string iso_now() {
    std::time_t t = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&t));
    return buf;
}

static int64_t mono_now_ns() {
    using namespace std::chrono;
    return static_cast<int64_t>(
        duration_cast<nanoseconds>(
            steady_clock::now().time_since_epoch()).count());
}

static uint32_t next_id() {
    static uint32_t counter = 0;
    return ++counter;
}

static std::string make_event_id() {
    // Simple deterministic ID: prefix + counter
    return "ev-" + std::to_string(next_id());
}

// Build an EvidenceEvent skeleton
static zg::evidence::EvidenceEvent make_base_event(
    zg::evidence::EventKind kind,
    int64_t                 ts_ns)
{
    zg::evidence::EvidenceEvent ev;
    ev.schema_version        = kSchemaVersion;
    ev.event_id              = make_event_id();
    ev.kind                  = kind;
    ev.monotonic_timestamp_ns = ts_ns;
    ev.wall_clock_iso        = iso_now();
    ev.component_id          = kComponentId;
    ev.component_version     = kComponentVer;
    ev.policy_version        = kPolicyVersion;
    ev.policy_hash           = kPolicyHashVal;
    ev.payload_json          = "{}";
    ev.payload_hash          = zg::evidence::sha256_hex("{}");
    return ev;
}

// Scenario events also carry the scenario id in mission_id: `zg-cli replay`
// reads it back to know which scenario to re-run (see load_replay_input).
static zg::evidence::EvidenceEvent make_scenario_event(
    zg::evidence::EventKind kind,
    int64_t                 ts_ns,
    const std::string&      scenario_id)
{
    auto ev = make_base_event(kind, ts_ns);
    ev.mission_id = scenario_id;
    return ev;
}

// ---------------------------------------------------------------------------
// run_scenario — run one of the named scenarios and write an evidence file
// ---------------------------------------------------------------------------

static int cmd_run_scenario(
    const std::string& scenario_id,
    int                max_ticks,
    const std::string& out_path)
{
    std::cout << "[zg-cli] run-scenario: " << scenario_id << "\n";
    std::cout << "[zg-cli] max_ticks=" << max_ticks
              << "  out=" << out_path << "\n";
    std::cout << "[zg-cli] *** SIMULATION ONLY — NO PHYSICAL ROBOT CONTROL ***\n\n";

    // Create the demo map and scenario runner
    auto map = zg::simulator::make_demo_hospital_map();
    zg::simulator::ScenarioRunner runner(
        std::move(map), kPolicyHashVal, kPolicyVersion);

    // Run the scenario
    auto scenario_events = runner.run_scenario(scenario_id, max_ticks);

    // Open evidence writer
    zg::evidence::EvidenceWriter writer(out_path);

    // Translate ScenarioEventRecords into EvidenceEvents
    for (const auto& rec : scenario_events) {
        // Setup-time events (e.g. fault injection before tick 1) carry
        // simulated time 0, which EvidenceEvent::is_valid() treats as
        // "unset".  Stamp them at 1 ns: still ordered before tick 1.
        const int64_t ts_ns = rec.timestamp_ns > 0 ? rec.timestamp_ns : 1;

        switch (rec.type) {
            case zg::simulator::ScenarioEvent::FAULT_INJECTION: {
                auto ev = make_scenario_event(zg::evidence::EventKind::FAULT_INJECTION, ts_ns, scenario_id);
                ev.payload_json  = "{\"description\":\"" + rec.description + "\"}";
                ev.payload_hash  = zg::evidence::sha256_hex(ev.payload_json);
                writer.append(std::move(ev));
                break;
            }
            case zg::simulator::ScenarioEvent::RESET: {
                auto ev = make_scenario_event(zg::evidence::EventKind::RESET, ts_ns, scenario_id);
                ev.payload_json  = "{\"description\":\"" + rec.description + "\"}";
                ev.payload_hash  = zg::evidence::sha256_hex(ev.payload_json);
                writer.append(std::move(ev));
                break;
            }
            case zg::simulator::ScenarioEvent::PROPOSAL: {
                auto ev = make_scenario_event(zg::evidence::EventKind::PROPOSAL, ts_ns, scenario_id);
                if (rec.action_id) ev.action_id = *rec.action_id;
                ev.payload_json  = "{\"action_id\":\"" + rec.action_id.value_or("") + "\"}";
                ev.payload_hash  = zg::evidence::sha256_hex(ev.payload_json);
                writer.append(std::move(ev));
                break;
            }
            case zg::simulator::ScenarioEvent::DECISION: {
                auto ev = make_scenario_event(zg::evidence::EventKind::DECISION, ts_ns, scenario_id);
                if (rec.action_id)   ev.action_id   = *rec.action_id;
                if (rec.decision_id) ev.decision_id = *rec.decision_id;
                if (rec.verdict)     ev.verdict      = *rec.verdict;
                ev.robot_id = "robot-01";
                ev.payload_json = "{\"verdict\":\"" +
                    std::string(rec.verdict ? zg::domain::to_string(*rec.verdict) : "UNKNOWN") +
                    "\",\"description\":\"" + rec.description + "\"}";
                ev.payload_hash  = zg::evidence::sha256_hex(ev.payload_json);
                writer.append(std::move(ev));
                break;
            }
            case zg::simulator::ScenarioEvent::EXECUTION: {
                auto ev = make_scenario_event(zg::evidence::EventKind::EXECUTION, ts_ns, scenario_id);
                if (rec.action_id) ev.action_id = *rec.action_id;
                ev.payload_json  = "{\"description\":\"" + rec.description + "\"}";
                ev.payload_hash  = zg::evidence::sha256_hex(ev.payload_json);
                writer.append(std::move(ev));
                break;
            }
            default:
                // TICK / OBSERVATION — skip (too noisy for the evidence log)
                break;
        }
    }

    writer.close();

    // Print summary
    std::cout << "[zg-cli] Evidence written: " << writer.event_count()
              << " events → " << out_path << "\n";

    // Verify the chain we just wrote
    zg::evidence::EvidenceVerifier verifier;
    const auto vr = verifier.verify(out_path);
    if (vr.chain_intact) {
        std::cout << "[zg-cli] Evidence chain: INTACT (" << vr.total_events << " events)\n";
    } else {
        std::cerr << "[zg-cli] WARNING: Evidence chain COMPROMISED: "
                  << vr.error_description << "\n";
    }

    // Verdict tally from scenario_events
    size_t permits = 0, rejects = 0, stops = 0, indets = 0;
    for (const auto& rec : scenario_events) {
        if (rec.type != zg::simulator::ScenarioEvent::DECISION) continue;
        if (!rec.verdict) { ++indets; continue; }
        switch (*rec.verdict) {
            case zg::domain::Verdict::PERMIT:         ++permits; break;
            case zg::domain::Verdict::REJECT:         ++rejects; break;
            case zg::domain::Verdict::STOP_REQUESTED: ++stops;   break;
            case zg::domain::Verdict::INDETERMINATE:  ++indets;  break;
        }
    }
    std::cout << "\n[zg-cli] Decision summary:\n"
              << "  PERMIT        : " << permits << "\n"
              << "  REJECT        : " << rejects << "\n"
              << "  STOP_REQUESTED: " << stops   << "\n"
              << "  INDETERMINATE : " << indets  << "\n";

    return 0;
}

// ---------------------------------------------------------------------------
// run-multi — several robots on one map (per-robot e-stop, and a site-wide STOP
// that stops every robot until it is cleared; the clear never lifts a robot's e-stop)
// ---------------------------------------------------------------------------
static int cmd_run_multi(const std::string& scenario_id, int max_ticks) {
    if (scenario_id == "list") {
        for (const auto& s : zg::simulator::multi_scenarios()) {
            std::cout << "  " << s.id;
            for (std::size_t i = s.id.size(); i < 27; ++i) std::cout << ' ';
            std::cout << s.summary << "\n";
        }
        return 0;
    }
    const auto* scenario = zg::simulator::find_multi_scenario(scenario_id);
    if (scenario == nullptr) {
        std::cerr << "[zg-cli] unknown multi-robot scenario '" << scenario_id
                  << "' (try: run-multi list)\n";
        return 1;
    }
    std::cout << "[zg-cli] run-multi: " << scenario->id << " (" << scenario->robots.size()
              << " robots)\n"
              << "[zg-cli] *** SIMULATION ONLY — NO PHYSICAL ROBOT CONTROL ***\n"
              << "[zg-cli] " << scenario->summary << "\n\n";
    // max_ticks 0 = the scenario's own length.
    const auto result = zg::simulator::run_multi_scenario(*scenario, max_ticks);
    for (const auto& o : result.robots) {
        std::cout << "  " << o.robot_id << "  "
                  << (o.arrived ? "ARRIVED" : "NOT ARRIVED") << "  at (" << o.x_m << "," << o.y_m
                  << ")  last verdict " << zg::domain::to_string(o.last_verdict) << "  reasons ";
        if (o.last_reasons.empty()) std::cout << "-";
        for (std::size_t i = 0; i < o.last_reasons.size(); ++i) {
            std::cout << (i ? "," : "") << zg::domain::to_string(o.last_reasons[i]);
        }
        std::cout << "  " << (o.as_expected ? "[as expected]" : "[UNEXPECTED]") << "\n";
    }
    std::cout << "\n[zg-cli] steps run: " << result.steps << "\n";
    std::cout << "[zg-cli] MULTI RESULT: " << (result.all_as_expected ? "PASS" : "FAIL") << "\n";
    return result.all_as_expected ? 0 : 1;
}

// ---------------------------------------------------------------------------
// verify — verify evidence chain integrity
// ---------------------------------------------------------------------------

static int cmd_verify(const std::string& evidence_path) {
    std::cout << "[zg-cli] Verifying: " << evidence_path << "\n";
    zg::evidence::EvidenceVerifier verifier;
    const auto result = verifier.verify(evidence_path);

    if (result.chain_intact) {
        std::cout << "[zg-cli] PASS — chain intact, "
                  << result.total_events << " events verified.\n";
        return 0;
    } else {
        std::cerr << "[zg-cli] FAIL — chain compromised at index "
                  << result.first_invalid_index;
        if (!result.first_invalid_event_id.empty()) {
            std::cerr << " (event: " << result.first_invalid_event_id << ")";
        }
        std::cerr << "\n       " << result.error_description << "\n";
        return 1;
    }
}

// ---------------------------------------------------------------------------
// replay — load, verify, and replay-compare an evidence file
// ---------------------------------------------------------------------------

static int cmd_replay(const std::string& evidence_path) {
    std::cout << "[zg-cli] Replay: " << evidence_path << "\n";

    // Load and verify
    const auto input = zg::evidence::load_replay_input(evidence_path);
    if (input.original_events.empty()) {
        std::cerr << "[zg-cli] Replay failed: could not load evidence "
                     "(empty or chain compromised).\n";
        return 1;
    }

    std::cout << "[zg-cli] Loaded " << input.original_events.size()
              << " original events (scenario: " << input.scenario_id
              << ", policy: " << input.policy_hash << ")\n";

    // Re-run the scenario to get replay events
    auto map = zg::simulator::make_demo_hospital_map();
    zg::simulator::ScenarioRunner runner(
        std::move(map), input.policy_hash, input.policy_version);

    // Determine scenario ID from scenario_id field (which was stored as mission_id)
    const std::string sid = input.scenario_id.empty()
                          ? "normal-delivery"
                          : input.scenario_id;

    auto replay_scenario_events = runner.run_scenario(sid, 1);

    // Convert replay ScenarioEventRecords → EvidenceEvents (DECISION only)
    std::vector<zg::evidence::EvidenceEvent> replayed_events;
    for (const auto& rec : replay_scenario_events) {
        if (rec.type != zg::simulator::ScenarioEvent::DECISION) continue;
        zg::evidence::EvidenceEvent ev;
        ev.kind    = zg::evidence::EventKind::DECISION;
        ev.verdict = rec.verdict;
        // Minimal reason code reconstruction — just store verdict
        replayed_events.push_back(std::move(ev));
    }

    // Compare
    const auto rr = zg::evidence::compare_replay(
        input.original_events, replayed_events);

    if (rr.verdicts_match && rr.reason_codes_match) {
        std::cout << "[zg-cli] REPLAY PASS — "
                  << rr.compared_decisions << " decisions match.\n";
        return 0;
    } else {
        std::cerr << "[zg-cli] REPLAY MISMATCH (" << rr.mismatches.size() << " issues):\n";
        for (const auto& m : rr.mismatches) {
            std::cerr << "  - " << m << "\n";
        }
        return 1;
    }
}

// ---------------------------------------------------------------------------
// report — generate a report from an evidence file
// ---------------------------------------------------------------------------

static int cmd_report(
    const std::string& evidence_path,
    const std::string& format,
    const std::string& out_path)
{
    std::cout << "[zg-cli] Generating " << format << " report from: "
              << evidence_path << "\n";

    // Load events (best-effort — reuse load_replay_input's parser)
    const auto input = zg::evidence::load_replay_input(evidence_path);
    if (input.original_events.empty()) {
        std::cerr << "[zg-cli] No events loaded from " << evidence_path << "\n";
        return 1;
    }

    // Verify chain
    zg::evidence::EvidenceVerifier verifier;
    const auto integrity = verifier.verify(evidence_path);

    // Build metadata
    zg::reporting::ReportMetadata meta;
    meta.commit_hash      = "unknown";
    meta.build_date       = iso_now();
    meta.host_os          = "Windows";
    meta.compiler         = "MSVC/Clang";
    meta.cmake_version    = "3.25+";
    meta.target_identity  = "HOST SIMULATION";
    meta.policy_id        = kPolicyId;
    meta.policy_version   = input.policy_version.empty() ? kPolicyVersion : input.policy_version;
    meta.policy_hash      = input.policy_hash.empty()    ? kPolicyHashVal : input.policy_hash;
    meta.scenario_id      = input.scenario_id.empty()    ? "unknown"      : input.scenario_id;
    meta.limitations      = "SIMULATION ONLY. No physical robot. Not a certified medical device.";

    zg::reporting::ReportBuilder builder(meta);

    std::string content;
    if (format == "html") {
        content = builder.build_html(input.original_events, integrity);
    } else if (format == "json") {
        content = builder.build_json_export(input.original_events, integrity);
    } else {
        content = builder.build_markdown(input.original_events, integrity);
    }

    if (out_path == "-") {
        std::cout << content;
    } else {
        std::ofstream f(out_path);
        if (!f.is_open()) {
            std::cerr << "[zg-cli] Cannot write report to: " << out_path << "\n";
            return 1;
        }
        f << content;
        std::cout << "[zg-cli] Report written to: " << out_path << "\n";
    }

    return 0;
}

// ---------------------------------------------------------------------------
// Usage
// ---------------------------------------------------------------------------

static void print_usage(const char* argv0) {
    std::cout <<
        "ZuriGen MedAssist CLI — SIMULATION ONLY\n\n"
        "Usage:\n"
        "  " << argv0 << " run-scenario <scenario-id> [--ticks N] [--out evidence.jsonl]\n"
        "  " << argv0 << " run-multi <scenario-id|list> [--ticks N]\n"
        "  " << argv0 << " verify <evidence.jsonl>\n"
        "  " << argv0 << " replay <evidence.jsonl>\n"
        "  " << argv0 << " report <evidence.jsonl> [--format md|html|json] [--out file]\n\n"
        "Scenario IDs:\n"
        "  normal-delivery    — route with no obstacles (expects PERMIT)\n"
        "  person-in-path     — person in corridor (expects STOP_REQUESTED)\n"
        "  restricted-zone    — route via clinical area (expects REJECT)\n"
        "  emergency-latched  — emergency stop asserted (expects STOP_REQUESTED)\n"
        "  stale-perception   — stale observation (expects INDETERMINATE)\n\n"
        "Multi-robot scenarios (run-multi list): several robots on one map, each seen by the\n"
        "others as an obstacle; the emergency stop is per robot, the site-wide STOP stops all.\n"
        "  two-robots-clear | two-robots-person | robot-estop | head-on |\n"
        "  site-stop | estop-and-site-stop | five-robots-three-stopped\n\n"
        "Flags:\n"
        "  --ticks N          — max simulation ticks (default: 5; run-multi: the scenario's own)\n"
        "  --out <file>       — output path (default: evidence.jsonl / report.<ext>)\n"
        "  --format <fmt>     — report format: md | html | json (default: md)\n";
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------

int main(int argc, char* argv[]) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    const std::string command = argv[1];

    // Parse common flags
    int         ticks      = 5;
    bool        ticks_given = false;
    std::string out_path;
    std::string format     = "md";

    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--ticks" && i + 1 < argc) {
            // Strict parse: "--ticks 5x" or "--ticks abc" is an error, not 0 or 5.
            char* end = nullptr;
            const long v = std::strtol(argv[++i], &end, 10);
            if (end == argv[i] || *end != '\0' || v < 1 || v > 100000) {
                std::cerr << "[zg-cli] --ticks must be an integer between 1 and 100000\n";
                return 1;
            }
            ticks = static_cast<int>(v);
            ticks_given = true;
        } else if (arg == "--out" && i + 1 < argc) {
            out_path = argv[++i];
        } else if (arg == "--format" && i + 1 < argc) {
            format = argv[++i];
        }
    }

    if (command == "run-scenario") {
        if (argc < 3) {
            std::cerr << "run-scenario requires a scenario-id.\n";
            print_usage(argv[0]);
            return 1;
        }
        const std::string scenario_id = argv[2];
        if (out_path.empty()) out_path = "evidence.jsonl";
        return cmd_run_scenario(scenario_id, ticks, out_path);

    } else if (command == "run-multi") {
        if (argc < 3) {
            std::cerr << "run-multi requires a scenario-id (or 'list').\n";
            print_usage(argv[0]);
            return 1;
        }
        return cmd_run_multi(argv[2], ticks_given ? ticks : 0);
    } else if (command == "verify") {
        if (argc < 3) {
            std::cerr << "verify requires an evidence file path.\n";
            return 1;
        }
        return cmd_verify(argv[2]);

    } else if (command == "replay") {
        if (argc < 3) {
            std::cerr << "replay requires an evidence file path.\n";
            return 1;
        }
        return cmd_replay(argv[2]);

    } else if (command == "report") {
        if (argc < 3) {
            std::cerr << "report requires an evidence file path.\n";
            return 1;
        }
        const std::string evidence_file = argv[2];
        if (out_path.empty()) {
            if      (format == "html") out_path = "report.html";
            else if (format == "json") out_path = "report.json";
            else                       out_path = "report.md";
        }
        return cmd_report(evidence_file, format, out_path);

    } else {
        std::cerr << "Unknown command: " << command << "\n\n";
        print_usage(argv[0]);
        return 1;
    }
}
