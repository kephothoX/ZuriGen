#include "zg/drive/drive_loop.hpp"

#include "zg/drive/multi_drive.hpp"
#include "zg/drive/render.hpp"
#include "zg/transport/robot_supervisor.hpp"

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace zg::drive {

const char* to_string(DriveOutcome o) {
    switch (o) {
        case DriveOutcome::COMPLETED: return "COMPLETED";
        case DriveOutcome::STOPPED:   return "STOPPED";
        case DriveOutcome::MAX_STEPS: return "MAX_STEPS";
        case DriveOutcome::QUIT:      return "QUIT";
    }
    return "STOPPED";
}

namespace {

bool parse_int(const std::string& s, int64_t min_value, int64_t& out) {
    if (s.empty() || s.size() > 12) return false;
    char* end = nullptr;
    errno = 0;
    const long long v = std::strtoll(s.c_str(), &end, 10);
    if (errno != 0 || end != s.c_str() + s.size() || v < min_value) return false;
    out = v;
    return true;
}

std::string reasons_text(const std::vector<std::string>& v) {
    if (v.empty()) return "-";
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) out += ",";
        out += v[i];
    }
    return out;
}

std::string fmt(const char* f, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}

}  // namespace

bool parse_key_script(const std::string& text, std::vector<ScriptedKey>& out, std::string& error) {
    out.clear();
    std::size_t pos = 0;
    int64_t previous = 0;
    while (pos <= text.size()) {
        std::size_t comma = text.find(',', pos);
        if (comma == std::string::npos) comma = text.size();
        const std::string item = text.substr(pos, comma - pos);
        const auto colon = item.find(':');
        if (colon == std::string::npos) {
            error = "bad --keys item '" + item + "': expected <step>:<key>";
            return false;
        }
        int64_t step = 0;
        if (!parse_int(item.substr(0, colon), 0, step)) {
            error = "bad step in --keys item '" + item + "'";
            return false;
        }
        std::string key = item.substr(colon + 1);
        std::string robot;
        if (const auto at = key.find('@'); at != std::string::npos) {
            robot = key.substr(at + 1);
            key.resize(at);
            if (!zg::transport::is_valid_robot_id(robot)) {
                error = "bad robot in --keys item '" + item + "'";
                return false;
            }
        }
        if (key.size() != 1 || parse_key(key[0]) == KeyCommand::NONE) {
            error = "bad key in --keys item '" + item + "': use p o s e c x z q";
            return false;
        }
        const KeyCommand cmd = parse_key(key[0]);
        if (!robot.empty() && (cmd == KeyCommand::SITE_STOP || cmd == KeyCommand::SITE_CLEAR)) {
            error = "bad --keys item '" + item + "': x and z are site-wide and name no robot";
            return false;
        }
        if (step < previous) {
            error = "--keys steps must not go backwards (at '" + item + "')";
            return false;
        }
        previous = step;
        out.push_back({step, key[0], robot});
        if (comma == text.size()) break;
        pos = comma + 1;
    }
    return true;
}

bool parse_options(const std::vector<std::string>& args, DriveOptions& o, std::string& error) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto value = [&](std::string& v) {
            if (i + 1 >= args.size()) {
                error = "missing value after " + a;
                return false;
            }
            v = args[++i];
            return true;
        };
        std::string v;
        if (a == "--help" || a == "-h")  o.help = true;
        else if (a == "--list")          o.list = true;
        else if (a == "--plain")         o.plain = true;
        else if (a == "--fast")          o.fast = true;
        else if (a == "--scenario") {
            if (!value(o.scenario)) return false;
        } else if (a == "--robot") {
            if (!value(o.robot)) return false;
            if (!zg::transport::is_valid_robot_id(o.robot)) { error = "bad --robot value '" + o.robot + "'"; return false; }
        } else if (a == "--keys") {
            if (!value(v) || !parse_key_script(v, o.keys, error)) return false;
        } else if (a == "--steps") {
            if (!value(v)) return false;
            if (!parse_int(v, 0, o.steps)) { error = "bad --steps value '" + v + "'"; return false; }
        } else if (a == "--frames") {
            if (!value(v)) return false;
            if (!parse_int(v, 1, o.frames)) { error = "bad --frames value '" + v + "'"; return false; }
        } else if (a == "--operator-gid") {
            if (!value(v)) return false;
            if (!parse_int(v, 0, o.operator_gid)) { error = "bad --operator-gid value '" + v + "'"; return false; }
        } else {
            error = "unknown option '" + a + "'";
            return false;
        }
    }
    return true;
}

