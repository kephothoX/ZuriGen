// Every preset against the agent's demo policy (LocalAgent mirrors zg-agent).
// This confirms the verdicts the guide and the codelab promise.
#include "zg/drive/drive_session.hpp"
#include "zg/drive/local_agent.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

using namespace zg::drive;

namespace {

struct PresetRun {
    std::vector<std::string> verdicts;                 // one per step
    std::vector<std::vector<std::string>> reasons;     // one list per step
    std::vector<bool> moved;
    bool completed{false};
    zg::geometry::Point2D end;
    double max_x_in_restricted_y{0.0};
    bool entered_restricted{false};
};

PresetRun run_preset(const std::string& id, int steps) {
    const DrivePreset* p = find_preset(id);
    EXPECT_NE(p, nullptr) << id;
    LocalAgent agent(true);
    DriveSession s(*p);
    (void)s.ping(agent);
    PresetRun r;
    for (int i = 0; i < steps && !s.reached_destination(); ++i) {
        s.apply_scheduled_faults(agent);
        const StepResult st = s.step(agent);
        r.verdicts.push_back(st.reply.verdict);
        r.reasons.push_back(st.reply.reasons);
        r.moved.push_back(st.moved);
        if (s.robot().x >= 14.0 && s.robot().y <= 5.0) r.entered_restricted = true;
    }
    r.completed = s.reached_destination();
    r.end = s.robot();
    return r;
}

bool has(const std::vector<std::string>& v, const char* s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}

}  // namespace

TEST(PresetVsAgent, ClearCorridorCompletesWithPermitsOnly) {
    const PresetRun r = run_preset("clear-corridor", 100);
    EXPECT_TRUE(r.completed);
    for (const auto& v : r.verdicts) EXPECT_EQ(v, "PERMIT");
    EXPECT_EQ(r.verdicts.size(), 31u);
}

TEST(PresetVsAgent, PersonInPathStopsBeforeThePerson) {
    const PresetRun r = run_preset("person-in-path", 60);
    EXPECT_FALSE(r.completed);
    EXPECT_EQ(r.verdicts.back(), "STOP_REQUESTED");
    EXPECT_TRUE(has(r.reasons.back(), "PERSON_IN_PROTECTIVE_ENVELOPE"));
    EXPECT_LE(r.end.x, 4.8);
    EXPECT_EQ(r.verdicts[0], "PERMIT");
}

TEST(PresetVsAgent, ObstacleInPathStops) {
    const PresetRun r = run_preset("obstacle-in-path", 60);
    EXPECT_FALSE(r.completed);
    EXPECT_EQ(r.verdicts.back(), "STOP_REQUESTED");
    EXPECT_TRUE(has(r.reasons.back(), "OBSTACLE_IN_PROTECTIVE_ENVELOPE"));
}

TEST(PresetVsAgent, RestrictedZoneIsRejectedAndNeverEntered) {
    const PresetRun r = run_preset("restricted-zone", 40);
    EXPECT_FALSE(r.completed);
    EXPECT_FALSE(r.entered_restricted);
    EXPECT_EQ(r.verdicts.back(), "REJECT");
    EXPECT_TRUE(has(r.reasons.back(), "RESTRICTED_ZONE_INTERSECTION"));
}

TEST(PresetVsAgent, StalePerceptionIsOneIndeterminateStepThenMoves) {
    const PresetRun r = run_preset("stale-perception", 100);
    EXPECT_TRUE(r.completed);
    ASSERT_GT(r.verdicts.size(), 7u);
    EXPECT_EQ(r.verdicts[6], "INDETERMINATE");
    EXPECT_TRUE(has(r.reasons[6], "OBSERVATION_STALE"));
    EXPECT_EQ(std::count(r.verdicts.begin(), r.verdicts.end(), "INDETERMINATE"), 1);
    EXPECT_EQ(r.verdicts[7], "PERMIT");
}

TEST(PresetVsAgent, EmergencyStopLatchesAndStaysStopped) {
    const PresetRun r = run_preset("emergency-stop", 40);
    EXPECT_FALSE(r.completed);
    EXPECT_EQ(r.verdicts[5], "PERMIT");
    EXPECT_EQ(r.verdicts[6], "STOP_REQUESTED");
    EXPECT_TRUE(has(r.reasons.back(), "EMERGENCY_LATCHED"));
}

TEST(PresetVsAgent, SiteWideStopKeyStopsTheRobotUntilAnOperatorClears) {
    // One robot, keys x and z through the session (the agent is an operator caller).
    const DrivePreset* p = find_preset("clear-corridor");
    ASSERT_NE(p, nullptr);
    LocalAgent agent(true);
    DriveSession s(*p);
    (void)s.ping(agent);
    std::vector<std::string> verdicts;
    std::vector<bool> site_active;
    for (int i = 0; i < 100 && !s.reached_destination(); ++i) {
        if (i == 5) s.apply(KeyCommand::SITE_STOP, agent);
        if (i == 12) s.apply(KeyCommand::SITE_CLEAR, agent);
        const StepResult st = s.step(agent);
        verdicts.push_back(st.reply.verdict);
        site_active.push_back(has(st.reply.reasons, "SITE_STOP_ACTIVE"));
        if (i >= 5 && i < 12) EXPECT_FALSE(st.moved) << "step " << i;
    }
    EXPECT_TRUE(s.reached_destination()) << "the robot resumes after the clear";
    ASSERT_GT(verdicts.size(), 13u);
    EXPECT_EQ(verdicts[4], "PERMIT");
    EXPECT_EQ(verdicts[5], "STOP_REQUESTED");
    EXPECT_TRUE(site_active[5]);
    EXPECT_TRUE(site_active[11]);
    EXPECT_EQ(verdicts[12], "PERMIT");
    EXPECT_FALSE(site_active[12]);
    EXPECT_EQ(s.site_stop(), 0);
}

TEST(PresetVsAgent, LocalizationFaultIsRejected) {
    const PresetRun r = run_preset("localization-fault", 40);
    EXPECT_FALSE(r.completed);
    EXPECT_EQ(r.verdicts[6], "REJECT");
    EXPECT_TRUE(has(r.reasons[6], "LOCALIZATION_INVALID"));
}
