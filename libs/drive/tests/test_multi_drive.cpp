// Several robots through one agent (LocalAgent runs the agent's own portable
// per-robot logic): the multi-robot presets with their expected verdicts,
// per-robot stops, the site-wide STOP (one message, every robot, operator clear
// independent of the per-robot latches), keys, and fail-closed handling.
#include "zg/drive/agent_reply.hpp"
#include "zg/drive/drive_loop.hpp"
#include "zg/drive/local_agent.hpp"
#include "zg/drive/multi_drive.hpp"
#include "zg/drive/render.hpp"
#include "zg/transport/robot_supervisor.hpp"

#include <gtest/gtest.h>

#include <cerrno>
#include <sstream>

using namespace zg::drive;
using zg::transport::MessageKind;

namespace {

struct NoKeys : KeySource {
    char poll() override { return 0; }
};
struct TextOut : Output {
    std::string text;
    void write(const std::string& t) override { text += t; }
};
struct NoClock : Clock {
    void wait_next_step() override {}
};

DriveOptions options(const std::string& scenario, const std::string& keys = "", int64_t steps = 80) {
    DriveOptions o;
    o.scenario = scenario;
    o.plain    = true;
    o.fast     = true;
    o.steps    = steps;
    std::string err;
    if (!keys.empty()) EXPECT_TRUE(parse_key_script(keys, o.keys, err)) << err;
    return o;
}

std::string drive(const DriveOptions& o, AgentLink& link, int* code = nullptr) {
    NoKeys keys;
    TextOut out;
    NoClock clock;
    const int c = run_drive(o, link, keys, out, clock);
    if (code) *code = c;
    return out.text;
}

bool has(const std::string& s, const std::string& needle) { return s.find(needle) != std::string::npos; }

/// The last STEP line of a robot, or "".
std::string last_step(const std::string& text, const std::string& robot) {
    std::string found;
    std::istringstream in(text);
    std::string line;
    const std::string tag = " robot=" + robot + " ";
    while (std::getline(in, line)) {
        if (line.rfind("STEP ", 0) == 0 && line.find(tag) != std::string::npos) found = line;
    }
    return found;
}

zg::transport::IpcMessage frame(MessageKind k, const std::string& payload, int64_t seq = 1) {
    return make_frame(k, seq, payload);
}

}  // namespace

// ── Presets ─────────────────────────────────────────────────────────────────

TEST(MultiPresets, AreListedAndFindable) {
    EXPECT_EQ(multi_drive_presets().size(), 7u);
    for (const char* id : {"site-stop", "estop-and-site-stop", "five-robots-three-stopped"}) {
        EXPECT_NE(find_multi_preset(id), nullptr) << id;
    }
    for (const auto& p : multi_drive_presets()) {
        EXPECT_EQ(find_multi_preset(p.id), &p);
        EXPECT_GE(p.robots.size(), 2u) << p.id;
        EXPECT_EQ(find_preset(p.id), nullptr) << "kept apart from the single-robot list: " << p.id;
    }
    EXPECT_EQ(find_multi_preset("nope"), nullptr);
}

TEST(MultiDrive, TwoRobotsClearBothArrive) {
    LocalAgent agent;
    int code = -1;
    const std::string t = drive(options("two-robots-clear"), agent, &code);
    EXPECT_EQ(code, 0);
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-01 arrived=1 moved=31 last_verdict=PERMIT reason=-")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-02 arrived=1 moved=31 last_verdict=PERMIT reason=-")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE RESULT: COMPLETED steps=31 moved=62 robots=2 arrived=2 "
                       "last_verdict=PERMIT reason=-")) << t;
    EXPECT_FALSE(has(t, "STOP_REQUESTED")) << "nobody is in anybody's way";
    EXPECT_EQ(agent.robots().robot_count(), 2u);
}

TEST(MultiDrive, PersonInOneLaneStopsOnlyThatRobot) {
    LocalAgent agent;
    const std::string t = drive(options("two-robots-person", "", 60), agent);
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-01 arrived=1")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-02 arrived=0")) << t;
    EXPECT_TRUE(has(last_step(t, "robot-02"), "verdict=STOP_REQUESTED moved=0 reasons=PERSON_IN_PROTECTIVE_ENVELOPE"))
        << last_step(t, "robot-02");
    EXPECT_FALSE(has(t, "robot=robot-01 pos=(18.0,7.5) zone=public-corridor verdict=STOP"));
    EXPECT_TRUE(has(t, "ZG-DRIVE RESULT: MAX_STEPS steps=60 moved="));
    EXPECT_TRUE(has(t, "arrived=1 last_verdict=STOP_REQUESTED reason=PERSON_IN_PROTECTIVE_ENVELOPE"));
}