int run_drive(const DriveOptions& opt, AgentLink& link, KeySource& keys, Output& out, Clock& clock) {
    if (const MultiDrivePreset* multi = find_multi_preset(opt.scenario)) {
        return run_multi_drive(opt, *multi, link, keys, out, clock);
    }
    const DrivePreset* preset = find_preset(opt.scenario);
    if (preset == nullptr) {
        out.write("unknown scenario '" + opt.scenario + "' (see --list)\n");
        return 3;
    }
    DriveSession session(*preset);

    out.write("zg-drive: scenario " + preset->id + " (SIMULATION ONLY)\n");
    const AgentReply pong = session.ping(link);
    if (!pong.ok) {
        out.write("warning: no answer to HEALTH_PING (errno " + std::to_string(pong.error) + ")\n");
    } else if (session.agent_latched() == 1) {
        out.write("agent is latched: press c (needs the operator group) to clear it\n");
    } else {
        out.write("agent answered HEALTH_PING: latch clear\n");
    }

    std::size_t next_key = 0;
    DriveOutcome outcome = DriveOutcome::MAX_STEPS;
    bool finished = false;
    const FrameInfo frame_info;
    std::string previous_event;

    auto emit_event = [&](int64_t step) {
        if (session.last_event() != previous_event && !session.last_event().empty()) {
            previous_event = session.last_event();
            if (opt.plain) out.write(fmt("EVENT step=%lld %s\n", static_cast<long long>(step),
                                         previous_event.c_str()));
        }
    };

    while (!finished) {
        if (session.reached_destination()) { outcome = DriveOutcome::COMPLETED; break; }
        if (opt.steps > 0 && session.steps_done() >= opt.steps) { outcome = DriveOutcome::MAX_STEPS; break; }

        const int64_t step = session.steps_done();
        session.apply_scheduled_faults(link);
        while (next_key < opt.keys.size() && opt.keys[next_key].step <= step) {
            session.apply(parse_key(opt.keys[next_key].key), link);
            ++next_key;
        }
        const char live = keys.poll();
        if (live != 0) session.apply(parse_key(live), link);
        emit_event(step);
        if (session.quit_requested()) { outcome = DriveOutcome::QUIT; break; }

        const StepResult r = session.step(link);
        emit_event(step);

        if (opt.plain) {
            out.write(fmt("STEP %03lld pos=(%.1f,%.1f) zone=%s verdict=%s moved=%d reasons=%s seq=%lld\n",
                          static_cast<long long>(r.step), session.robot().x, session.robot().y,
                          session.zone_name().c_str(), session.last_verdict().c_str(),
                          r.moved ? 1 : 0, reasons_text(session.last_reasons()).c_str(),
                          static_cast<long long>(r.seq)));
            if ((session.steps_done() % opt.frames) == 0) out.write(render_frame(session, frame_info));
        } else {
            out.write("\x1b[H\x1b[J" + render_frame(session, frame_info));
        }

        if (session.failed_exchanges_in_a_row() >= kMaxFailedExchanges) {
            out.write("agent stopped answering: ending the run\n");
            outcome  = DriveOutcome::STOPPED;
            finished = true;
            break;
        }
        if (!opt.fast) clock.wait_next_step();
    }

    if (opt.plain) out.write(render_frame(session, frame_info));
    const std::string reason = session.last_reasons().empty() ? "-" : session.last_reasons().front();
    out.write(fmt("ZG-DRIVE RESULT: %s steps=%lld moved=%lld last_verdict=%s reason=%s site_stop=%d\n",
                  to_string(outcome), static_cast<long long>(session.steps_done()),
                  static_cast<long long>(session.moves()), session.last_verdict().c_str(),
                  reason.c_str(), session.site_stop() == 1 ? 1 : 0));
    return outcome == DriveOutcome::STOPPED ? 2 : 0;
}

