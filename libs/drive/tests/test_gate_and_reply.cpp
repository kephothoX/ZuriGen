// Permit gate, reply parsing and key parsing.
#include "zg/drive/agent_reply.hpp"
#include "zg/drive/drive_loop.hpp"
#include "zg/drive/drive_session.hpp"
#include "zg/drive/permit_gate.hpp"

#include <gtest/gtest.h>

#include <cerrno>

using namespace zg::drive;
using zg::transport::MessageKind;

namespace {

AgentReply decision(const std::string& verdict, int64_t seq, bool ok = true) {
    AgentReply r;
    r.ok      = ok;
    r.kind    = MessageKind::DECISION_REPLY;
    r.verdict = verdict;
    r.seq     = seq;
    return r;
}

zg::transport::IpcMessage decision_frame(const std::string& json) {
    return make_frame(MessageKind::DECISION_REPLY, 7, json);
}

}  // namespace

// ── PermitGate ──────────────────────────────────────────────────────────────

TEST(PermitGate, PermitForTheArmedSequenceMovesOnce) {
    PermitGate gate;
    gate.arm(5);
    const AgentReply r = decision("PERMIT", 5);
    EXPECT_TRUE(permit_allows_move(gate, r));
    EXPECT_FALSE(permit_allows_move(gate, r)) << "the same PERMIT must not move the robot twice";
}

TEST(PermitGate, NothingArmedNothingMoves) {
    PermitGate gate;
    EXPECT_FALSE(permit_allows_move(gate, decision("PERMIT", -1)));
}

TEST(PermitGate, ReplyForAnotherSequenceIsRefused) {
    PermitGate gate;
    gate.arm(5);
    EXPECT_FALSE(permit_allows_move(gate, decision("PERMIT", 4)));
    EXPECT_TRUE(permit_allows_move(gate, decision("PERMIT", 5))) << "a refused reply does not use the permit up";
}

TEST(PermitGate, OtherVerdictsNeverMove) {
    for (const char* v : {"REJECT", "STOP_REQUESTED", "INDETERMINATE", "", "permit"}) {
        PermitGate gate;
        gate.arm(1);
        EXPECT_FALSE(permit_allows_move(gate, decision(v, 1))) << v;
    }
}

TEST(PermitGate, FailedExchangeNeverMoves) {
    PermitGate gate;
    gate.arm(1);
    EXPECT_FALSE(permit_allows_move(gate, decision("PERMIT", 1, /*ok=*/false)));
}

TEST(PermitGate, OnlyDecisionRepliesCount) {
    PermitGate gate;
    gate.arm(1);
    AgentReply r = decision("PERMIT", 1);
    r.kind = MessageKind::HEALTH_PONG;
    EXPECT_FALSE(permit_allows_move(gate, r));
}

// ── reply_from_frame ────────────────────────────────────────────────────────

TEST(ReplyFromFrame, ReadsAnAgentDecision) {
    const auto f = decision_frame(
        "{\"verdict\":\"STOP_REQUESTED\",\"reason_codes\":[\"PERSON_IN_PROTECTIVE_ENVELOPE\","
        "\"EMERGENCY_LATCHED\"],\"seq\":7,\"eval_ns\":1234}");
    const AgentReply r = reply_from_frame(f);
    EXPECT_TRUE(r.ok);
    EXPECT_EQ(r.kind, MessageKind::DECISION_REPLY);
    EXPECT_EQ(r.verdict, "STOP_REQUESTED");
    EXPECT_EQ(r.seq, 7);
    ASSERT_EQ(r.reasons.size(), 2u);
    EXPECT_EQ(r.reasons[0], "PERSON_IN_PROTECTIVE_ENVELOPE");
    EXPECT_EQ(r.reasons[1], "EMERGENCY_LATCHED");
}

TEST(ReplyFromFrame, ReadsAPermitWithNoReasons) {
    const AgentReply r = reply_from_frame(decision_frame(
        "{\"verdict\":\"PERMIT\",\"reason_codes\":[],\"seq\":9,\"eval_ns\":1}"));
    EXPECT_EQ(r.verdict, "PERMIT");
    EXPECT_EQ(r.seq, 9);
    EXPECT_TRUE(r.reasons.empty());
}

TEST(ReplyFromFrame, GarbageJsonIsIndeterminate) {
    for (const char* json : {"", "not json", "{", "{\"verdict\":\"MAYBE\",\"seq\":1}",
                             "{\"reason_codes\":[\"X\"]}"}) {
        const AgentReply r = reply_from_frame(decision_frame(json));
        EXPECT_EQ(r.verdict, "INDETERMINATE") << json;
        EXPECT_NE(r.verdict, "PERMIT");
    }
}

TEST(ReplyFromFrame, MissingSeqIsNotAMatch) {
    const AgentReply r = reply_from_frame(decision_frame("{\"verdict\":\"PERMIT\",\"reason_codes\":[]}"));
    EXPECT_EQ(r.verdict, "PERMIT");
    EXPECT_EQ(r.seq, -1);
    PermitGate gate;
    gate.arm(0);
    EXPECT_FALSE(permit_allows_move(gate, r));
}

TEST(ReplyFromFrame, BadCrcIsRefused) {
    auto f = decision_frame("{\"verdict\":\"PERMIT\",\"reason_codes\":[],\"seq\":7}");
    f.crc32 ^= 0xFFu;
    const AgentReply r = reply_from_frame(f);
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.error, EBADMSG);
    EXPECT_EQ(r.verdict, "INDETERMINATE");
}

