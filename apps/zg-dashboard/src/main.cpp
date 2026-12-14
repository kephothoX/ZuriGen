// ---------------------------------------------------------------------------
// zg-dashboard -- local web dashboard for the ZuriGen simulator.
//
//   zg-dashboard [--port 8765] [--evidence-dir DIR] [--codelabs-dir DIR]
//        Serve the UI at http://127.0.0.1:8765/ until Ctrl+C.  The codelab
//        pages (default <source>/codelabs/site) are served at /codelabs/.
//
//   zg-dashboard --self-test
//        Start on a free port, exercise the HTTP API over a real socket
//        (including the security checks), exit 0 only if all pass.
//
//   zg-dashboard --write-state FILE --scenario ID --steps N
//        Run a preset headless and write {meta, history} JSON (UI test fixture).
//
// SIMULATION ONLY -- NO PHYSICAL ROBOT CONTROL.
// ---------------------------------------------------------------------------
#include "dashboard_app.hpp"
#include "http.hpp"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <thread>

namespace {

using namespace zg::dashboard;

/// Whole-string integer parse for command-line values; nullopt on any junk.
std::optional<long long> parse_integer(const char* text) {
    char* end = nullptr;
    errno = 0;
    const long long value = std::strtoll(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0') return std::nullopt;
    return value;
}
std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }

/// The generated codelab site next to the sources this binary was built from.
std::string default_codelabs_dir() {
#ifdef ZG_SOURCE_DIR
    return (std::filesystem::path(ZG_SOURCE_DIR) / "codelabs" / "site").string();
#else
    return "";
#endif
}

std::string default_evidence_dir() {
    return (std::filesystem::temp_directory_path() / "zg-dashboard").string();
}

// ── --self-test ─────────────────────────────────────────────────────────────

int g_failures = 0;

void expect(bool ok, const std::string& what) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++g_failures;
}

int status_of(const std::string& response) {
    return response.size() > 12 ? std::atoi(response.c_str() + 9) : 0;   // "HTTP/1.1 200 ..."
}

