#include <gtest/gtest.h>
#include "zg/evidence/event.hpp"
#include "zg/evidence/replay.hpp"
#include "zg/evidence/sha256.hpp"
#include "zg/evidence/verifier.hpp"
#include "zg/domain/enums.hpp"
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>

using namespace zg::evidence;
using namespace zg::domain;

namespace {

// Build a fully-chained in-memory event sequence (mirrors build_chain_events in test_chain.cpp).
std::vector<EvidenceEvent> build_chain(
    const std::vector<std::pair<EventKind, std::optional<Verdict>>>& spec)
{
    static constexpr const char* GENESIS =
        "0000000000000000000000000000000000000000000000000000000000000000";

    std::vector<EvidenceEvent> events;
    events.reserve(spec.size());
    std::string prev_hash = GENESIS;

    for (size_t i = 0; i < spec.size(); ++i) {
        EvidenceEvent ev;
        ev.event_id              = "ev-" + std::to_string(i);
        ev.kind                  = spec[i].first;
        ev.monotonic_timestamp_ns = static_cast<int64_t>(i + 1) * 1'000'000;
        ev.wall_clock_iso        = "2024-06-01T00:00:00Z";
        ev.component_id          = "policy";
        ev.component_version     = "1.0.0";
        ev.policy_version        = "v1";
        ev.policy_hash           = "deadbeef";
        ev.mission_id            = "mission-alpha";
        ev.payload_json          = "{\"i\":" + std::to_string(i) + "}";
        ev.verdict               = spec[i].second;

        ev.previous_event_hash = prev_hash;
        ev.payload_hash        = sha256_hex(ev.payload_json);
        ev.event_hash          = sha256_hex(canonical_serialize_for_hash(ev));
        prev_hash              = ev.event_hash;

        events.push_back(std::move(ev));
    }
    return events;
}

}  // namespace

// ---------------------------------------------------------------------------
// AC-11: deterministic replay — same verdicts and reason codes
// ---------------------------------------------------------------------------
TEST(EvidenceReplay, DeterministicReplay) {
    // Build an "original" evidence sequence: PROPOSAL, DECISION(PERMIT),
    //                                         PROPOSAL, DECISION(REJECT)
    using KO = std::pair<EventKind, std::optional<Verdict>>;
    const std::vector<KO> spec = {
        {EventKind::PROPOSAL, std::nullopt},
        {EventKind::DECISION, Verdict::PERMIT},
        {EventKind::PROPOSAL, std::nullopt},
        {EventKind::DECISION, Verdict::REJECT},
    };

    const auto original = build_chain(spec);
    // Simulate a perfect replay (same verdicts)
    const auto replayed = build_chain(spec);

    const ReplayResult result = compare_replay(original, replayed);
    EXPECT_TRUE(result.verdicts_match);
    EXPECT_TRUE(result.reason_codes_match);
    EXPECT_EQ(result.compared_decisions, 2u);
    EXPECT_TRUE(result.mismatches.empty());
}

// ---------------------------------------------------------------------------
// Replay verdict mismatch is detected
// ---------------------------------------------------------------------------
TEST(EvidenceReplay, VerdictMismatchDetected) {
    using KO = std::pair<EventKind, std::optional<Verdict>>;

    const std::vector<KO> original_spec = {
        {EventKind::PROPOSAL, std::nullopt},
        {EventKind::DECISION, Verdict::PERMIT},
    };
    const std::vector<KO> replayed_spec = {
        {EventKind::PROPOSAL, std::nullopt},
        {EventKind::DECISION, Verdict::REJECT},  // different!
    };

    const auto original = build_chain(original_spec);
    const auto replayed = build_chain(replayed_spec);

    const ReplayResult result = compare_replay(original, replayed);
    EXPECT_FALSE(result.verdicts_match);
    EXPECT_EQ(result.compared_decisions, 1u);
    EXPECT_FALSE(result.mismatches.empty());
}

