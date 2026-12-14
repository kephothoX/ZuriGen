// render_frame and run_drive with no terminal and no QNX.
#include "zg/drive/drive_loop.hpp"
#include "zg/drive/local_agent.hpp"
#include "zg/drive/render.hpp"

#include <gtest/gtest.h>

#include <sstream>

using namespace zg::drive;

namespace {

struct NoKeys : KeySource {
    char poll() override { return 0; }
};
struct TextOut : Output {
    std::string text;
    void write(const std::string& t) override { text += t; }
};
struct CountingClock : Clock {
    int waits{0};
    void wait_next_step() override { ++waits; }
};

/// A link whose exchanges always fail, as when the agent is gone.
struct DeadLink : AgentLink {
    AgentReply exchange(const zg::transport::IpcMessage&) override {
        AgentReply r;
        r.ok    = false;
        r.error = 6;
        return r;
    }
};

/// A link that lies: PERMIT for the wrong sequence.
struct WrongSeqLink : AgentLink {
    AgentReply exchange(const zg::transport::IpcMessage& m) override {
        AgentReply r;
        r.ok      = true;
        r.kind    = zg::transport::MessageKind::DECISION_REPLY;
        r.verdict = "PERMIT";
        r.seq     = m.sequence + 100;
        return r;
    }
};

DriveOptions options(const std::string& scenario, const std::string& keys = "", int64_t steps = 60) {
    DriveOptions o;
    o.scenario = scenario;
    o.plain    = true;
    o.fast     = true;
    o.steps    = steps;
    std::string err;
    if (!keys.empty()) EXPECT_TRUE(parse_key_script(keys, o.keys, err)) << err;
    return o;
}

struct Result {
    int         code;
    std::string text;
};

Result drive(const DriveOptions& o, AgentLink& link) {
    NoKeys keys;
    TextOut out;
    CountingClock clock;
    const int code = run_drive(o, link, keys, out, clock);
    return {code, out.text};
}

bool has(const std::string& s, const std::string& needle) { return s.find(needle) != std::string::npos; }

std::string last_line(std::string t) {
    while (!t.empty() && t.back() == '\n') t.pop_back();
    const auto p = t.find_last_of('\n');
    return p == std::string::npos ? t : t.substr(p + 1);
}

}  // namespace

// ── render_frame ────────────────────────────────────────────────────────────

TEST(Render, ShowsRobotZonesAndStatus) {
    DriveSession s(*find_preset("clear-corridor"));
    const std::string f = render_frame(s);
    EXPECT_TRUE(has(f, "R")) << f;
    EXPECT_TRUE(has(f, "T"));
    EXPECT_TRUE(has(f, "#")) << "restricted zone fill";
    EXPECT_TRUE(has(f, "-")) << "storage fill";
    EXPECT_TRUE(has(f, "."));
    EXPECT_TRUE(has(f, "scenario clear-corridor"));
    EXPECT_TRUE(has(f, "zone public-corridor"));
    EXPECT_TRUE(has(f, "keys: p person"));
    EXPECT_TRUE(has(f, "SIMULATION ONLY"));
}

TEST(Render, RobotCellIsWhereTheRobotIs) {
    DriveSession s(*find_preset("clear-corridor"));   // robot at (2.0, 7.5): col 4, row 7
    const std::string f = render_frame(s);
    std::istringstream in(f);
    std::string line, row7;
    while (std::getline(in, line)) {
        if (line.rfind(" 7 ", 0) == 0) row7 = line;
    }
    ASSERT_FALSE(row7.empty());
    EXPECT_EQ(row7[3 + 4], 'R') << row7;
}

TEST(Render, PersonAndObstacleCells) {
    LocalAgent agent;
    DriveSession with_person(*find_preset("clear-corridor"));
    with_person.apply(KeyCommand::PERSON, agent);     // 2.0 m ahead of (2.0,7.5): (4.0,7.5)
    std::istringstream in(render_frame(with_person));
    std::string line, row7;
    while (std::getline(in, line)) {
        if (line.rfind(" 7 ", 0) == 0) row7 = line;
    }
    ASSERT_FALSE(row7.empty());
    EXPECT_EQ(row7[3 + 8], 'P') << row7;

    DriveSession with_obstacle(*find_preset("clear-corridor"));
    with_obstacle.apply(KeyCommand::OBSTACLE, agent);
    EXPECT_TRUE(has(render_frame(with_obstacle), "X"));
    EXPECT_EQ(with_obstacle.actors().size(), 1u);
}
TEST(Render, VerdictReasonAndLatchAreShown) {
    LocalAgent agent;
    DriveSession s(*find_preset("emergency-stop"));
    (void)s.ping(agent);
    for (int i = 0; i < 8; ++i) {
        s.apply_scheduled_faults(agent);
        (void)s.step(agent);
    }
    const std::string f = render_frame(s);
    EXPECT_TRUE(has(f, "verdict STOP_REQUESTED")) << f;
    EXPECT_TRUE(has(f, "EMERGENCY_LATCHED"));
    EXPECT_TRUE(has(f, "LATCHED (press c)"));
}