int run_self_test() {
    const auto dir = std::filesystem::temp_directory_path() / "zg-dashboard-selftest";
    // A tiny codelab site (and its curriculum.json one level up) for the /codelabs checks.
    const auto labs_root = std::filesystem::temp_directory_path() / "zg-dashboard-selftest-codelabs";
    std::filesystem::remove_all(labs_root);
    std::filesystem::create_directories(labs_root / "site" / "01-lab");
    std::filesystem::create_directories(labs_root / "secret");
    const auto put = [](const std::filesystem::path& p, const std::string& text) {
        std::ofstream(p, std::ios::binary) << text;
    };
    put(labs_root / "site" / "index.html", "<!DOCTYPE html><title>labs</title>");
    put(labs_root / "site" / "site.css", "body{}");
    put(labs_root / "site" / "site.js", "\"use strict\";");
    put(labs_root / "site" / "01-lab" / "intro.html", "<!DOCTYPE html><title>intro</title>");
    put(labs_root / "site" / "notes.txt", "not served");
    put(labs_root / "secret" / "passwords.html", "secret");
    put(labs_root / "curriculum.json", "{\"labs\":[{\"id\":\"99\"}]}");
    DashboardApp app(dir.string(), (labs_root / "site").string());
    HttpServer server;
    std::string error;
    if (!server.listen(0, &error)) {
        std::printf("[FAIL] listen: %s\n", error.c_str());
        return 1;
    }
    const uint16_t port = server.port();
    std::atomic<bool> stop{false};
    std::thread serving([&] { server.serve([&](const HttpRequest& r) { return app.handle(r); }, stop); });

    const std::string host = "Host: 127.0.0.1:" + std::to_string(port) + "\r\n";
    auto get = [&](const std::string& target) {
        return http_roundtrip(port, "GET " + target + " HTTP/1.1\r\n" + host + "\r\n");
    };
    auto post = [&](const std::string& target, bool with_marker = true) {
        return http_roundtrip(port, "POST " + target + " HTTP/1.1\r\n" + host +
                                    (with_marker ? "X-ZG-Request: 1\r\n" : "") +
                                    "Content-Length: 0\r\n\r\n");
    };

    std::printf("zg-dashboard self-test on 127.0.0.1:%u\n", port);

    const auto index = get("/");
    expect(status_of(index) == 200 && index.find("NO PHYSICAL ROBOT CONTROL") != std::string::npos,
           "GET / serves the UI with the simulation banner");
    expect(index.find("Content-Security-Policy:") != std::string::npos, "security headers present");
    // Correct MIME types matter: with X-Content-Type-Options: nosniff a browser
    // refuses CSS/JS served under the wrong type (regression: unstyled page).
    expect(get("/style.css").find("Content-Type: text/css; charset=utf-8\r\n") != std::string::npos &&
           get("/app.js").find("Content-Type: text/javascript; charset=utf-8\r\n") != std::string::npos &&
           get("/view.js").find("Content-Type: text/javascript; charset=utf-8\r\n") != std::string::npos &&
           index.find("Content-Type: text/html; charset=utf-8\r\n") != std::string::npos,
           "UI assets served with correct MIME types");
    expect(get("/api/meta").find("\"presets\"") != std::string::npos, "GET /api/meta lists presets");

    expect(status_of(post("/api/session?scenario=person-in-path")) == 200, "POST /api/session loads a preset");
    const auto stepped = post("/api/step?count=20");
    expect(status_of(stepped) == 200 && stepped.find("STOP_REQUESTED") != std::string::npos,
           "20 steps of person-in-path end in STOP_REQUESTED");
    expect(status_of(post("/api/inject?kind=obstacle&x=10&y=7.5")) == 200, "operator can inject an obstacle");
    expect(status_of(post("/api/inject?kind=person&x=99&y=7.5")) == 400, "injection outside the map is refused");
    expect(status_of(post("/api/inject?kind=teleport")) == 400, "unknown fault kind is refused");
    expect(status_of(post("/api/step?count=0")) == 400 && status_of(post("/api/step?count=abc")) == 400,
           "invalid step counts are refused");
    expect(status_of(post("/api/session?scenario=nope")) == 400, "unknown scenario is refused");

    expect(get("/api/verify").find("\"intact\":true") != std::string::npos, "evidence chain verifies");
    expect(get("/api/replay").find("\"match\":true") != std::string::npos, "deterministic replay matches");

    // Several robots: an emergency stop names one robot and affects only that one.
    expect(status_of(post("/api/session?scenario=two-robots-clear")) == 200, "POST /api/session loads a several-robot preset");
    expect(status_of(post("/api/inject?kind=emergency")) == 400, "a several-robot session refuses an emergency stop without a robot");
    expect(status_of(post("/api/inject?kind=emergency&robot=robot-99")) == 400, "an emergency stop for an unknown robot is refused");
    expect(status_of(post("/api/inject?kind=emergency&robot=robot-02")) == 200, "an emergency stop names one robot");
    const auto several = post("/api/step?count=6");
    expect(status_of(several) == 200 && several.find("EMERGENCY_LATCHED") != std::string::npos &&
           several.find("\"id\":\"robot-01\"") != std::string::npos,
           "several-robot snapshot lists every robot and robot-02 is latched");
    expect(get("/api/verify").find("\"intact\":true") != std::string::npos &&
           get("/api/replay").find("\"match\":true") != std::string::npos,
           "several-robot evidence verifies and replays");

    // Site-wide STOP: names no robot, stops every robot, and its clear leaves a robot's own e-stop.
    expect(status_of(post("/api/session?scenario=robot-estop")) == 200, "POST /api/session loads robot-estop");
    expect(status_of(post("/api/inject?kind=site-stop&robot=robot-01")) == 400, "the site-wide STOP refuses a robot name");
    expect(status_of(post("/api/inject?kind=site-stop")) == 200, "the site-wide STOP names no robot");
    const auto site_on = post("/api/step?count=2");
    expect(status_of(site_on) == 200 && site_on.find("\"site_stop\":true") != std::string::npos &&
           site_on.find("SITE_STOP_ACTIVE") != std::string::npos,
           "the snapshot shows site_stop and SITE_STOP_ACTIVE");
    expect(status_of(post("/api/inject?kind=emergency&robot=robot-02")) == 200, "a robot e-stop works while the site-wide STOP is set");
    expect(status_of(post("/api/inject?kind=clear-site-stop")) == 200, "the operator clear of the site-wide STOP is accepted");
    const auto site_off = post("/api/step?count=2");
    expect(site_off.find("\"site_stop\":false") != std::string::npos && site_off.find("EMERGENCY_LATCHED") != std::string::npos,
           "after the site clear robot-02 stays latched");
    expect(get("/api/verify").find("\"intact\":true") != std::string::npos &&
           get("/api/replay").find("\"match\":true") != std::string::npos,
           "site-wide STOP evidence verifies and replays");
    const auto report = get("/api/export?format=md");
    expect(status_of(report) == 200 && report.find("Content-Disposition: attachment") != std::string::npos,
           "Markdown report export");
    expect(status_of(get("/api/export?format=exe")) == 400, "unknown export format is refused");

    // Security checks.
    expect(status_of(post("/api/step", /*with_marker=*/false)) == 403, "POST without X-ZG-Request is refused (CSRF)");
    expect(status_of(get("/api/step")) == 405, "GET on a mutating endpoint is refused");
    expect(status_of(http_roundtrip(port, "GET /api/state HTTP/1.1\r\nHost: evil.example\r\n\r\n")) == 403,
           "foreign Host header is refused (DNS rebinding)");
    expect(status_of(http_roundtrip(port, "NONSENSE\r\n\r\n")) == 400, "malformed request line is refused");
    expect(status_of(http_roundtrip(port, "GET / HTTP/1.1\r\n" + host + "X-Pad: " +
                                          std::string(20000, 'a') + "\r\n\r\n")) == 413,
           "oversized request is refused");
    expect(status_of(get("/../secret")) == 404, "unknown paths are 404 (no file system access)");

    // Codelab pages: read-only files from one directory.
    const auto labs_index = get("/codelabs/");
    expect(status_of(labs_index) == 200 &&
           labs_index.find("Content-Type: text/html; charset=utf-8\r\n") != std::string::npos &&
           labs_index.find("Content-Security-Policy: default-src 'self'; style-src 'self'; script-src 'self'\r\n") !=
               std::string::npos,
           "GET /codelabs/ serves the index with the same CSP");
    expect(get("/codelabs/site.css").find("Content-Type: text/css; charset=utf-8\r\n") != std::string::npos &&
           get("/codelabs/site.js").find("Content-Type: text/javascript; charset=utf-8\r\n") != std::string::npos &&
           status_of(get("/codelabs/01-lab/intro.html")) == 200,
           "codelab assets have the correct content types");
    expect(status_of(get("/codelabs")) == 301 && get("/codelabs").find("Location: /codelabs/\r\n") != std::string::npos,
           "/codelabs redirects to /codelabs/");
    expect(status_of(get("/codelabs/../secret/passwords.html")) == 404 &&
           status_of(get("/codelabs/%2e%2e/secret/passwords.html")) == 404 &&
           status_of(get("/codelabs/..%5csecret%5cpasswords.html")) == 404 &&
           status_of(get("/codelabs//etc/passwd")) == 404 &&
           status_of(get("/codelabs/C:/Windows/win.ini")) == 404,
           "codelab path traversal is refused");
    expect(status_of(get("/codelabs/notes.txt")) == 404 && status_of(get("/codelabs/01-lab/")) == 404 &&
           status_of(get("/codelabs/missing.html")) == 404,
           "unlisted types, directories and missing files are 404");
    expect(status_of(post("/codelabs/index.html")) == 405, "codelab pages are GET only");
    expect(get("/api/labs").find("\"id\":\"99\"") != std::string::npos, "GET /api/labs returns curriculum.json");

    // A browser "pre-connect" socket that never sends a full request must not
    // block other requests (regression: the page loaded without CSS/JS).
    std::thread idle([&] { (void)http_roundtrip(port, "GET / HTTP/1.1\r\n"); });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const auto t0 = std::chrono::steady_clock::now();
    const bool served = status_of(get("/style.css")) == 200;
    const auto waited = std::chrono::steady_clock::now() - t0;
    expect(served && waited < std::chrono::seconds(2), "requests are served while an idle connection is open");
    idle.join();

    stop = true;
    serving.join();
    std::printf("ZG-DASHBOARD SELF-TEST: %s (%d failure(s))\n", g_failures == 0 ? "PASS" : "FAIL", g_failures);
    return g_failures == 0 ? 0 : 1;
}