TEST(MultiDrive, RobotEstopLatchesOnlyThatRobot) {
    LocalAgent agent;
    const std::string t = drive(options("robot-estop", "", 60), agent);
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-01 arrived=1")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-02 arrived=0 moved=6 last_verdict=STOP_REQUESTED reason=EMERGENCY_LATCHED")) << t;
    EXPECT_TRUE(agent.latched("robot-02"));
    EXPECT_FALSE(agent.latched("robot-01"));
}

TEST(MultiDrive, HeadOnRobotsStopEachOtherWithoutCoordination) {
    LocalAgent agent;
    const std::string t = drive(options("head-on", "", 80), agent);
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-01 arrived=0")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-02 arrived=0")) << t;
    EXPECT_TRUE(has(last_step(t, "robot-01"), "verdict=STOP_REQUESTED moved=0 reasons=OBSTACLE_IN_PROTECTIVE_ENVELOPE"));
    EXPECT_TRUE(has(last_step(t, "robot-02"), "verdict=STOP_REQUESTED moved=0 reasons=OBSTACLE_IN_PROTECTIVE_ENVELOPE"));
    // Neither robot left its straight line: nobody was told to give way.
    EXPECT_TRUE(has(last_step(t, "robot-01"), ",7.5)"));
    EXPECT_TRUE(has(last_step(t, "robot-02"), ",7.5)"));
}

TEST(MultiDrive, KeysTargetARobotWithAtSyntax) {
    LocalAgent agent(true);
    const std::string t = drive(options("two-robots-clear", "8:e@robot-02,12:c@robot-02", 80), agent);
    EXPECT_TRUE(has(t, "EVENT step=8 robot-02: emergency stop sent: robot-02 is latched")) << t;
    EXPECT_TRUE(has(t, "EVENT step=12 robot-02: operator reset accepted: latch cleared")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE RESULT: COMPLETED")) << t;
    EXPECT_FALSE(agent.latched());
}

TEST(MultiDrive, KeyForAnUnknownRobotDoesNothing) {
    LocalAgent agent;
    const std::string t = drive(options("two-robots-clear", "3:e@ghost", 80), agent);
    EXPECT_TRUE(has(t, "unknown robot 'ghost'")) << t;
    EXPECT_FALSE(agent.latched());
    EXPECT_TRUE(has(t, "ZG-DRIVE RESULT: COMPLETED"));
}

TEST(MultiDrive, ResultLineIsLast) {
    LocalAgent agent;
    const std::string t = drive(options("head-on", "", 30), agent);
    std::string tail = t;
    while (!tail.empty() && tail.back() == '\n') tail.pop_back();
    const auto p = tail.find_last_of('\n');
    EXPECT_EQ(tail.substr(p + 1).rfind("ZG-DRIVE RESULT:", 0), 0u);
}

// ── Each robot's own permit gate ────────────────────────────────────────────

TEST(MultiDrive, APermitNamingAnotherRobotNeverMovesThisOne) {
    struct WrongRobotLink : AgentLink {
        AgentReply exchange(const zg::transport::IpcMessage& m) override {
            AgentReply r;
            r.ok = true;
            r.kind = MessageKind::DECISION_REPLY;
            r.verdict = "PERMIT";
            r.seq = m.sequence;
            r.robot = "robot-02";          // a decision for somebody else
            return r;
        }
    } link;
    DriveSession s(*find_preset("clear-corridor"), "robot-01");
    const StepResult r = s.step(link);
    EXPECT_FALSE(r.moved);
    EXPECT_EQ(s.last_verdict(), "INDETERMINATE");
}

TEST(MultiDrive, ARefusalFromTheAgentNeverMovesTheRobot) {
    struct RefusingLink : AgentLink {
        AgentReply exchange(const zg::transport::IpcMessage& m) override {
            AgentReply r;
            r.ok = true;
            r.kind = MessageKind::DECISION_REPLY;
            r.verdict = "PERMIT";          // even a (wrong) PERMIT with a refusal is not a permit
            r.seq = m.sequence;
            r.refusal = "robot_table_full";
            return r;
        }
    } link;
    DriveSession s(*find_preset("clear-corridor"));
    EXPECT_FALSE(s.step(link).moved);
}

TEST(MultiDrive, EachRobotHasItsOwnSequenceAndGate) {
    LocalAgent agent;
    MultiDriveSession s(*find_multi_preset("two-robots-clear"));
    s.ping_all(agent);
    for (int i = 0; i < 3; ++i) (void)s.step(agent);
    EXPECT_EQ(s.robot(0).last_seq(), s.robot(1).last_seq());   // same count, separate counters
    EXPECT_EQ(s.robot(0).moves(), 3);
    EXPECT_EQ(s.robot(1).moves(), 3);
    EXPECT_NE(s.robot(0).robot().y, s.robot(1).robot().y);
}

// ── The agent logic behind the link: isolation and fail-closed ─────────────

TEST(LocalAgentRobots, PingNamesAndArmsRobots) {
    LocalAgent agent;
    const AgentReply r = agent.exchange(frame(MessageKind::HEALTH_PING, "robots=a,b\n"));
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.kind, MessageKind::HEALTH_PONG);
    ASSERT_EQ(r.robots.size(), 2u);
    EXPECT_EQ(r.robots[0].id, "a");
    EXPECT_TRUE(r.robots[0].armed);
}

