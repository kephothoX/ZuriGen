// ---------------------------------------------------------------------------
// Lab 06 (STARTER) -- evidence integrity: a SHA-256 hash chain.  Write write_lines().
//
// Every evidence record stores the hash of the record before it:
//
//     record[i].previous_event_hash = record[i-1].event_hash
//     record[i].event_hash          = SHA-256(canonical record[i] without event_hash)
//
// Changing, deleting, reordering or truncating records breaks the chain at
// a precise index, which the verifier reports.  The chain is TAMPER-EVIDENT,
// not tamper-proof: someone who can rewrite the whole file can recompute
// every hash.  Real deployments would anchor the last hash elsewhere.
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"

#include "zg/evidence/sha256.hpp"
#include "zg/evidence/verifier.hpp"
#include "zg/evidence/writer.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace zg::evidence;
namespace fs = std::filesystem;

namespace {

std::vector<std::string> read_lines(const fs::path& file) {
    std::ifstream in(file);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}

/// TODO (Step 4): write `lines` to `file`, one per line, replacing the file.
/// The tamper steps write modified COPIES of the chain with this helper, then ask the verifier
/// where the chain breaks.  Hint: std::ofstream with std::ios::trunc, and '\n' after each line.
void write_lines(const fs::path& file, const std::vector<std::string>& lines) {
    (void)file; (void)lines;
}
/// Verify a tampered copy and check where the verifier says the chain broke.
void expect_broken_at(const char* what, const fs::path& file, std::size_t expected_index) {
    const auto r = EvidenceVerifier{}.verify(file.string());
    lab::check(what, !r.chain_intact && r.first_invalid_index == expected_index,
               "first invalid index " + std::to_string(r.first_invalid_index) + ": " + r.error_description);
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / "zg-lab06";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const fs::path original = dir / "evidence.jsonl";

    lab::step("Step 1: SHA-256 matches the published test vector");
    lab::check("SHA-256(\"abc\")",
               sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    lab::step("Step 2: write an append-only chain of 5 linked records");
    {
        EvidenceWriter writer(original.string());
        const EventKind kinds[] = {EventKind::RESET, EventKind::PROPOSAL, EventKind::DECISION,
                                   EventKind::EXECUTION, EventKind::DECISION};
        for (int i = 0; i < 5; ++i) {
            EvidenceEvent ev;
            ev.event_id               = "lab06-" + std::to_string(i + 1);
            ev.kind                   = kinds[i];
            ev.monotonic_timestamp_ns = (i + 1) * 100'000'000LL;
            ev.wall_clock_iso         = "2026-01-01T00:00:00Z";
            ev.component_id           = "lab06";
            ev.component_version      = "1.0.0";
            ev.action_id              = "act-" + std::to_string(i);   // correlation id
            ev.policy_hash            = "demo-policy-v1";
            if (kinds[i] == EventKind::DECISION) ev.verdict = zg::domain::Verdict::PERMIT;
            ev.payload_json           = "{\"step\":" + std::to_string(i) + "}";
            lab::check("append record " + std::to_string(i + 1), writer.append(ev));
        }
        lab::check("writer counted 5 records", writer.event_count() == 5);
    }
    const auto lines = read_lines(original);
    lab::check("file has 5 lines", lines.size() == 5);
    lab::check("record 2 points at record 1's hash",
               lines[1].find(lines[0].substr(lines[0].find("\"event_hash\":\"") + 14, 64)) != std::string::npos);

    lab::step("Step 3: the untouched chain verifies");
    const auto ok = EvidenceVerifier{}.verify(original.string());
    lab::check("chain intact, 5 events", ok.chain_intact && ok.total_events == 5);

    lab::step("Step 4: tamper with COPIES and find the first broken record");
    {
        auto changed = lines;
        const auto pos = changed[2].find("\"verdict\":\"PERMIT\"");
        changed[2].replace(pos, 18, "\"verdict\":\"REJECT\"");   // rewrite history
        write_lines(dir / "modified.jsonl", changed);
        expect_broken_at("modified verdict in record 3 -> broken at index 2", dir / "modified.jsonl", 2);
    }
    {
        auto deleted = lines;
        deleted.erase(deleted.begin() + 1);   // remove record 2
        write_lines(dir / "deleted.jsonl", deleted);
        expect_broken_at("deleted record 2 -> broken at index 1", dir / "deleted.jsonl", 1);
    }
    {
        auto reordered = lines;
        std::swap(reordered[3], reordered[4]);
        write_lines(dir / "reordered.jsonl", reordered);
        expect_broken_at("swapped records 4 and 5 -> broken at index 3", dir / "reordered.jsonl", 3);
    }
    {
        auto truncated = lines;
        truncated.back().resize(truncated.back().size() / 2);   // half-written last line
        write_lines(dir / "truncated.jsonl", truncated);
        expect_broken_at("truncated last record -> broken at index 4", dir / "truncated.jsonl", 4);
    }

    lab::step("Step 5: what the chain can NOT detect");
    {
        // Dropping the newest records leaves a shorter but internally valid chain.
        auto shortened = lines;
        shortened.pop_back();
        write_lines(dir / "shortened.jsonl", shortened);
        const auto r = EvidenceVerifier{}.verify((dir / "shortened.jsonl").string());
        lab::check("removing the LAST record still verifies (tail truncation is undetectable "
                   "without an external anchor)", r.chain_intact && r.total_events == 4);
    }

    fs::remove_all(dir);
    return lab::finish("LAB06");
}