TEST(ReplyFromFrame, ReadsLatchFromHealthPong) {
    const AgentReply on  = reply_from_frame(make_frame(MessageKind::HEALTH_PONG, 1, "{\"latched\":1}"));
    const AgentReply off = reply_from_frame(make_frame(MessageKind::HEALTH_PONG, 1, "{\"latched\":0}"));
    const AgentReply unk = reply_from_frame(make_frame(MessageKind::HEALTH_PONG, 1, "{}"));
    EXPECT_EQ(on.latched, 1);
    EXPECT_EQ(off.latched, 0);
    EXPECT_EQ(unk.latched, -1);
}

TEST(ReplyFromFrame, ReadsTheSiteWideStopFromHealthPong) {
    const AgentReply on  = reply_from_frame(make_frame(MessageKind::HEALTH_PONG, 1, "{\"latched\":0,\"site_stop\":1,\"robots\":[]}"));
    const AgentReply off = reply_from_frame(make_frame(MessageKind::HEALTH_PONG, 1, "{\"latched\":1,\"site_stop\":0,\"robots\":[]}"));
    const AgentReply unk = reply_from_frame(make_frame(MessageKind::HEALTH_PONG, 1, "{\"latched\":0}"));
    EXPECT_EQ(on.site_stop, 1);
    EXPECT_EQ(on.latched, 0) << "the site-wide STOP is not a latch";
    EXPECT_EQ(off.site_stop, 0);
    EXPECT_EQ(off.latched, 1);
    EXPECT_EQ(unk.site_stop, -1);
}

TEST(PermitGate, ASiteStopActiveDecisionNeverMoves) {
    const AgentReply r = reply_from_frame(decision_frame(
        "{\"verdict\":\"STOP_REQUESTED\",\"reason_codes\":[\"SITE_STOP_ACTIVE\"],\"seq\":7,\"eval_ns\":1}"));
    ASSERT_TRUE(r.ok);
    ASSERT_EQ(r.reasons.size(), 1u);
    EXPECT_EQ(r.reasons[0], "SITE_STOP_ACTIVE");
    PermitGate gate;
    gate.arm(7);
    EXPECT_FALSE(permit_allows_move(gate, r));
}

// ── Keys ────────────────────────────────────────────────────────────────────

TEST(Keys, MapToCommands) {
    EXPECT_EQ(parse_key('p'), KeyCommand::PERSON);
    EXPECT_EQ(parse_key('O'), KeyCommand::OBSTACLE);
    EXPECT_EQ(parse_key('s'), KeyCommand::STALE);
    EXPECT_EQ(parse_key('e'), KeyCommand::ESTOP);
    EXPECT_EQ(parse_key('C'), KeyCommand::CLEAR);
    EXPECT_EQ(parse_key('q'), KeyCommand::QUIT);
    EXPECT_EQ(parse_key('x'), KeyCommand::SITE_STOP);
    EXPECT_EQ(parse_key('Z'), KeyCommand::SITE_CLEAR);
    EXPECT_EQ(parse_key('w'), KeyCommand::NONE);
    EXPECT_EQ(parse_key('\n'), KeyCommand::NONE);
}

TEST(KeyScript, ParsesAValidScript) {
    std::vector<ScriptedKey> keys;
    std::string err;
    ASSERT_TRUE(parse_key_script("10:p,25:e,40:c", keys, err)) << err;
    ASSERT_EQ(keys.size(), 3u);
    EXPECT_EQ(keys[0].step, 10);
    EXPECT_EQ(keys[0].key, 'p');
    EXPECT_EQ(keys[2].step, 40);
    EXPECT_EQ(keys[2].key, 'c');
}

TEST(KeyScript, AllowsSeveralKeysAtTheSameStep) {
    std::vector<ScriptedKey> keys;
    std::string err;
    EXPECT_TRUE(parse_key_script("5:e,5:c", keys, err)) << err;
}

TEST(KeyScript, RejectsBadInput) {
    std::vector<ScriptedKey> keys;
    std::string err;
    EXPECT_FALSE(parse_key_script("", keys, err));
    EXPECT_FALSE(parse_key_script("p", keys, err));
    EXPECT_FALSE(parse_key_script("x:p", keys, err));
    EXPECT_FALSE(parse_key_script("-1:p", keys, err));
    EXPECT_FALSE(parse_key_script("3:w", keys, err));
    EXPECT_FALSE(parse_key_script("3:z@robot-01", keys, err)) << "site keys name no robot";
    EXPECT_FALSE(parse_key_script("3:pp", keys, err));
    EXPECT_FALSE(parse_key_script("10:p,5:e", keys, err));
    EXPECT_FALSE(parse_key_script("1:p,", keys, err));
    EXPECT_FALSE(err.empty());
}

TEST(Options, ParsesTheDocumentedFlags) {
    DriveOptions o;
    std::string err;
    ASSERT_TRUE(parse_options({"--scenario", "person-in-path", "--keys", "6:p", "--steps", "60",
                               "--plain", "--fast", "--frames", "5", "--operator-gid", "3000"},
                              o, err)) << err;
    EXPECT_EQ(o.scenario, "person-in-path");
    EXPECT_EQ(o.keys.size(), 1u);
    EXPECT_EQ(o.steps, 60);
    EXPECT_TRUE(o.plain);
    EXPECT_TRUE(o.fast);
    EXPECT_EQ(o.frames, 5);
    EXPECT_EQ(o.operator_gid, 3000);
}

TEST(Options, RejectsUnknownAndMalformed) {
    DriveOptions o;
    std::string err;
    EXPECT_FALSE(parse_options({"--bogus"}, o, err));
    EXPECT_FALSE(parse_options({"--steps"}, o, err));
    EXPECT_FALSE(parse_options({"--steps", "abc"}, o, err));
    EXPECT_FALSE(parse_options({"--frames", "0"}, o, err));
    EXPECT_FALSE(parse_options({"--operator-gid", "-3"}, o, err));
}