TEST(LocalAgentRobots, EstopOfAnUnknownRobotIsRefused) {
    LocalAgent agent;
    const AgentReply r = agent.exchange(frame(MessageKind::ESTOP_NOTIFY, "robots=ghost\n"));
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.kind, MessageKind::DECISION_REPLY);
    EXPECT_EQ(r.refusal, "unknown_robot");
    EXPECT_EQ(r.verdict, "INDETERMINATE");
    EXPECT_EQ(agent.robots().robot_count(), 0u);
}

TEST(LocalAgentRobots, EstopWithoutARobotIsRefused) {
    LocalAgent agent;
    (void)agent.exchange(frame(MessageKind::HEALTH_PING, "robots=a\n"));
    const AgentReply r = agent.exchange(frame(MessageKind::ESTOP_NOTIFY, ""));
    EXPECT_EQ(r.refusal, "no_robot_named");
    EXPECT_FALSE(agent.latched());
}

TEST(LocalAgentRobots, WatchdogTripsPerRobot) {
    LocalAgent agent;
    DriveSession a(*find_preset("clear-corridor"), "robot-a");
    DriveSession b(*find_preset("clear-corridor"), "robot-b");
    (void)a.ping(agent);
    (void)b.ping(agent);
    for (int i = 0; i < 8; ++i) {
        (void)a.step(agent);        // robot-a keeps talking, robot-b is silent
        agent.tick(100);
    }
    EXPECT_FALSE(agent.latched("robot-a"));
    EXPECT_TRUE(agent.latched("robot-b"));
    const StepResult r = b.step(agent);
    EXPECT_FALSE(r.moved);
    EXPECT_EQ(b.last_verdict(), "STOP_REQUESTED");
}

TEST(LocalAgentRobots, TableFullRefusesTheSeventeenthRobotNeverPermits) {
    LocalAgent agent;
    for (std::size_t i = 0; i < zg::transport::kMaxRobots; ++i) {
        DriveSession s(*find_preset("clear-corridor"), "r" + std::to_string(i));
        EXPECT_TRUE(s.step(agent).moved) << i;
    }
    DriveSession extra(*find_preset("clear-corridor"), "one-too-many");
    const StepResult r = extra.step(agent);
    EXPECT_FALSE(r.moved);
    EXPECT_EQ(r.reply.refusal, "robot_table_full");
    EXPECT_NE(extra.last_verdict(), "PERMIT");
}

TEST(LocalAgentRobots, MalformedRobotIdIsIndeterminate) {
    LocalAgent agent;
    DriveSession s(*find_preset("clear-corridor"), "bad id");
    const StepResult r = s.step(agent);
    EXPECT_FALSE(r.moved);   // the codec refuses to encode the ID: the agent gets an empty request
    EXPECT_EQ(s.last_verdict(), "INDETERMINATE");
}

