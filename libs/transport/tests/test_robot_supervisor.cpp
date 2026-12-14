// test_robot_supervisor.cpp -- the per-robot state of zg-agent (portable part).
//
// Isolation of the latch, the permit sequence and the watchdog between robots,
// the scope of E-STOP and RESET (only the named robots), the site-wide STOP
// (every robot, independent of the per-robot latches), the bounded robot table,
// and fail-closed handling of unknown / malformed robots.
#include <gtest/gtest.h>

#include "zg/policy/demo_policy.hpp"
#include "zg/transport/robot_supervisor.hpp"

#include <algorithm>
#include <string>
#include <vector>

using namespace zg::transport;
using zg::domain::ReasonCode;
using zg::domain::Verdict;

namespace {

constexpr int64_t kMs = 1'000'000;

struct Fixture {
    zg::policy::PolicyConfig    config = zg::policy::make_demo_policy();
    zg::policy::PolicyEvaluator evaluator;
    RobotSupervisor             sup{{500 * kMs, 60'000 * kMs}};
    int64_t                     now = 1'000'000'000;
    int64_t                     seq = 0;

    ProposalRequest request(const std::string& robot, double x0 = 2.0, double x1 = 6.0) {
        ProposalRequest r;
        r.action_id   = "act-" + robot + "-" + std::to_string(seq + 1);
        r.robot_id    = robot;
        r.mission_id  = "mission-1";
        r.sequence    = ++seq;
        r.ttl_ms      = 2000;
        r.start_x_m   = x0; r.start_y_m = 2.0 + 5.5;
        r.end_x_m     = x1; r.end_y_m   = 2.0 + 5.5;
        r.speed_mps   = 0.4;
        r.robot_x_m   = x0; r.robot_y_m = 7.5;
        r.localization_valid = true;
        ObservationWire o;
        o.age_ms = 10; o.confidence = 0.95; o.sensor_healthy = true;
        r.observations.push_back(o);
        return r;
    }
    ProposalOutcome propose(const ProposalRequest& r) {
        now += 100 * kMs;
        return sup.propose(r, config, evaluator, now);
    }
    ControlOutcome ping(const std::string& payload) { return sup.ping(payload, now); }
    void tick(int64_t ms) {
        now += ms * kMs;
        sup.tick(now);
    }
};

bool has(const std::vector<ReasonCode>& v, ReasonCode c) {
    return std::find(v.begin(), v.end(), c) != v.end();
}

}  // namespace

// ── Robot IDs and lists ─────────────────────────────────────────────────────

TEST(RobotId, AcceptsOrdinaryIdsAndRejectsTheRest) {
    EXPECT_TRUE(is_valid_robot_id("robot-01"));
    EXPECT_TRUE(is_valid_robot_id("R2_D2.v3"));
    EXPECT_FALSE(is_valid_robot_id(""));
    EXPECT_FALSE(is_valid_robot_id("robot 1"));
    EXPECT_FALSE(is_valid_robot_id("robot,1"));
    EXPECT_FALSE(is_valid_robot_id("a\"b"));
    EXPECT_FALSE(is_valid_robot_id("a\nb"));
    EXPECT_FALSE(is_valid_robot_id(std::string(kMaxIdLength + 1, 'a')));
    EXPECT_TRUE(is_valid_robot_id(std::string(kMaxIdLength, 'a')));
}

TEST(RobotList, RoundTripsAndEmptyIsAnEmptyList) {
    const auto list = decode_robot_list(encode_robot_list({"robot-1", "robot-2"}));
    ASSERT_TRUE(list.has_value());
    EXPECT_EQ(*list, (std::vector<std::string>{"robot-1", "robot-2"}));
    const auto empty = decode_robot_list("");
    ASSERT_TRUE(empty.has_value());
    EXPECT_TRUE(empty->empty());
    EXPECT_EQ(encode_robot_list({}), "");
}

TEST(RobotList, MalformedListsAreRejected) {
    for (const char* bad : {"robots=\n", "robots=,\n", "robots=a,,b\n", "robots=a,a\n",
                            "robot=a\n", "robots=bad id\n", "x\n", "robots=a\nrobots=b\n",
                            "robots=a;b\n", "ROBOTS=a\n"}) {
        EXPECT_FALSE(decode_robot_list(bad).has_value()) << bad;
    }
    std::vector<std::string> many;
    for (std::size_t i = 0; i <= kMaxRobots; ++i) many.push_back("r" + std::to_string(i));
    EXPECT_FALSE(decode_robot_list(encode_robot_list(many)).has_value()) << "more than kMaxRobots";
}

// ── Registration ────────────────────────────────────────────────────────────

TEST(Registration, FirstValidProposalRegistersTheRobot) {
    Fixture f;
    EXPECT_EQ(f.sup.robot_count(), 0u);
    const auto o = f.propose(f.request("robot-1"));
    EXPECT_EQ(o.verdict, Verdict::PERMIT);
    EXPECT_EQ(o.robot_id, "robot-1");
    EXPECT_EQ(f.sup.robot_count(), 1u);
    EXPECT_NE(f.sup.find("robot-1"), nullptr);
}

TEST(Registration, PingNamingARobotRegistersAndArmsIt) {
    Fixture f;
    ASSERT_TRUE(f.ping("robots=robot-1,robot-2\n").ok());
    EXPECT_EQ(f.sup.robot_count(), 2u);
    EXPECT_EQ(f.sup.find("robot-1")->armed.load(), 1);
    EXPECT_EQ(f.sup.find("robot-2")->armed.load(), 1);
}

TEST(Registration, PingWithoutNamesArmsNobody) {
    Fixture f;
    f.propose(f.request("robot-1"));
    ASSERT_TRUE(f.ping("").ok());
    EXPECT_EQ(f.sup.find("robot-1")->armed.load(), 0);
    EXPECT_FALSE(f.sup.any_armed());
}

// ── Isolation of the emergency latch ────────────────────────────────────────

TEST(Isolation, EstopLatchesOnlyTheNamedRobot) {
    Fixture f;
    f.propose(f.request("robot-1"));
    f.propose(f.request("robot-2"));
    ASSERT_TRUE(f.sup.estop("robots=robot-2\n", f.now).ok());
    EXPECT_EQ(f.sup.find("robot-1")->latched.load(), 0);
    EXPECT_EQ(f.sup.find("robot-2")->latched.load(), 1);

    const auto stopped = f.propose(f.request("robot-2"));
    EXPECT_EQ(stopped.verdict, Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(stopped.reasons, ReasonCode::EMERGENCY_LATCHED));
    EXPECT_EQ(f.propose(f.request("robot-1")).verdict, Verdict::PERMIT) << "robot-1 is unaffected";
}

TEST(Isolation, EstopCanNameSeveralRobots) {
    Fixture f;
    for (const char* r : {"a", "b", "c"}) f.propose(f.request(r));
    ASSERT_TRUE(f.sup.estop("robots=a,c\n", f.now).ok());
    EXPECT_EQ(f.propose(f.request("a")).verdict, Verdict::STOP_REQUESTED);
    EXPECT_EQ(f.propose(f.request("b")).verdict, Verdict::PERMIT);
    EXPECT_EQ(f.propose(f.request("c")).verdict, Verdict::STOP_REQUESTED);
}

TEST(Isolation, ResetClearsOnlyTheNamedRobot) {
    Fixture f;
    f.propose(f.request("robot-1"));
    f.propose(f.request("robot-2"));
    ASSERT_TRUE(f.sup.estop("robots=robot-1,robot-2\n", f.now).ok());
    ASSERT_TRUE(f.sup.reset("robots=robot-1\n", f.now).ok());
    EXPECT_EQ(f.propose(f.request("robot-1")).verdict, Verdict::PERMIT);
    const auto still = f.propose(f.request("robot-2"));
    EXPECT_EQ(still.verdict, Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(still.reasons, ReasonCode::EMERGENCY_LATCHED));
}

TEST(Isolation, PermitSequencesAreKeptPerRobot) {
    Fixture f;
    // robot-1 reaches a high sequence; robot-2 starts low and must still be permitted.
    for (int i = 0; i < 5; ++i) EXPECT_EQ(f.propose(f.request("robot-1")).verdict, Verdict::PERMIT);
    f.seq = 0;   // robot-2's own counter
    const auto first = f.propose(f.request("robot-2"));
    EXPECT_EQ(first.verdict, Verdict::PERMIT) << "robot-1's history must not reject robot-2";
    // A replay is refused for robot-2 only.
    f.seq = 0;
    const auto replay = f.propose(f.request("robot-2"));
    EXPECT_EQ(replay.verdict, Verdict::REJECT);
    EXPECT_TRUE(has(replay.reasons, ReasonCode::DUPLICATE_SEQUENCE));
    EXPECT_EQ(f.sup.find("robot-1")->last_sequence.load(), 5);
    EXPECT_EQ(f.sup.find("robot-2")->last_sequence.load(), 1);
}

TEST(Isolation, ResetForgetsOnlyThatRobotsSequence) {
    Fixture f;
    f.propose(f.request("a"));
    f.propose(f.request("b"));
    ASSERT_TRUE(f.sup.estop("robots=a\n", f.now).ok());
    ASSERT_TRUE(f.sup.reset("robots=a\n", f.now).ok());
    EXPECT_EQ(f.sup.find("a")->last_sequence.load(), -1);
    EXPECT_EQ(f.sup.find("b")->last_sequence.load(), 2);
}

TEST(Isolation, CountersAreKeptPerRobot) {
    Fixture f;
    f.propose(f.request("a"));
    f.propose(f.request("a"));
    auto bad = f.request("b");
    bad.speed_mps = 1.5;
    f.propose(bad);
    EXPECT_EQ(f.sup.find("a")->permits.load(), 2u);
    EXPECT_EQ(f.sup.find("a")->rejects.load(), 0u);
    EXPECT_EQ(f.sup.find("b")->rejects.load(), 1u);
    EXPECT_EQ(f.sup.find("b")->permits.load(), 0u);
}

// ── Isolation of the watchdog ───────────────────────────────────────────────

TEST(Watchdog, OnlyTheSilentRobotTrips) {
    Fixture f;
    ASSERT_TRUE(f.ping("robots=talker,silent\n").ok());
    for (int i = 0; i < 8; ++i) {          // 800 ms: "talker" keeps proposing, "silent" does not
        f.propose(f.request("talker"));
        std::vector<std::string> tripped;
        f.now += 0;
        f.sup.tick(f.now, &tripped);
        if (!tripped.empty()) {
            EXPECT_EQ(tripped, (std::vector<std::string>{"silent"}));
        }
    }
    EXPECT_EQ(f.sup.find("silent")->latched.load(), 1);
    EXPECT_EQ(f.sup.find("silent")->watchdog_trips.load(), 1u);
    EXPECT_EQ(f.sup.find("talker")->latched.load(), 0);
    EXPECT_EQ(f.propose(f.request("talker")).verdict, Verdict::PERMIT);
    const auto o = f.propose(f.request("silent"));
    EXPECT_EQ(o.verdict, Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(o.reasons, ReasonCode::EMERGENCY_LATCHED));
}

TEST(Watchdog, UnarmedRobotNeverTrips) {
    Fixture f;
    f.propose(f.request("quiet"));          // registered by a proposal, never pinged
    f.tick(5'000);
    EXPECT_EQ(f.sup.find("quiet")->latched.load(), 0);
}

TEST(Watchdog, ResetDisarmsAndAPingArmsAgain) {
    Fixture f;
    ASSERT_TRUE(f.ping("robots=r\n").ok());
    f.tick(600);
    ASSERT_EQ(f.sup.find("r")->latched.load(), 1);
    ASSERT_TRUE(f.sup.reset("robots=r\n", f.now).ok());
    EXPECT_EQ(f.sup.find("r")->armed.load(), 0);
    f.tick(2'000);
    EXPECT_EQ(f.sup.find("r")->latched.load(), 0);
    ASSERT_TRUE(f.ping("robots=r\n").ok());
    f.tick(600);
    EXPECT_EQ(f.sup.find("r")->latched.load(), 1);
}

// ── Fail closed: unknown and malformed robots ───────────────────────────────

TEST(FailClosed, EstopForAnUnknownRobotIsRefusedAndChangesNothing) {
    Fixture f;
    f.propose(f.request("known"));
    const auto out = f.sup.estop("robots=known,ghost\n", f.now);
    EXPECT_EQ(out.refusal, Refusal::UNKNOWN_ROBOT);
    EXPECT_EQ(f.sup.find("known")->latched.load(), 0) << "refused as a whole";
    EXPECT_EQ(f.sup.find("ghost"), nullptr) << "an unknown robot is not created by an E-STOP";
}

TEST(FailClosed, ResetForAnUnknownRobotIsRefusedAndChangesNothing) {
    Fixture f;
    f.propose(f.request("known"));
    ASSERT_TRUE(f.sup.estop("robots=known\n", f.now).ok());
    const auto out = f.sup.reset("robots=known,ghost\n", f.now);
    EXPECT_EQ(out.refusal, Refusal::UNKNOWN_ROBOT);
    EXPECT_EQ(f.sup.find("known")->latched.load(), 1) << "the latch stays";
}

TEST(FailClosed, MalformedListsAreRefusedWholeAndNothingChanges) {
    Fixture f;
    f.propose(f.request("a"));
    EXPECT_EQ(f.sup.estop("robots=a,bad id\n", f.now).refusal, Refusal::BAD_ROBOT_LIST);
    EXPECT_EQ(f.sup.estop("garbage", f.now).refusal, Refusal::BAD_ROBOT_LIST);
    EXPECT_EQ(f.sup.reset("robots=a,a\n", f.now).refusal, Refusal::BAD_ROBOT_LIST);
    EXPECT_EQ(f.sup.ping("robots=a,b,\n", f.now).refusal, Refusal::BAD_ROBOT_LIST);
    EXPECT_EQ(f.sup.find("a")->latched.load(), 0);
    EXPECT_EQ(f.sup.robot_count(), 1u) << "a refused ping registers nobody";
}

TEST(FailClosed, EstopAndResetNeedAtLeastOneRobot) {
    Fixture f;
    f.propose(f.request("a"));
    EXPECT_EQ(f.sup.estop("", f.now).refusal, Refusal::NO_ROBOT_NAMED);
    EXPECT_EQ(f.sup.reset("", f.now).refusal, Refusal::NO_ROBOT_NAMED);
    EXPECT_EQ(f.sup.find("a")->latched.load(), 0);
}

TEST(FailClosed, ProposalWithAMalformedRobotIdIsIndeterminateNeverPermit) {
    Fixture f;
    for (const char* bad : {"", "robot 1", "robot\"1", "robot,1"}) {
        const auto o = f.propose(f.request(bad));
        EXPECT_EQ(o.verdict, Verdict::INDETERMINATE) << bad;
        EXPECT_EQ(o.refusal, Refusal::BAD_ROBOT_ID) << bad;
        EXPECT_TRUE(has(o.reasons, ReasonCode::INVALID_REQUEST));
    }
    EXPECT_EQ(f.sup.robot_count(), 0u);
}

// ── The bounded table ───────────────────────────────────────────────────────

TEST(Table, HoldsExactlyKMaxRobotsAndRefusesTheNext) {
    Fixture f;
    for (std::size_t i = 0; i < kMaxRobots; ++i) {
        EXPECT_EQ(f.propose(f.request("r" + std::to_string(i))).verdict, Verdict::PERMIT) << i;
    }
    EXPECT_EQ(f.sup.robot_count(), kMaxRobots);
    const auto extra = f.propose(f.request("one-too-many"));
    EXPECT_EQ(extra.verdict, Verdict::INDETERMINATE);
    EXPECT_EQ(extra.refusal, Refusal::ROBOT_TABLE_FULL);
    EXPECT_NE(extra.verdict, Verdict::PERMIT);
    EXPECT_EQ(f.sup.robot_count(), kMaxRobots);
    EXPECT_EQ(f.sup.refused_table_full(), 1u);
    // Robots already in the table are not disturbed.
    EXPECT_EQ(f.propose(f.request("r0")).verdict, Verdict::PERMIT);
}

TEST(Table, AFullTableRefusesAPingThatNamesANewRobotWholeAndRegistersNobody) {
    Fixture f;
    for (std::size_t i = 0; i < kMaxRobots - 1; ++i) f.propose(f.request("r" + std::to_string(i)));
    const auto out = f.ping("robots=new-1,new-2\n");   // only one slot is free
    EXPECT_EQ(out.refusal, Refusal::ROBOT_TABLE_FULL);
    EXPECT_EQ(f.sup.robot_count(), kMaxRobots - 1);
    EXPECT_TRUE(f.ping("robots=new-1\n").ok());
    EXPECT_EQ(f.sup.robot_count(), kMaxRobots);
}

TEST(Table, ASilentUnlatchedRobotIsForgottenAndItsSlotIsReused) {
    Fixture f;
    for (std::size_t i = 0; i < kMaxRobots; ++i) f.propose(f.request("r" + std::to_string(i)));
    f.tick(61'000);                                    // past forget_after, nobody armed
    EXPECT_EQ(f.sup.robot_count(), 0u);
    EXPECT_EQ(f.sup.forgotten(), kMaxRobots);
    EXPECT_EQ(f.propose(f.request("fresh")).verdict, Verdict::PERMIT);
}

TEST(Table, ALatchedRobotIsNeverForgotten) {
    Fixture f;
    f.propose(f.request("stopped"));
    f.propose(f.request("idle"));
    ASSERT_TRUE(f.sup.estop("robots=stopped\n", f.now).ok());
    f.tick(10 * 60'000);                               // ten minutes
    ASSERT_NE(f.sup.find("stopped"), nullptr);
    EXPECT_EQ(f.sup.find("stopped")->latched.load(), 1);
    EXPECT_EQ(f.sup.find("idle"), nullptr);
}

TEST(Table, LatchedRobotsCannotBeUsedToEvictAndClientsCannotFillTheTableForGood) {
    Fixture f;
    for (std::size_t i = 0; i < kMaxRobots; ++i) f.propose(f.request("r" + std::to_string(i)));
    // All slots held by LATCHED robots: a newcomer is refused, however long we wait.
    for (std::size_t i = 0; i < kMaxRobots; ++i) {
        ASSERT_TRUE(f.sup.estop(("robots=r" + std::to_string(i) + "\n").c_str(), f.now).ok());
    }
    f.tick(10 * 60'000);
    EXPECT_EQ(f.propose(f.request("newcomer")).verdict, Verdict::INDETERMINATE);
    // An operator reset frees them to be forgotten again.
    ASSERT_TRUE(f.sup.reset("robots=r0\n", f.now).ok());
    f.tick(61'000);
    EXPECT_EQ(f.sup.find("r0"), nullptr);
    EXPECT_EQ(f.propose(f.request("newcomer")).verdict, Verdict::PERMIT);
}

// ── Reports ─────────────────────────────────────────────────────────────────

TEST(Report, StatusJsonNamesEachRobot) {
    Fixture f;
    f.propose(f.request("a"));
    f.propose(f.request("b"));
    ASSERT_TRUE(f.sup.estop("robots=b\n", f.now).ok());
    const std::string all = f.sup.status_json({});
    EXPECT_NE(all.find("\"site_stop\":0"), std::string::npos) << all;
    EXPECT_NE(all.find("{\"id\":\"a\",\"latched\":0"), std::string::npos) << all;
    EXPECT_NE(all.find("{\"id\":\"b\",\"latched\":1"), std::string::npos) << all;
    EXPECT_EQ(f.sup.status_json({"b"}).rfind("{\"latched\":1", 0), 0u) << "all named robots latched";
    EXPECT_EQ(f.sup.status_json({"a"}).rfind("{\"latched\":0", 0), 0u);
    EXPECT_EQ(f.sup.status_json({"a", "b"}).rfind("{\"latched\":0", 0), 0u) << "a is not latched";
    EXPECT_EQ(f.sup.status_json({"ghost"}).rfind("{\"latched\":0", 0), 0u) << "unknown is never reported latched-safe";
}

TEST(Report, DecisionJsonCarriesRobotAndRefusalWhenSet) {
    const std::string plain = decision_json(3, Verdict::PERMIT, {}, 5);
    EXPECT_EQ(plain.find("robot"), std::string::npos);
    EXPECT_EQ(plain.find("refusal"), std::string::npos);
    const std::string full = decision_json(3, Verdict::INDETERMINATE, {ReasonCode::INVALID_REQUEST},
                                           0, "robot-9", Refusal::ROBOT_TABLE_FULL);
    EXPECT_NE(full.find("\"robot\":\"robot-9\""), std::string::npos);
    EXPECT_NE(full.find("\"refusal\":\"robot_table_full\""), std::string::npos);
}

// ── Site-wide STOP ─────────────────────────────────────────────────────────

TEST(SiteStop, StopsEveryKnownRobotWithItsOwnReason) {
    Fixture f;
    f.propose(f.request("robot-1"));
    f.propose(f.request("robot-2"));
    f.propose(f.request("robot-3"));
    EXPECT_FALSE(f.sup.site_stop());
    ASSERT_TRUE(f.sup.site_stop(f.now).ok());
    EXPECT_TRUE(f.sup.site_stop());
    for (const char* id : {"robot-1", "robot-2", "robot-3"}) {
        const auto o = f.propose(f.request(id));
        EXPECT_EQ(o.verdict, Verdict::STOP_REQUESTED) << id;
        EXPECT_TRUE(has(o.reasons, ReasonCode::SITE_STOP_ACTIVE)) << id;
        EXPECT_FALSE(has(o.reasons, ReasonCode::EMERGENCY_LATCHED)) << id << ": not a latch";
        EXPECT_EQ(f.sup.find(id)->latched.load(), 0) << id;
    }
    EXPECT_EQ(f.sup.site_stops(), 1u);
}

TEST(SiteStop, ARobotFirstSeenWhileItIsSetIsStoppedToo) {
    Fixture f;
    ASSERT_TRUE(f.sup.site_stop(f.now).ok());
    const auto o = f.propose(f.request("newcomer"));
    EXPECT_EQ(o.verdict, Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(o.reasons, ReasonCode::SITE_STOP_ACTIVE));
    EXPECT_EQ(o.robot_id, "newcomer");
}

TEST(SiteStop, ALatchedRobotKeepsItsOwnReasonAsWell) {
    Fixture f;
    f.propose(f.request("robot-1"));
    ASSERT_TRUE(f.sup.estop("robots=robot-1\n", f.now).ok());
    ASSERT_TRUE(f.sup.site_stop(f.now).ok());
    const auto o = f.propose(f.request("robot-1"));
    EXPECT_EQ(o.verdict, Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(o.reasons, ReasonCode::EMERGENCY_LATCHED));
    EXPECT_TRUE(has(o.reasons, ReasonCode::SITE_STOP_ACTIVE));
}

TEST(SiteStop, APerRobotResetDoesNotLiftIt) {
    Fixture f;
    f.propose(f.request("robot-1"));
    ASSERT_TRUE(f.sup.estop("robots=robot-1\n", f.now).ok());
    ASSERT_TRUE(f.sup.site_stop(f.now).ok());
    ASSERT_TRUE(f.sup.reset("robots=robot-1\n", f.now).ok());
    EXPECT_TRUE(f.sup.site_stop());
    const auto o = f.propose(f.request("robot-1"));
    EXPECT_EQ(o.verdict, Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(o.reasons, ReasonCode::SITE_STOP_ACTIVE));
    EXPECT_FALSE(has(o.reasons, ReasonCode::EMERGENCY_LATCHED)) << "its own latch was reset";
}

TEST(SiteStop, ClearingItNeverClearsALatch) {
    Fixture f;
    f.propose(f.request("robot-1"));
    f.propose(f.request("robot-2"));
    ASSERT_TRUE(f.sup.estop("robots=robot-2\n", f.now).ok());
    ASSERT_TRUE(f.sup.site_stop(f.now).ok());
    ASSERT_TRUE(f.sup.site_clear(f.now).ok());
    EXPECT_FALSE(f.sup.site_stop());
    EXPECT_EQ(f.sup.site_clears(), 1u);
    EXPECT_EQ(f.propose(f.request("robot-1")).verdict, Verdict::PERMIT);
    const auto latched = f.propose(f.request("robot-2"));
    EXPECT_EQ(latched.verdict, Verdict::STOP_REQUESTED);
    EXPECT_TRUE(has(latched.reasons, ReasonCode::EMERGENCY_LATCHED));
    EXPECT_FALSE(has(latched.reasons, ReasonCode::SITE_STOP_ACTIVE));
    EXPECT_EQ(f.sup.find("robot-2")->latched.load(), 1);
}

TEST(SiteStop, EstopAndResetNeverTouchTheFlag) {
    Fixture f;
    f.propose(f.request("robot-1"));
    ASSERT_TRUE(f.sup.estop("robots=robot-1\n", f.now).ok());
    EXPECT_FALSE(f.sup.site_stop()) << "a per-robot e-stop is not a site-wide STOP";
    ASSERT_TRUE(f.sup.site_stop(f.now).ok());
    ASSERT_TRUE(f.sup.reset("robots=robot-1\n", f.now).ok());
    EXPECT_TRUE(f.sup.site_stop());
}

TEST(SiteStop, StatusJsonReportsIt) {
    Fixture f;
    f.propose(f.request("a"));
    EXPECT_NE(f.sup.status_json({}).find("\"site_stop\":0"), std::string::npos);
    ASSERT_TRUE(f.sup.site_stop(f.now).ok());
    EXPECT_NE(f.sup.status_json({}).find("\"site_stop\":1"), std::string::npos);
    EXPECT_NE(f.sup.status_json({"a"}).find("\"site_stop\":1"), std::string::npos) << "every pong carries it";
    EXPECT_EQ(f.sup.status_json({"a"}).rfind("{\"latched\":0", 0), 0u) << "the site-wide STOP is not a latch";
}