int run_multi_drive(const DriveOptions& opt, const MultiDrivePreset& preset, AgentLink& link,
                    KeySource& keys, Output& out, Clock& clock) {
    MultiDriveSession session(preset);
    out.write("zg-drive: scenario " + preset.id + " with " + std::to_string(preset.robots.size()) +
              " robots (SIMULATION ONLY)\n");
    session.ping_all(link);

    std::size_t next_key = 0;
    DriveOutcome outcome = DriveOutcome::MAX_STEPS;
    const FrameInfo frame_info;
    std::string previous_event;
    auto emit_event = [&](int64_t step) {
        if (session.last_event() != previous_event && !session.last_event().empty()) {
            previous_event = session.last_event();
            if (opt.plain) out.write(fmt("EVENT step=%lld %s\n", static_cast<long long>(step),
                                         previous_event.c_str()));
        }
    };
    while (true) {
        if (session.all_reached()) { outcome = DriveOutcome::COMPLETED; break; }
        if (opt.steps > 0 && session.steps_done() >= opt.steps) { outcome = DriveOutcome::MAX_STEPS; break; }
        const int64_t step = session.steps_done();
        session.apply_scheduled_faults(link);
        while (next_key < opt.keys.size() && opt.keys[next_key].step <= step) {
            session.apply(parse_key(opt.keys[next_key].key), opt.keys[next_key].robot, link);
            ++next_key;
        }
        const char live = keys.poll();
        if (live != 0) session.apply(parse_key(live), opt.robot, link);
        emit_event(step);
        if (session.quit_requested()) { outcome = DriveOutcome::QUIT; break; }
        const std::vector<StepResult> results = session.step(link);
        emit_event(step);
        if (opt.plain) {
            for (const StepResult& r : results) {
                const DriveSession& d = *session.find(r.robot);
                out.write(fmt("STEP %03lld robot=%s pos=(%.1f,%.1f) zone=%s verdict=%s moved=%d reasons=%s seq=%lld\n",
                              static_cast<long long>(r.step), d.robot_id().c_str(), d.robot().x,
                              d.robot().y, d.zone_name().c_str(), d.last_verdict().c_str(),
                              r.moved ? 1 : 0, reasons_text(d.last_reasons()).c_str(),
                              static_cast<long long>(r.seq)));
            }
            if ((session.steps_done() % opt.frames) == 0) out.write(render_multi_frame(session, frame_info));
        } else {
            out.write("\x1b[H\x1b[J" + render_multi_frame(session, frame_info));
        }
        if (session.worst_failed_exchanges() >= kMaxFailedExchanges) {
            out.write("agent stopped answering: ending the run\n");
            outcome = DriveOutcome::STOPPED;
            break;
        }
        if (!opt.fast) clock.wait_next_step();
    }
    if (opt.plain) out.write(render_multi_frame(session, frame_info));
    for (std::size_t i = 0; i < session.robot_count(); ++i) {
        const DriveSession& d = session.robot(i);
        out.write(fmt("ZG-DRIVE ROBOT %s arrived=%d moved=%lld last_verdict=%s reason=%s\n",
                      d.robot_id().c_str(), d.reached_destination() ? 1 : 0,
                      static_cast<long long>(d.moves()), d.last_verdict().c_str(),
                      d.last_reasons().empty() ? "-" : d.last_reasons().front().c_str()));
    }
    const DriveSession& worst = session.worst_robot();
    out.write(fmt("ZG-DRIVE RESULT: %s steps=%lld moved=%lld robots=%zu arrived=%zu "
                  "last_verdict=%s reason=%s site_stop=%d\n",
                  to_string(outcome), static_cast<long long>(session.steps_done()),
                  static_cast<long long>(session.moves()), session.robot_count(), session.arrived(),
                  worst.last_verdict().c_str(),
                  worst.last_reasons().empty() ? "-" : worst.last_reasons().front().c_str(),
                  session.site_stop() == 1 ? 1 : 0));
    return outcome == DriveOutcome::STOPPED ? 2 : 0;
}

}  // namespace zg::drive