TEST(LocalAgentRobots, NonOperatorCannotReset) {
    LocalAgent agent(false);
    (void)agent.exchange(frame(MessageKind::HEALTH_PING, "robots=a\n"));
    (void)agent.exchange(frame(MessageKind::ESTOP_NOTIFY, "robots=a\n"));
    const AgentReply reset = agent.exchange(frame(MessageKind::RESET_NOTIFY, "robots=a\n"));
    EXPECT_FALSE(reset.ok);
    EXPECT_EQ(reset.error, EPERM);
    EXPECT_TRUE(agent.latched("a"));
}

// ── Reply parsing and rendering ─────────────────────────────────────────────

TEST(Reply, ReadsRobotRefusalAndRobotList) {
    const AgentReply d = reply_from_frame(make_frame(
        MessageKind::DECISION_REPLY, 4,
        "{\"verdict\":\"INDETERMINATE\",\"reason_codes\":[\"INVALID_REQUEST\"],\"seq\":4,\"eval_ns\":0,"
        "\"robot\":\"r9\",\"refusal\":\"robot_table_full\"}"));
    EXPECT_EQ(d.robot, "r9");
    EXPECT_EQ(d.refusal, "robot_table_full");
    const AgentReply p = reply_from_frame(make_frame(
        MessageKind::HEALTH_PONG, 4,
        "{\"latched\":0,\"robots\":[{\"id\":\"a\",\"latched\":1,\"armed\":1},"
        "{\"id\":\"b\",\"latched\":0,\"armed\":0}]}"));
    EXPECT_EQ(p.latched, 0);
    ASSERT_EQ(p.robots.size(), 2u);
    EXPECT_TRUE(p.robots[0].latched);
    EXPECT_FALSE(p.robots[1].armed);
}

TEST(Keys, SiteWideKeysAndRobotKeyScript) {
    EXPECT_EQ(parse_key('x'), KeyCommand::SITE_STOP);
    EXPECT_EQ(parse_key('X'), KeyCommand::SITE_STOP);
    EXPECT_EQ(parse_key('z'), KeyCommand::SITE_CLEAR);
    EXPECT_EQ(parse_key('Z'), KeyCommand::SITE_CLEAR);
    EXPECT_EQ(parse_key('w'), KeyCommand::NONE) << "w reads as a movement key";
    EXPECT_EQ(parse_key('r'), KeyCommand::NONE);
    std::vector<ScriptedKey> keys;
    std::string err;
    ASSERT_TRUE(parse_key_script("5:e@robot-02,9:c", keys, err)) << err;
    EXPECT_EQ(keys[0].robot, "robot-02");
    EXPECT_EQ(keys[1].robot, "");
    ASSERT_TRUE(parse_key_script("10:x,30:z", keys, err)) << err;
    ASSERT_EQ(keys.size(), 2u);
    EXPECT_EQ(keys[0].step, 10);
    EXPECT_EQ(keys[0].key, 'x');
    EXPECT_EQ(keys[1].step, 30);
    EXPECT_EQ(keys[1].key, 'z');
    EXPECT_FALSE(parse_key_script("5:e@bad id", keys, err));
    EXPECT_FALSE(parse_key_script("5:e@", keys, err));
    EXPECT_FALSE(parse_key_script("5:x@robot-01", keys, err)) << "the site-wide STOP names no robot";
    EXPECT_FALSE(parse_key_script("5:z@robot-02", keys, err)) << "the site clear names no robot";
    EXPECT_FALSE(parse_key_script("5:w", keys, err));
    DriveOptions o;
    ASSERT_TRUE(parse_options({"--robot", "robot-02"}, o, err)) << err;
    EXPECT_EQ(o.robot, "robot-02");
    EXPECT_FALSE(parse_options({"--robot", "bad id"}, o, err));
}

TEST(Render, MultiFrameShowsEachRobot) {
    LocalAgent agent;
    MultiDriveSession s(*find_multi_preset("robot-estop"));
    s.ping_all(agent);
    for (int i = 0; i < 8; ++i) {
        s.apply_scheduled_faults(agent);
        (void)s.step(agent);
    }
    const std::string f = render_multi_frame(s);
    EXPECT_TRUE(has(f, "several robots")) << f;
    EXPECT_TRUE(has(f, "1 robot-01")) << f;
    EXPECT_TRUE(has(f, "2 robot-02")) << f;
    EXPECT_FALSE(has(f, "*** SITE-WIDE STOP")) << "no site-wide STOP banner while it is not set: " << f;
    std::istringstream in(f);
    std::string line;
    while (std::getline(in, line)) EXPECT_LE(line.size(), 79u) << line;
}