// ── --write-state ───────────────────────────────────────────────────────────

int write_state(const std::string& file, const std::string& scenario, int64_t steps) {
    DashboardApp app(default_evidence_dir());
    if (!app.start_session(scenario)) {
        std::fprintf(stderr, "unknown scenario %s\n", scenario.c_str());
        return 2;
    }
    if (const auto err = app.step(steps); !err.empty()) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 2;
    }
    std::ofstream out(file);
    out << "{\"meta\":" << app.meta_json() << ",\"state\":" << app.state_json()
        << ",\"history\":" << app.history_json() << "}\n";
    return out ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    int         port = 8765;
    std::string evidence_dir = default_evidence_dir();
    std::string codelabs_dir = default_codelabs_dir();
    std::string state_file, scenario = "clear-corridor";
    int64_t     steps = 10;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool has_value = i + 1 < argc;
        if (a == "--self-test") return run_self_test();
        if (a == "--port" && has_value) { const auto v = parse_integer(argv[++i]); port = v ? static_cast<int>(*v) : -1; }
        else if (a == "--evidence-dir" && has_value) evidence_dir = argv[++i];
        else if (a == "--codelabs-dir" && has_value) codelabs_dir = argv[++i];
        else if (a == "--write-state" && has_value) state_file = argv[++i];
        else if (a == "--scenario" && has_value) scenario = argv[++i];
        else if (a == "--steps" && has_value) { const auto v = parse_integer(argv[++i]); steps = v ? *v : -1; }
        else {
            std::fprintf(stderr, "usage: %s [--port N] [--evidence-dir DIR] [--codelabs-dir DIR] | --self-test | "
                                 "--write-state FILE --scenario ID --steps N\n", argv[0]);
            return 2;
        }
    }
    if (!state_file.empty()) return write_state(state_file, scenario, steps);
    if (port < 1 || port > 65535) {
        std::fprintf(stderr, "port must be 1..65535\n");
        return 2;
    }

    DashboardApp app(evidence_dir, codelabs_dir);
    HttpServer   server;
    std::string  error;
    if (!server.listen(static_cast<uint16_t>(port), &error)) {
        std::fprintf(stderr, "zg-dashboard: %s\n", error.c_str());
        return 1;
    }
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    std::printf("*** SIMULATION ONLY - NO PHYSICAL ROBOT CONTROL ***\n");
    std::printf("zg-dashboard: open http://127.0.0.1:%d/   (Ctrl+C to stop)\n", port);
    std::printf("evidence files: %s\n", evidence_dir.c_str());
    std::printf("codelab pages: %s\n", codelabs_dir.empty() ? "(none)" : codelabs_dir.c_str());
    std::fflush(stdout);
    server.serve([&](const HttpRequest& r) {
        auto response = app.handle(r);
        // One line per request: enough to diagnose a browser that shows a blank page.
        std::printf("%s %s -> %d\n", r.method.c_str(), r.path.c_str(), response.status);
        std::fflush(stdout);
        return response;
    }, g_stop);
    std::printf("zg-dashboard: stopped\n");
    return 0;
}
