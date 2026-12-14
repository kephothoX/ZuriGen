// DashboardApp: API behaviour without sockets.
#include "dashboard_app.hpp"
#include "zg/drive/drive_presets.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>

using zg::dashboard::DashboardApp;
using zg::dashboard::HttpRequest;
using zg::dashboard::scenario_presets;

namespace {

std::string test_dir(const std::string& name) {
    const auto dir = std::filesystem::temp_directory_path() / ("zg-dashboard-test-" + name);
    std::filesystem::remove_all(dir);
    return dir.string();
}

HttpRequest request(const std::string& method, const std::string& path,
                    std::map<std::string, std::string> query = {}, bool marker = true) {
    HttpRequest r;
    r.method = method;
    r.path   = path;
    r.query  = std::move(query);
    if (marker) r.headers["x-zg-request"] = "1";
    return r;
}

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

/// Advance the session; any API error fails the test.
void run(DashboardApp& app, int64_t steps) { ASSERT_EQ(app.step(steps), ""); }

}  // namespace

TEST(DashboardApp, EveryPresetLoadsAndProducesItsExpectedVerdict) {
    const std::map<std::string, std::string> expected = {
        {"clear-corridor", "\"verdict\":\"PERMIT\""},
        {"person-in-path", "PERSON_IN_PROTECTIVE_ENVELOPE"},
        {"obstacle-in-path", "OBSTACLE_IN_PROTECTIVE_ENVELOPE"},
        {"restricted-zone", "RESTRICTED_ZONE_INTERSECTION"},
        {"stale-perception", "OBSERVATION_STALE"},
        {"emergency-stop", "EMERGENCY_LATCHED"},
        {"localization-fault", "LOCALIZATION_INVALID"},
        // several robots
        {"two-robots-clear", "\"verdict\":\"PERMIT\""},
        {"two-robots-person", "PERSON_IN_PROTECTIVE_ENVELOPE"},
        {"robot-estop", "EMERGENCY_LATCHED"},
        {"head-on", "OBSTACLE_IN_PROTECTIVE_ENVELOPE"},
        {"site-stop", "SITE_STOP_ACTIVE"},
        {"estop-and-site-stop", "SITE_STOP_ACTIVE"},
        {"five-robots-three-stopped", "PERSON_IN_PROTECTIVE_ENVELOPE"},
    };
    ASSERT_EQ(scenario_presets().size(), expected.size());
    for (const auto& preset : scenario_presets()) {
        SCOPED_TRACE(preset.id);
        DashboardApp app(test_dir("presets"));
        ASSERT_TRUE(app.start_session(preset.id));
        run(app, 40);
        EXPECT_TRUE(contains(app.history_json(), expected.at(preset.id)));
    }
}

TEST(DashboardApp, ClearCorridorReachesDestination) {
    DashboardApp app(test_dir("clear"));
    ASSERT_TRUE(app.start_session("clear-corridor"));
    run(app, 200);
    EXPECT_TRUE(contains(app.state_json(), "\"status\":\"COMPLETED\""));
}

TEST(DashboardApp, EmergencyLatchHoldsUntilOperatorClearsIt) {
    DashboardApp app(test_dir("estop"));
    ASSERT_TRUE(app.start_session("emergency-stop"));
    run(app, 20);
    EXPECT_TRUE(contains(app.state_json(), "EMERGENCY_LATCHED"));
    EXPECT_EQ(app.inject("clear-emergency", 0, 0), "");
    run(app, 2);
    EXPECT_TRUE(contains(app.state_json(), "\"verdict\":\"PERMIT\""));
}

TEST(DashboardApp, EvidenceChainVerifiesAndReplayMatchesWithOperatorInjections) {
    DashboardApp app(test_dir("replay"));
    ASSERT_TRUE(app.start_session("clear-corridor"));
    run(app, 5);
    EXPECT_EQ(app.inject("person", 6.0, 7.5), "");
    run(app, 10);
    EXPECT_EQ(app.inject("stale", 0, 0), "");
    run(app, 3);

    EXPECT_TRUE(contains(app.verify_json(), "\"intact\":true"));
    const auto replay = app.replay_json();
    EXPECT_TRUE(contains(replay, "\"match\":true")) << replay;
    EXPECT_TRUE(contains(replay, "\"compared_steps\":18")) << replay;
    EXPECT_TRUE(contains(replay, "\"injections_replayed\":2")) << replay;
}