// ---------------------------------------------------------------------------
// Replay decision count mismatch is detected
// ---------------------------------------------------------------------------
TEST(EvidenceReplay, DecisionCountMismatch) {
    using KO = std::pair<EventKind, std::optional<Verdict>>;

    const std::vector<KO> original_spec = {
        {EventKind::PROPOSAL, std::nullopt},
        {EventKind::DECISION, Verdict::PERMIT},
        {EventKind::PROPOSAL, std::nullopt},
        {EventKind::DECISION, Verdict::PERMIT},
    };
    // Replay produces only 1 decision
    const std::vector<KO> replayed_spec = {
        {EventKind::PROPOSAL, std::nullopt},
        {EventKind::DECISION, Verdict::PERMIT},
    };

    const auto original = build_chain(original_spec);
    const auto replayed = build_chain(replayed_spec);

    const ReplayResult result = compare_replay(original, replayed);
    EXPECT_FALSE(result.verdicts_match);
    EXPECT_FALSE(result.mismatches.empty());
}

// ---------------------------------------------------------------------------
// Reason code mismatch is detected
// ---------------------------------------------------------------------------
TEST(EvidenceReplay, ReasonCodeMismatchDetected) {
    using KO = std::pair<EventKind, std::optional<Verdict>>;

    // Build manually so we can set reason_codes
    static constexpr const char* GENESIS =
        "0000000000000000000000000000000000000000000000000000000000000000";
    std::string prev = GENESIS;

    auto make = [&](EventKind kind, std::optional<Verdict> v,
                    std::vector<ReasonCode> codes) -> EvidenceEvent {
        EvidenceEvent ev;
        ev.event_id = "rc-ev-" + std::to_string(rand());
        ev.kind     = kind;
        ev.monotonic_timestamp_ns = 1'000'000;
        ev.wall_clock_iso = "2024-01-01T00:00:00Z";
        ev.component_id = "policy";
        ev.component_version = "1.0";
        ev.verdict = v;
        ev.reason_codes = std::move(codes);
        ev.payload_json = "{}";
        ev.previous_event_hash = prev;
        ev.payload_hash = sha256_hex(ev.payload_json);
        ev.event_hash   = sha256_hex(canonical_serialize_for_hash(ev));
        prev = ev.event_hash;
        return ev;
    };

    std::vector<EvidenceEvent> original;
    std::string prev_orig = GENESIS;
    {
        EvidenceEvent ev = make(EventKind::DECISION, Verdict::REJECT,
                                {ReasonCode::ZONE_UNAUTHORIZED});
        original.push_back(std::move(ev));
    }

    // Replayed produces different reason code
    prev = GENESIS;
    std::vector<EvidenceEvent> replayed;
    {
        EvidenceEvent ev = make(EventKind::DECISION, Verdict::REJECT,
                                {ReasonCode::SPEED_LIMIT_EXCEEDED});
        replayed.push_back(std::move(ev));
    }

    const ReplayResult result = compare_replay(original, replayed);
    EXPECT_FALSE(result.reason_codes_match);
    EXPECT_FALSE(result.mismatches.empty());
}

// ---------------------------------------------------------------------------
// Empty sequences compare cleanly
// ---------------------------------------------------------------------------
TEST(EvidenceReplay, EmptySequences) {
    const ReplayResult result = compare_replay({}, {});
    EXPECT_TRUE(result.verdicts_match);
    EXPECT_TRUE(result.reason_codes_match);
    EXPECT_EQ(result.compared_decisions, 0u);
    EXPECT_TRUE(result.mismatches.empty());
}

// ---------------------------------------------------------------------------
// The verifier reads the site-wide STOP reason code back from an evidence file
// ---------------------------------------------------------------------------
TEST(EvidenceReplay, SiteStopActiveReasonIsReadBackFromAFile) {
    auto events = build_chain({{EventKind::DECISION, Verdict::STOP_REQUESTED}});
    events[0].reason_codes = {ReasonCode::EMERGENCY_LATCHED, ReasonCode::SITE_STOP_ACTIVE};
    events[0].event_hash   = sha256_hex(canonical_serialize_for_hash(events[0]));   // keep the chain intact
    const auto path = std::filesystem::temp_directory_path() / "zg_site_stop_reason.jsonl";
    {
        std::ofstream out(path, std::ios::trunc);
        out << canonical_serialize(events[0]) << "\n";
    }
    // The verifier parses each line back into an event and recomputes its hash.  The hash
    // covers the reason codes, so the chain is intact only if SITE_STOP_ACTIVE is read back.
    const VerificationResult vr = EvidenceVerifier().verify(path.string());
    std::filesystem::remove(path);
    EXPECT_EQ(vr.total_events, 1u);
    EXPECT_TRUE(vr.chain_intact) << vr.error_description;
}