TEST(Render, SingleFrameFitsTheScreen) {
    LocalAgent agent;
    DriveSession s(*find_preset("clear-corridor"));
    (void)s.ping(agent);
    (void)s.step(agent);
    const std::string f = render_frame(s);
    std::istringstream in(f);
    std::string line;
    while (std::getline(in, line)) EXPECT_LE(line.size(), 79u) << line;
}

// ── Site-wide STOP ──────────────────────────────────────────────────────────

TEST(MultiDrive, SiteStopStopsEveryRobot) {
    LocalAgent agent;
    const std::string t = drive(options("site-stop", "", 40), agent);
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-01 arrived=0 moved=6 last_verdict=STOP_REQUESTED reason=SITE_STOP_ACTIVE")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-02 arrived=0 moved=6 last_verdict=STOP_REQUESTED reason=SITE_STOP_ACTIVE")) << t;
    EXPECT_TRUE(has(t, "*** SITE-WIDE STOP: every robot is stopped")) << "the banner is shown";
    EXPECT_TRUE(has(t, "site_stop=1\n")) << t;
    EXPECT_TRUE(agent.robots().site_stop());
    EXPECT_FALSE(agent.latched("robot-01")) << "the site-wide STOP is not a latch";
}

TEST(MultiDrive, SiteClearLeavesTheEstopLatchAndTheOtherRobotResumes) {
    LocalAgent agent;
    const std::string t = drive(options("estop-and-site-stop", "", 80), agent);
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-01 arrived=1")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-02 arrived=0 moved=6 last_verdict=STOP_REQUESTED reason=EMERGENCY_LATCHED")) << t;
    EXPECT_TRUE(has(t, "robot=robot-02 pos=(5.0,9.0) zone=public-corridor verdict=STOP_REQUESTED moved=0 "
                       "reasons=EMERGENCY_LATCHED,SITE_STOP_ACTIVE")) << "both reasons while both are set: " << t;
    EXPECT_TRUE(has(last_step(t, "robot-02"), "reasons=EMERGENCY_LATCHED seq=")) << last_step(t, "robot-02");
    EXPECT_TRUE(has(t, "site_stop=0\n")) << t;
    EXPECT_FALSE(agent.robots().site_stop());
    EXPECT_TRUE(agent.latched("robot-02"));
}

TEST(MultiDrive, FiveRobotsOnlyTheObstructedThreeStop) {
    LocalAgent agent;
    const std::string t = drive(options("five-robots-three-stopped", "", 80), agent);
    EXPECT_TRUE(has(t, "robots=5 arrived=2")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-01 arrived=1")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-03 arrived=1")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-02 arrived=0")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-04 arrived=0")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE ROBOT robot-05 arrived=0")) << t;
    EXPECT_TRUE(has(last_step(t, "robot-02"), "reasons=PERSON_IN_PROTECTIVE_ENVELOPE")) << last_step(t, "robot-02");
    EXPECT_TRUE(has(last_step(t, "robot-04"), "reasons=PERSON_IN_PROTECTIVE_ENVELOPE")) << last_step(t, "robot-04");
    EXPECT_TRUE(has(last_step(t, "robot-05"), "reasons=OBSTACLE_IN_PROTECTIVE_ENVELOPE")) << last_step(t, "robot-05");
    EXPECT_FALSE(has(t, "SITE_STOP_ACTIVE")) << "no site-wide STOP in this scenario";
}