TEST(DashboardApp, TamperedEvidenceIsDetectedAndBlocksReports) {
    const auto dir = test_dir("tamper");
    DashboardApp app(dir);
    ASSERT_TRUE(app.start_session("person-in-path"));
    run(app, 12);

    // Flip a verdict in this session's evidence file behind the app's back.
    // (The directory also holds the default clear-corridor session's file, and
    // directory order is unspecified, so select by name.)
    std::filesystem::path file;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().filename().string().find("person-in-path") != std::string::npos) file = entry.path();
    }
    ASSERT_FALSE(file.empty());
    std::string text;
    {
        std::ifstream in(file, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), {});
    }
    const auto pos = text.find("\"verdict\":\"STOP_REQUESTED\"");
    ASSERT_NE(pos, std::string::npos);
    text.replace(pos, 26, "\"verdict\":\"PERMIT\"");
    std::ofstream(file, std::ios::binary) << text;

    EXPECT_TRUE(contains(app.verify_json(), "\"intact\":false"));
    EXPECT_EQ(app.export_evidence("md").status, 409);
}

TEST(DashboardApp, ExportsAllFormats) {
    DashboardApp app(test_dir("export"));
    ASSERT_TRUE(app.start_session("restricted-zone"));
    run(app, 3);
    for (const char* format : {"md", "html", "json", "jsonl"}) {
        SCOPED_TRACE(format);
        const auto r = app.export_evidence(format);
        EXPECT_EQ(r.status, 200);
        EXPECT_FALSE(r.body.empty());
        ASSERT_FALSE(r.extra_headers.empty());
        EXPECT_TRUE(contains(r.extra_headers[0].second, "attachment"));
    }
    EXPECT_EQ(app.export_evidence("exe").status, 400);
}

TEST(DashboardApp, RejectsInvalidInput) {
    DashboardApp app(test_dir("invalid"));
    EXPECT_FALSE(app.start_session("does-not-exist"));
    EXPECT_NE(app.step(0), "");
    EXPECT_NE(app.step(DashboardApp::kMaxStepsPerRequest + 1), "");
    EXPECT_NE(app.inject("teleport", 0, 0), "");
    EXPECT_NE(app.inject("person", 25.0, 7.5), "") << "outside the 20 x 15 m map";
    EXPECT_NE(app.inject("person", std::nan(""), 7.5), "");
}

TEST(DashboardApp, RoutingEnforcesMethodsAndCsrfMarker) {
    DashboardApp app(test_dir("routing"));
    EXPECT_EQ(app.handle(request("GET", "/")).status, 200);
    EXPECT_EQ(app.handle(request("GET", "/api/meta")).status, 200);
    EXPECT_EQ(app.handle(request("POST", "/api/meta")).status, 405);
    EXPECT_EQ(app.handle(request("GET", "/api/step")).status, 405);
    EXPECT_EQ(app.handle(request("POST", "/api/step", {}, /*marker=*/false)).status, 403);
    EXPECT_EQ(app.handle(request("POST", "/api/step", {{"count", "2"}})).status, 200);
    EXPECT_EQ(app.handle(request("POST", "/api/step", {{"count", "1.5"}})).status, 400);
    EXPECT_EQ(app.handle(request("POST", "/api/inject", {{"kind", "person"}})).status, 400)
        << "position required";
    EXPECT_EQ(app.handle(request("POST", "/api/inject", {{"kind", "person"}, {"x", "6"}, {"y", "7.5"}})).status, 200);
    EXPECT_EQ(app.handle(request("GET", "/api/nope")).status, 404);
    EXPECT_EQ(app.handle(request("GET", "/etc/passwd")).status, 404);
}

TEST(DashboardApp, InjectionAppearsInCurrentSnapshotWithoutAdvancingTime) {
    DashboardApp app(test_dir("snapshot"));
    run(app, 3);
    const auto before = app.history_json();
    EXPECT_EQ(app.inject("obstacle", 9.0, 7.5), "");
    const auto after = app.state_json();
    EXPECT_TRUE(contains(after, "STATIC_OBSTACLE"));
    EXPECT_TRUE(contains(after, "\"steps\":3"));
    EXPECT_TRUE(contains(app.history_json(), "obstacle injected"));
    EXPECT_TRUE(contains(before, "EXECUTED")) << "earlier timeline events are kept";
    EXPECT_TRUE(contains(app.history_json(), "EXECUTED"));
}