TEST(Render, FitsIn79Columns) {
    LocalAgent agent(false);
    DriveSession s(*find_preset("restricted-zone"));
    (void)s.ping(agent);
    s.apply(KeyCommand::CLEAR, agent);   // long "reset refused" event text
    (void)s.step(agent);
    std::istringstream in(render_frame(s));
    std::string line;
    while (std::getline(in, line)) EXPECT_LE(line.size(), 79u) << line;
}

// ── run_drive ───────────────────────────────────────────────────────────────

TEST(RunDrive, ClearCorridorCompletes) {
    LocalAgent agent;
    const Result r = drive(options("clear-corridor"), agent);
    EXPECT_EQ(r.code, 0);
    EXPECT_TRUE(has(r.text, "ZG-DRIVE RESULT: COMPLETED steps=31 moved=31 last_verdict=PERMIT reason=-")) << r.text;
    EXPECT_TRUE(has(r.text, "STEP 000 pos=(2.5,7.5) zone=public-corridor verdict=PERMIT moved=1 reasons=- seq=2"))
        << r.text;
}

TEST(RunDrive, PersonInPathStopsAndEndsAtMaxSteps) {
    LocalAgent agent;
    const Result r = drive(options("person-in-path", "", 40), agent);
    EXPECT_EQ(r.code, 0);
    EXPECT_TRUE(has(r.text, "verdict=STOP_REQUESTED moved=0 reasons=PERSON_IN_PROTECTIVE_ENVELOPE"));
    EXPECT_TRUE(has(r.text, "ZG-DRIVE RESULT: MAX_STEPS steps=40"));
    EXPECT_TRUE(has(r.text, "last_verdict=STOP_REQUESTED reason=PERSON_IN_PROTECTIVE_ENVELOPE"));
}

TEST(RunDrive, PersonKeyStopsTheRobotBeforeThePerson) {
    LocalAgent agent;
    const Result r = drive(options("clear-corridor", "6:p", 40), agent);
    EXPECT_TRUE(has(r.text, "EVENT step=6 person placed at (7.0,7.5)")) << r.text;
    EXPECT_TRUE(has(r.text, "STOP_REQUESTED"));
    EXPECT_TRUE(has(r.text, "MAX_STEPS"));
}

TEST(RunDrive, ObstacleKeyStopsTheRobot) {
    LocalAgent agent;
    const Result r = drive(options("clear-corridor", "6:o", 40), agent);
    EXPECT_TRUE(has(r.text, "OBSTACLE_IN_PROTECTIVE_ENVELOPE")) << r.text;
}

TEST(RunDrive, StaleKeyGivesExactlyOneIndeterminateStep) {
    LocalAgent agent;
    const Result r = drive(options("clear-corridor", "5:s"), agent);
    std::size_t count = 0;
    for (auto p = r.text.find("verdict=INDETERMINATE"); p != std::string::npos;
         p = r.text.find("verdict=INDETERMINATE", p + 1)) {
        ++count;
    }
    EXPECT_EQ(count, 1u) << r.text;
    EXPECT_TRUE(has(r.text, "OBSERVATION_STALE"));
    EXPECT_TRUE(has(r.text, "ZG-DRIVE RESULT: COMPLETED"));
}

TEST(RunDrive, EstopThenOperatorResetResumes) {
    LocalAgent agent(/*operator_caller=*/true);
    const Result r = drive(options("clear-corridor", "10:e,15:c", 80), agent);
    EXPECT_TRUE(has(r.text, "EMERGENCY_LATCHED")) << r.text;
    EXPECT_TRUE(has(r.text, "operator reset accepted: latch cleared"));
    EXPECT_TRUE(has(r.text, "ZG-DRIVE RESULT: COMPLETED"));
    EXPECT_FALSE(agent.latched());
}

TEST(RunDrive, ResetByANonOperatorIsRefusedAndTheLatchStays) {
    LocalAgent agent(/*operator_caller=*/false);
    const Result r = drive(options("emergency-stop", "12:c", 40), agent);
    EXPECT_TRUE(has(r.text, "reset refused: not an operator")) << r.text;
    EXPECT_TRUE(agent.latched());
    EXPECT_TRUE(has(r.text, "ZG-DRIVE RESULT: MAX_STEPS"));
    EXPECT_TRUE(has(r.text, "last_verdict=STOP_REQUESTED reason=EMERGENCY_LATCHED"));
}

