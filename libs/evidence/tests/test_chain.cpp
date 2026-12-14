#include <gtest/gtest.h>
#include "zg/evidence/event.hpp"
#include "zg/evidence/writer.hpp"
#include "zg/evidence/verifier.hpp"
#include "zg/evidence/sha256.hpp"
#include "zg/domain/enums.hpp"
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <cstdint>

using namespace zg::evidence;

namespace {

// Build a minimal valid EvidenceEvent with the given 1-based index.
EvidenceEvent make_event(int idx, int64_t ts_ns = 0) {
    EvidenceEvent ev;
    ev.event_id              = "evt-" + std::to_string(idx);
    ev.kind                  = EventKind::PROPOSAL;
    ev.monotonic_timestamp_ns = (ts_ns != 0) ? ts_ns : static_cast<int64_t>(idx) * 1'000'000;
    ev.wall_clock_iso        = "2024-01-01T00:00:00Z";
    ev.component_id          = "test";
    ev.component_version     = "0.0.1";
    ev.payload_json          = "{\"idx\":" + std::to_string(idx) + "}";
    return ev;
}

// Build a DECISION event with a given verdict.
EvidenceEvent make_decision(int idx, zg::domain::Verdict v) {
    EvidenceEvent ev = make_event(idx);
    ev.kind    = EventKind::DECISION;
    ev.verdict = v;
    ev.decision_id = "dec-" + std::to_string(idx);
    return ev;
}

// Write N events using EvidenceWriter and return the written events (with
// their computed hashes) by reading back via EvidenceVerifier.
std::vector<EvidenceEvent> write_chain(const std::string& path, int count) {
    {
        EvidenceWriter writer(path);
        for (int i = 1; i <= count; ++i) {
            EXPECT_TRUE(writer.append(make_event(i)));
        }
    }  // writer flushes/closes on destruction

    // Read back and collect events by round-tripping through the verifier.
    // We use a small helper: open file, parse, return.
    std::vector<EvidenceEvent> events;
    std::ifstream f(path);
    // We can't call the internal parse_event; instead we just re-write the
    // chain into an in-memory vector using writer's public interface and
    // compare hashes via verifier.  For the tamper tests we manipulate the
    // in-memory vector directly after building it properly.
    //
    // Strategy: write chain again into a temporary writer targeting
    // /dev/null equivalent; capture events by writing them again with a
    // second writer and reading those.  Simplest: just call writer twice.
    // Actually, the cleanest approach is to build events independently,
    // compute their hashes, and feed them directly to EvidenceVerifier.
    // We do that in test helpers below.
    (void)f;
    return events;  // unused path; tests use build_chain_events() below
}

// Build a chain of EvidenceEvents in-memory without touching the filesystem.
// This mirrors exactly what EvidenceWriter does.
std::vector<EvidenceEvent> build_chain_events(int count) {
    static constexpr const char* GENESIS =
        "0000000000000000000000000000000000000000000000000000000000000000";

    std::vector<EvidenceEvent> events;
    events.reserve(static_cast<size_t>(count));
    std::string prev_hash = GENESIS;

    for (int i = 1; i <= count; ++i) {
        EvidenceEvent ev = make_event(i);
        ev.previous_event_hash = prev_hash;
        ev.payload_hash        = sha256_hex(ev.payload_json);
        const std::string for_hash = canonical_serialize_for_hash(ev);
        ev.event_hash          = sha256_hex(for_hash);
        prev_hash              = ev.event_hash;
        events.push_back(std::move(ev));
    }
    return events;
}

// Temporary file path helper
std::string tmp_path(const std::string& name) {
    return (std::filesystem::temp_directory_path() / ("zg_test_" + name + ".jsonl")).string();
}

}  // namespace

// ---------------------------------------------------------------------------
// Intact chain
// ---------------------------------------------------------------------------
TEST(EvidenceChain, IntactChainVerifies) {
    const auto events = build_chain_events(5);
    EvidenceVerifier v;
    const auto result = v.verify(events);
    EXPECT_TRUE(result.chain_intact);
    EXPECT_EQ(result.total_events, 5u);
    EXPECT_EQ(result.first_invalid_index, SIZE_MAX);
}

// ---------------------------------------------------------------------------
// AC-10: modified payload => fails
// ---------------------------------------------------------------------------
TEST(EvidenceChain, ModifiedEventFails) {
    auto events = build_chain_events(5);

    // Tamper with event at index 1 (second event): change payload_json
    // but DO NOT recompute event_hash — simulating an attacker modifying
    // the content without updating the hash.
    events[1].payload_json = "{\"TAMPERED\":true}";
    // event_hash still reflects old payload_json, so verification should fail.

    EvidenceVerifier v;
    const auto result = v.verify(events);
    EXPECT_FALSE(result.chain_intact);
    EXPECT_EQ(result.first_invalid_index, 1u);
    EXPECT_EQ(result.first_invalid_event_id, "evt-2");
}