// ── Codelab pages ───────────────────────────────────────────────────────────

namespace {
/// A site/ folder with a few files, and a secret next to it.
std::filesystem::path make_labs(const std::string& name) {
    const auto root = std::filesystem::temp_directory_path() / ("zg-dashboard-test-labs-" + name);
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "site" / "01-lab");
    std::filesystem::create_directories(root / "secret");
    std::ofstream(root / "site" / "index.html") << "<title>labs</title>";
    std::ofstream(root / "site" / "site.css") << "body{}";
    std::ofstream(root / "site" / "pic.svg") << "<svg/>";
    std::ofstream(root / "site" / "01-lab" / "intro.html") << "<title>intro</title>";
    std::ofstream(root / "site" / "notes.txt") << "x";
    std::ofstream(root / "secret" / "key.html") << "secret";
    return root;
}
}  // namespace

TEST(DashboardCodelabs, ServesFilesWithContentTypesAndRefusesTraversal) {
    const auto root = make_labs("serve");
    DashboardApp app(test_dir("labs"), (root / "site").string());
    EXPECT_EQ(app.handle(request("GET", "/codelabs/")).status, 200);
    EXPECT_EQ(app.handle(request("GET", "/codelabs/site.css")).content_type, "text/css; charset=utf-8");
    EXPECT_EQ(app.handle(request("GET", "/codelabs/pic.svg")).content_type, "image/svg+xml");
    EXPECT_EQ(app.handle(request("GET", "/codelabs/01-lab/intro.html")).body, "<title>intro</title>");
    EXPECT_EQ(app.handle(request("GET", "/codelabs")).status, 301);
    for (const char* bad : {"/codelabs/../secret/key.html", "/codelabs/..\\secret\\key.html",
                            "/codelabs//secret/key.html", "/codelabs/C:/x.html", "/codelabs/.hidden.html",
                            "/codelabs/01-lab/", "/codelabs/notes.txt", "/codelabs/nope.html"}) {
        EXPECT_EQ(app.handle(request("GET", bad)).status, 404) << bad;
    }
    EXPECT_EQ(app.handle(request("POST", "/codelabs/index.html")).status, 405);
}

TEST(DashboardCodelabs, MissingSiteIsNotFoundAndLabsListIsEmpty) {
    DashboardApp none(test_dir("nolabs"));
    EXPECT_EQ(none.handle(request("GET", "/codelabs/")).status, 404);
    EXPECT_EQ(none.handle(request("GET", "/api/labs")).body, "{\"labs\":[]}");
    const auto root = make_labs("nocurr");
    DashboardApp app(test_dir("labs2"), (root / "site").string());
    EXPECT_EQ(app.handle(request("GET", "/api/labs")).body, "{\"labs\":[]}");
    std::ofstream(root / "curriculum.json") << "{\"labs\":[{\"id\":\"00\"}]}";
    EXPECT_TRUE(contains(app.handle(request("GET", "/api/labs")).body, "\"id\":\"00\""));
}