TEST(MultiDrive, SiteKeysFromTheScriptStopAndClearEveryRobot) {
    LocalAgent agent;   // an operator caller
    const std::string t = drive(options("two-robots-clear", "10:x,30:z"), agent);
    EXPECT_TRUE(has(t, "SITE-WIDE STOP sent")) << t;
    EXPECT_TRUE(has(t, "operator cleared the site-wide STOP")) << t;
    EXPECT_TRUE(has(t, "STEP 015 robot=robot-01 pos=(7.0,7.5) zone=public-corridor verdict=STOP_REQUESTED moved=0 "
                       "reasons=SITE_STOP_ACTIVE")) << t;
    EXPECT_TRUE(has(t, "STEP 015 robot=robot-02 pos=(7.0,9.0) zone=public-corridor verdict=STOP_REQUESTED moved=0 "
                       "reasons=SITE_STOP_ACTIVE")) << t;
    EXPECT_TRUE(has(t, "ZG-DRIVE RESULT: COMPLETED")) << "both robots resume after the clear: " << t;
    EXPECT_TRUE(has(t, "robots=2 arrived=2")) << t;
    EXPECT_TRUE(has(t, "site_stop=0\n")) << t;
}

TEST(MultiDrive, ANonOperatorCannotClearTheSiteWideStop) {
    LocalAgent agent(false);
    const std::string t = drive(options("two-robots-clear", "5:x,10:z", 20), agent);
    EXPECT_TRUE(has(t, "site clear refused: not an operator")) << t;
    EXPECT_TRUE(agent.robots().site_stop());
    EXPECT_TRUE(has(last_step(t, "robot-01"), "verdict=STOP_REQUESTED moved=0 reasons=SITE_STOP_ACTIVE"))
        << last_step(t, "robot-01");
    EXPECT_TRUE(has(t, "site_stop=1\n")) << t;
}

TEST(MultiDrive, ARobotResetDoesNotLiftTheSiteWideStop) {
    LocalAgent agent;
    const std::string t = drive(options("two-robots-clear", "5:x,8:c@robot-01", 20), agent);
    EXPECT_TRUE(agent.robots().site_stop());
    EXPECT_TRUE(has(last_step(t, "robot-01"), "verdict=STOP_REQUESTED moved=0 reasons=SITE_STOP_ACTIVE"))
        << last_step(t, "robot-01");
}

TEST(LocalAgentRobots, SiteStopAndClearAnswerWithAPongCarryingTheFlag) {
    LocalAgent agent;
    (void)agent.exchange(frame(MessageKind::HEALTH_PING, "robots=a,b\n"));
    const AgentReply stop = agent.exchange(frame(MessageKind::SITE_STOP_NOTIFY, ""));
    ASSERT_TRUE(stop.ok);
    EXPECT_EQ(stop.kind, MessageKind::HEALTH_PONG);
    EXPECT_EQ(stop.site_stop, 1);
    const AgentReply ping = agent.exchange(frame(MessageKind::HEALTH_PING, "robots=a\n"));
    EXPECT_EQ(ping.site_stop, 1) << "every pong carries it";
    const AgentReply clear = agent.exchange(frame(MessageKind::SITE_CLEAR_NOTIFY, ""));
    ASSERT_TRUE(clear.ok);
    EXPECT_EQ(clear.site_stop, 0);
}

TEST(LocalAgentRobots, NonOperatorCannotClearTheSiteWideStop) {
    LocalAgent agent(false);
    ASSERT_TRUE(agent.exchange(frame(MessageKind::SITE_STOP_NOTIFY, "")).ok) << "anyone may stop the site";
    const AgentReply clear = agent.exchange(frame(MessageKind::SITE_CLEAR_NOTIFY, ""));
    EXPECT_FALSE(clear.ok);
    EXPECT_EQ(clear.error, EPERM);
    EXPECT_TRUE(agent.robots().site_stop());
}

TEST(Render, MultiFrameShowsTheSiteStopBanner) {
    LocalAgent agent;
    MultiDriveSession s(*find_multi_preset("two-robots-clear"));
    s.ping_all(agent);
    EXPECT_FALSE(has(render_multi_frame(s), "*** SITE-WIDE STOP"));
    s.apply(KeyCommand::SITE_STOP, "", agent);
    EXPECT_EQ(s.site_stop(), 1);
    (void)s.step(agent);
    const std::string f = render_multi_frame(s);
    EXPECT_TRUE(has(f, "*** SITE-WIDE STOP: every robot is stopped. Operator clear: z ***")) << f;
    std::istringstream in(f);
    std::string line;
    while (std::getline(in, line)) EXPECT_LE(line.size(), 79u) << line;
    s.apply(KeyCommand::SITE_CLEAR, "", agent);
    EXPECT_EQ(s.site_stop(), 0);
    EXPECT_FALSE(has(render_multi_frame(s), "*** SITE-WIDE STOP"));
}