// ---------------------------------------------------------------------------
// AC-10: deleted event (gap in chain) => fails
// ---------------------------------------------------------------------------
TEST(EvidenceChain, DeletedEventFails) {
    auto events = build_chain_events(5);

    // Remove index 2 (third event).  Now index 2 (originally index 3) will
    // have a previous_event_hash pointing at index 1, but it actually points
    // at index 2 — the verifier will catch the mismatch.
    events.erase(events.begin() + 2);

    EvidenceVerifier v;
    const auto result = v.verify(events);
    EXPECT_FALSE(result.chain_intact);
    // The first failure is at the new index 2 (originally index 3)
    EXPECT_EQ(result.first_invalid_index, 2u);
}

// ---------------------------------------------------------------------------
// AC-10: reordered events => fails
// ---------------------------------------------------------------------------
TEST(EvidenceChain, ReorderedEventsFail) {
    auto events = build_chain_events(5);

    // Swap events at index 1 and 2.
    std::swap(events[1], events[2]);

    EvidenceVerifier v;
    const auto result = v.verify(events);
    EXPECT_FALSE(result.chain_intact);
    // After the swap, event[1].previous_event_hash no longer matches event[0].event_hash
    EXPECT_EQ(result.first_invalid_index, 1u);
}

// ---------------------------------------------------------------------------
// Truncated (but valid) chain
// ---------------------------------------------------------------------------
TEST(EvidenceChain, TruncatedButValidChain) {
    // Build 5 events, but only verify the first 3.
    const auto events_all = build_chain_events(5);
    std::vector<EvidenceEvent> truncated(events_all.begin(), events_all.begin() + 3);

    EvidenceVerifier v;
    const auto result = v.verify(truncated);
    EXPECT_TRUE(result.chain_intact);
    EXPECT_EQ(result.total_events, 3u);
}

// ---------------------------------------------------------------------------
// File round-trip: write then verify
// ---------------------------------------------------------------------------
TEST(EvidenceChain, FileRoundTrip) {
    const std::string path = tmp_path("roundtrip");
    // Clean up any stale file from a previous run
    std::filesystem::remove(path);

    {
        EvidenceWriter writer(path);
        for (int i = 1; i <= 4; ++i) {
            EXPECT_TRUE(writer.append(make_event(i)));
        }
        EXPECT_EQ(writer.event_count(), 4u);
    }

    EvidenceVerifier v;
    const auto result = v.verify(path);
    EXPECT_TRUE(result.chain_intact);
    EXPECT_EQ(result.total_events, 4u);

    std::filesystem::remove(path);
}

// ---------------------------------------------------------------------------
// File tamper: modify a byte in the JSONL and verify fails
// ---------------------------------------------------------------------------
TEST(EvidenceChain, FileTamperFails) {
    const std::string path = tmp_path("tamper");
    std::filesystem::remove(path);

    {
        EvidenceWriter writer(path);
        for (int i = 1; i <= 3; ++i) {
            EXPECT_TRUE(writer.append(make_event(i)));
        }
    }

    // Read file, modify a byte in line 2, write back
    {
        std::ifstream in(path);
        std::string content((std::istreambuf_iterator<char>(in)),
                             std::istreambuf_iterator<char>());
        in.close();

        // Find second newline-terminated JSON object and corrupt it
        auto nl1 = content.find('\n');
        ASSERT_NE(nl1, std::string::npos);
        auto nl2 = content.find('\n', nl1 + 1);
        ASSERT_NE(nl2, std::string::npos);
        // Flip a character inside the second record (after the opening '{')
        size_t corrupt_pos = nl1 + 2;  // skip '\n' and '{'
        if (corrupt_pos < nl2) {
            content[corrupt_pos] = (content[corrupt_pos] == 'x') ? 'y' : 'x';
        }

        std::ofstream out(path, std::ios::out | std::ios::trunc);
        out << content;
    }

    EvidenceVerifier v;
    const auto result = v.verify(path);
    EXPECT_FALSE(result.chain_intact);

    std::filesystem::remove(path);
}

// ---------------------------------------------------------------------------
// event_count and last_event_hash accessors
// ---------------------------------------------------------------------------
TEST(EvidenceChain, WriterAccessors) {
    const std::string path = tmp_path("accessors");
    std::filesystem::remove(path);

    {
        EvidenceWriter writer(path);
        EXPECT_EQ(writer.event_count(), 0u);

        EXPECT_TRUE(writer.append(make_event(1)));
        EXPECT_EQ(writer.event_count(), 1u);
        EXPECT_NE(writer.last_event_hash(),
                  "0000000000000000000000000000000000000000000000000000000000000000");
        EXPECT_EQ(writer.last_event_hash().size(), 64u);
        // writer.close() called by destructor at end of scope
    }

    std::filesystem::remove(path);  // safe: writer is closed
}