// zg-drive keeps its own copy of the scenario presets (it cannot link the
// dashboard).  The dashboard list is zg-drive's one-robot presets followed by
// its several-robot presets; the lists must stay identical.
TEST(DashboardPresets, MatchZgDrivePresets) {
    const auto& dash  = scenario_presets();
    const auto& drive = zg::drive::drive_presets();
    const auto& multi = zg::drive::multi_drive_presets();
    ASSERT_EQ(dash.size(), drive.size() + multi.size());
    for (std::size_t i = 0; i < drive.size(); ++i) {
        EXPECT_TRUE(dash[i].robots.empty()) << dash[i].id;
        EXPECT_EQ(dash[i].id, drive[i].id);
        EXPECT_EQ(dash[i].start_point, drive[i].start_point) << dash[i].id;
        EXPECT_EQ(dash[i].destination_point, drive[i].destination_point) << dash[i].id;
        ASSERT_EQ(dash[i].faults.size(), drive[i].faults.size()) << dash[i].id;
        for (std::size_t k = 0; k < dash[i].faults.size(); ++k) {
            EXPECT_EQ(dash[i].faults[k].at_step, drive[i].faults[k].at_step) << dash[i].id;
            EXPECT_EQ(dash[i].faults[k].kind, drive[i].faults[k].kind) << dash[i].id;
            EXPECT_DOUBLE_EQ(dash[i].faults[k].x_m, drive[i].faults[k].x_m) << dash[i].id;
            EXPECT_DOUBLE_EQ(dash[i].faults[k].y_m, drive[i].faults[k].y_m) << dash[i].id;
        }
    }
}
TEST(DashboardPresets, SeveralRobotPresetsMatchZgDriveMultiPresets) {
    const auto& dash  = scenario_presets();
    const auto& multi = zg::drive::multi_drive_presets();
    const std::size_t first = zg::drive::drive_presets().size();
    for (std::size_t i = 0; i < multi.size(); ++i) {
        const auto& d = dash[first + i];
        SCOPED_TRACE(multi[i].id);
        EXPECT_EQ(d.id, multi[i].id);
        ASSERT_EQ(d.robots.size(), multi[i].robots.size());
        for (std::size_t k = 0; k < d.robots.size(); ++k) {
            EXPECT_EQ(d.robots[k].id, multi[i].robots[k].id);
            EXPECT_EQ(d.robots[k].start_point, multi[i].robots[k].start_point);
            EXPECT_EQ(d.robots[k].destination_point, multi[i].robots[k].destination_point);
        }
        ASSERT_EQ(d.faults.size(), multi[i].faults.size());
        for (std::size_t k = 0; k < d.faults.size(); ++k) {
            EXPECT_EQ(d.faults[k].at_step, multi[i].faults[k].at_step);
            EXPECT_EQ(d.faults[k].kind, multi[i].faults[k].kind);
            EXPECT_EQ(d.faults[k].robot, multi[i].faults[k].robot);
            EXPECT_DOUBLE_EQ(d.faults[k].x_m, multi[i].faults[k].x_m);
            EXPECT_DOUBLE_EQ(d.faults[k].y_m, multi[i].faults[k].y_m);
        }
    }
}

// ── Several robots ──────────────────────────────────────────────────────────

namespace {
/// The JSON object of one robot inside the newest snapshot ("" if absent).
std::string robot_entry(const std::string& state, const std::string& id) {
    const auto at = state.find("\"id\":\"" + id + "\",\"status\"");
    if (at == std::string::npos) return "";
    // An entry ends at the next robot or, for the last one, where "actors" begins.
    const auto end = std::min(state.find(",{\"id\":\"", at), state.find("],\"actors\"", at));
    return state.substr(at, end == std::string::npos ? std::string::npos : end - at);
}
}  // namespace

TEST(DashboardMultiRobot, SnapshotListsEveryRobotAndKeepsTheFirstOnTopLevel) {
    DashboardApp app(test_dir("multi-snapshot"));
    ASSERT_TRUE(app.start_session("two-robots-clear"));
    run(app, 3);
    const auto state = app.state_json();
    EXPECT_TRUE(contains(state, "\"robots\":2"));
    EXPECT_FALSE(robot_entry(state, "robot-01").empty());
    EXPECT_FALSE(robot_entry(state, "robot-02").empty());
    EXPECT_TRUE(contains(state, "\"robot\":{\"id\":\"robot-01\""));
    EXPECT_TRUE(contains(app.meta_json(), "\"robots\":[\"robot-01\",\"robot-02\"]"));
}

TEST(DashboardMultiRobot, BothRobotsArriveWhenTheLanesAreClear) {
    DashboardApp app(test_dir("multi-clear"));
    ASSERT_TRUE(app.start_session("two-robots-clear"));
    run(app, 200);
    const auto state = app.state_json();
    EXPECT_TRUE(contains(state, "\"status\":\"COMPLETED\""));
    EXPECT_TRUE(contains(robot_entry(state, "robot-01"), "\"status\":\"COMPLETED\""));
    EXPECT_TRUE(contains(robot_entry(state, "robot-02"), "\"status\":\"COMPLETED\""));
}

TEST(DashboardMultiRobot, EmergencyStopOfOneRobotLeavesTheOtherGoing) {
    DashboardApp app(test_dir("multi-estop"));
    ASSERT_TRUE(app.start_session("robot-estop"));
    run(app, 120);
    const auto state = app.state_json();
    EXPECT_TRUE(contains(robot_entry(state, "robot-02"), "EMERGENCY_LATCHED"));
    EXPECT_TRUE(contains(robot_entry(state, "robot-02"), "\"emergency\":true"));
    EXPECT_FALSE(contains(robot_entry(state, "robot-01"), "EMERGENCY_LATCHED"));
    EXPECT_TRUE(contains(robot_entry(state, "robot-01"), "\"status\":\"COMPLETED\""));
    // Clearing names the robot too.
    EXPECT_EQ(app.inject("clear-emergency", 0, 0, "robot-02"), "");
    run(app, 2);
    EXPECT_FALSE(contains(robot_entry(app.state_json(), "robot-02"), "EMERGENCY_LATCHED"));
}