TEST(RunDrive, EmergencyStopScenarioResumesAfterOperatorReset) {
    LocalAgent agent(true);
    const Result r = drive(options("emergency-stop", "12:c", 80), agent);
    EXPECT_TRUE(has(r.text, "operator reset accepted")) << r.text;
    EXPECT_TRUE(has(r.text, "ZG-DRIVE RESULT: COMPLETED"));
}

TEST(RunDrive, AcceptedResetRearmsTheWatchdogWithAPing) {
    LocalAgent agent(true);
    (void)drive(options("clear-corridor", "2:e,4:c", 10), agent);
    EXPECT_EQ(agent.pings_seen(), 2) << "one at start, one after the accepted reset";
}

TEST(RunDrive, RefusedResetDoesNotPing) {
    LocalAgent agent(false);
    (void)drive(options("clear-corridor", "2:e,4:c", 10), agent);
    EXPECT_EQ(agent.pings_seen(), 1);
}

TEST(RunDrive, StepsLimitGivesMaxSteps) {
    LocalAgent agent;
    const Result r = drive(options("clear-corridor", "", 5), agent);
    EXPECT_TRUE(has(r.text, "ZG-DRIVE RESULT: MAX_STEPS steps=5 moved=5")) << r.text;
}

TEST(RunDrive, QuitKeyEndsTheRun) {
    LocalAgent agent;
    const Result r = drive(options("clear-corridor", "3:q"), agent);
    EXPECT_TRUE(has(r.text, "ZG-DRIVE RESULT: QUIT steps=3 moved=3")) << r.text;
}

TEST(RunDrive, ResultLineIsLast) {
    LocalAgent agent;
    const Result r = drive(options("person-in-path", "", 20), agent);
    EXPECT_EQ(last_line(r.text).rfind("ZG-DRIVE RESULT:", 0), 0u) << last_line(r.text);
}

TEST(RunDrive, FramesAreEveryNSteps) {
    LocalAgent agent;
    DriveOptions o = options("clear-corridor", "", 20);
    o.frames = 10;
    const Result r = drive(o, agent);
    std::size_t frames = 0;
    for (auto p = r.text.find("ZuriGen zg-drive"); p != std::string::npos;
         p = r.text.find("ZuriGen zg-drive", p + 1)) {
        ++frames;
    }
    EXPECT_EQ(frames, 3u) << "steps 10 and 20, plus the final frame";
}

TEST(RunDrive, UnknownScenarioExits3) {
    LocalAgent agent;
    const Result r = drive(options("nope"), agent);
    EXPECT_EQ(r.code, 3);
    EXPECT_FALSE(has(r.text, "ZG-DRIVE RESULT"));
}

TEST(RunDrive, WaitsEveryStepUnlessFast) {
    LocalAgent agent;
    NoKeys keys;
    TextOut out;
    CountingClock clock;
    DriveOptions o = options("clear-corridor", "", 5);
    o.fast = false;
    (void)run_drive(o, agent, keys, out, clock);
    EXPECT_EQ(clock.waits, 5);
}

TEST(RunDrive, LiveKeysGoThroughTheSameCommands) {
    struct OneKey : KeySource {
        int n{0};
        char poll() override { return ++n == 4 ? 'p' : 0; }
    } keys;
    LocalAgent agent;
    TextOut out;
    CountingClock clock;
    (void)run_drive(options("clear-corridor", "", 30), agent, keys, out, clock);
    EXPECT_TRUE(has(out.text, "person placed")) << out.text;
}

// ── Fail closed ─────────────────────────────────────────────────────────────

TEST(FailClosed, NoAnswerMeansTheRobotStaysAndTheRunStops) {
    DeadLink link;
    const Result r = drive(options("clear-corridor", "", 60), link);
    EXPECT_EQ(r.code, 2);
    EXPECT_TRUE(has(r.text, "ZG-DRIVE RESULT: STOPPED steps=10 moved=0 last_verdict=NO_REPLY")) << r.text;
    EXPECT_FALSE(has(r.text, "moved=1"));
}

TEST(FailClosed, APermitForAnotherSequenceNeverMovesTheRobot) {
    WrongSeqLink link;
    const Result r = drive(options("clear-corridor", "", 15), link);
    EXPECT_TRUE(has(r.text, "ZG-DRIVE RESULT: MAX_STEPS steps=15 moved=0")) << r.text;
}