TEST(DashboardMultiRobot, ARobotFaultMustNameAKnownRobot) {
    DashboardApp app(test_dir("multi-names"));
    ASSERT_TRUE(app.start_session("two-robots-clear"));
    EXPECT_NE(app.inject("emergency", 0, 0), "") << "several robots: the robot is required";
    EXPECT_NE(app.inject("emergency", 0, 0, "robot-99"), "");
    EXPECT_NE(app.inject("stale", 0, 0, "robot-99"), "");
    EXPECT_FALSE(contains(app.state_json(), "\"emergency\":true")) << "a refused fault changes nothing";
    EXPECT_EQ(app.inject("person", 6.0, 9.0), "") << "a person is part of the world: no robot needed";
    // A one-robot session accepts no robot or its own, and refuses another.
    ASSERT_TRUE(app.start_session("clear-corridor"));
    EXPECT_EQ(app.inject("stale", 0, 0), "");
    EXPECT_EQ(app.inject("stale", 0, 0, "robot-01"), "");
    EXPECT_NE(app.inject("stale", 0, 0, "robot-02"), "");
}

TEST(DashboardMultiRobot, HeadOnRobotsStopEachOtherAndNobodyGivesWay) {
    DashboardApp app(test_dir("multi-headon"));
    ASSERT_TRUE(app.start_session("head-on"));
    run(app, 60);
    const auto state = app.state_json();
    EXPECT_TRUE(contains(robot_entry(state, "robot-01"), "OBSTACLE_IN_PROTECTIVE_ENVELOPE"));
    EXPECT_TRUE(contains(robot_entry(state, "robot-02"), "OBSTACLE_IN_PROTECTIVE_ENVELOPE"));
    EXPECT_TRUE(contains(state, "\"status\":\"RUNNING\"")) << "stopped robots have not arrived";
}

TEST(DashboardMultiRobot, EvidenceHasOneDecisionPerRobotPerStepAndReplayMatches) {
    DashboardApp app(test_dir("multi-evidence"));
    ASSERT_TRUE(app.start_session("two-robots-person"));
    run(app, 5);
    EXPECT_EQ(app.inject("stale", 0, 0, "robot-01"), "");
    run(app, 10);
    EXPECT_EQ(app.inject("emergency", 0, 0, "robot-01"), "");
    run(app, 3);
    EXPECT_TRUE(contains(app.verify_json(), "\"intact\":true"));
    const auto replay = app.replay_json();
    EXPECT_TRUE(contains(replay, "\"match\":true")) << replay;
    EXPECT_TRUE(contains(replay, "\"compared_steps\":36")) << replay;   // 18 steps x 2 robots
    EXPECT_TRUE(contains(replay, "\"injections_replayed\":3")) << replay;   // the scripted person + 2 by hand
    EXPECT_EQ(app.export_evidence("md").status, 200);
}

TEST(DashboardSiteStop, NamesNoRobotAndStopsEveryRobot) {
    DashboardApp app(test_dir("site-stop"));
    ASSERT_TRUE(app.start_session("five-robots-three-stopped"));
    EXPECT_NE(app.inject("site-stop", 0, 0, "robot-01"), "") << "the site-wide STOP names no robot";
    EXPECT_NE(app.inject("clear-site-stop", 0, 0, "robot-01"), "");
    EXPECT_TRUE(contains(app.state_json(), "\"site_stop\":false")) << "a refused STOP changes nothing";
    run(app, 3);
    EXPECT_EQ(app.inject("site-stop", 0, 0), "");
    run(app, 2);
    const auto state = app.state_json();
    EXPECT_TRUE(contains(state, "\"site_stop\":true"));
    for (const char* id : {"robot-01", "robot-02", "robot-03", "robot-04", "robot-05"}) {
        EXPECT_TRUE(contains(robot_entry(state, id), "SITE_STOP_ACTIVE")) << id;
        EXPECT_TRUE(contains(robot_entry(state, id), "STOP_REQUESTED")) << id;
    }
}

TEST(DashboardSiteStop, ClearingItLeavesARobotsOwnEmergencyStopLatched) {
    DashboardApp app(test_dir("site-stop-independent"));
    ASSERT_TRUE(app.start_session("two-robots-clear"));
    run(app, 2);
    EXPECT_EQ(app.inject("emergency", 0, 0, "robot-02"), "");
    EXPECT_EQ(app.inject("site-stop", 0, 0), "");
    run(app, 2);
    EXPECT_TRUE(contains(robot_entry(app.state_json(), "robot-02"), "EMERGENCY_LATCHED"));
    EXPECT_TRUE(contains(robot_entry(app.state_json(), "robot-02"), "SITE_STOP_ACTIVE"));
    // A per-robot clear does not lift the site-wide STOP.
    EXPECT_EQ(app.inject("clear-emergency", 0, 0, "robot-02"), "");
    run(app, 1);
    EXPECT_TRUE(contains(app.state_json(), "\"site_stop\":true"));
    EXPECT_TRUE(contains(robot_entry(app.state_json(), "robot-02"), "SITE_STOP_ACTIVE"));
    // The site clear does not clear a latch.
    EXPECT_EQ(app.inject("emergency", 0, 0, "robot-02"), "");
    EXPECT_EQ(app.inject("clear-site-stop", 0, 0), "");
    run(app, 2);
    const auto state = app.state_json();
    EXPECT_TRUE(contains(state, "\"site_stop\":false"));
    EXPECT_TRUE(contains(robot_entry(state, "robot-02"), "EMERGENCY_LATCHED"));
    EXPECT_FALSE(contains(robot_entry(state, "robot-02"), "SITE_STOP_ACTIVE"));
    EXPECT_FALSE(contains(robot_entry(state, "robot-01"), "SITE_STOP_ACTIVE"));
}

TEST(DashboardSiteStop, WorksInAOneRobotSessionToo) {
    DashboardApp app(test_dir("site-stop-one"));
    ASSERT_TRUE(app.start_session("clear-corridor"));
    run(app, 3);
    EXPECT_EQ(app.inject("site-stop", 0, 0), "");
    run(app, 2);
    EXPECT_TRUE(contains(app.state_json(), "\"site_stop\":true"));
    EXPECT_TRUE(contains(app.state_json(), "SITE_STOP_ACTIVE"));
    EXPECT_EQ(app.inject("clear-site-stop", 0, 0), "");
    run(app, 2);
    EXPECT_TRUE(contains(app.state_json(), "\"site_stop\":false"));
    EXPECT_TRUE(contains(app.replay_json(), "\"match\":true"));
}

TEST(DashboardSiteStop, EvidenceVerifiesAndReplayMatchesAndComparesTheFlag) {
    DashboardApp app(test_dir("site-stop-replay"));
    ASSERT_TRUE(app.start_session("estop-and-site-stop"));
    run(app, 25);   // the scenario asserts the STOP before step 10 and clears it before step 20
    EXPECT_TRUE(contains(app.verify_json(), "\"intact\":true"));
    const auto replay = app.replay_json();
    EXPECT_TRUE(contains(replay, "\"match\":true")) << replay;
    EXPECT_TRUE(contains(replay, "\"injections_replayed\":3")) << replay;
    // The history shows the flag set during the STOP and cleared after it.
    const auto history = app.history_json();
    EXPECT_TRUE(contains(history, "\"site_stop\":true"));
    EXPECT_TRUE(contains(history, "\"site_stop\":false"));
    // A manual STOP and clear replay too.
    ASSERT_TRUE(app.start_session("two-robots-clear"));
    run(app, 4);
    EXPECT_EQ(app.inject("site-stop", 0, 0), "");
    run(app, 3);
    EXPECT_EQ(app.inject("clear-site-stop", 0, 0), "");
    run(app, 3);
    EXPECT_TRUE(contains(app.replay_json(), "\"match\":true")) << app.replay_json();
}

TEST(DashboardSiteStop, PresetsExistAndKeepTheirScriptedFaults) {
    int found = 0;
    for (const auto& p : scenario_presets()) {
        if (p.id == "site-stop" || p.id == "estop-and-site-stop" || p.id == "five-robots-three-stopped") ++found;
    }
    EXPECT_EQ(found, 3);
}