#include "zg/drive/multi_drive.hpp"

#include <algorithm>

namespace zg::drive {

namespace {

DrivePreset single_robot_preset(const MultiDrivePreset& multi, const DriveRobot& robot) {
    DrivePreset p;
    p.id                = multi.id;
    p.summary           = multi.summary;
    p.start_point       = robot.start_point;
    p.destination_point = robot.destination_point;
    return p;   // faults are applied by MultiDriveSession, on its own step counter
}

int severity(const std::string& verdict) {
    if (verdict == "STOP_REQUESTED") return 4;
    if (verdict == "REJECT")         return 3;
    if (verdict == "NO_REPLY")       return 3;
    if (verdict == "INDETERMINATE")  return 2;
    return verdict == "PERMIT" ? 1 : 0;
}

}  // namespace

MultiDriveSession::MultiDriveSession(const MultiDrivePreset& preset) : preset_(preset) {
    sessions_.reserve(preset_.robots.size());
    for (const auto& r : preset_.robots) {
        sessions_.emplace_back(single_robot_preset(preset_, r), r.id);
    }
}

const DriveSession* MultiDriveSession::find(const std::string& id) const {
    for (const auto& s : sessions_) {
        if (s.robot_id() == id) return &s;
    }
    return nullptr;
}

DriveSession* MultiDriveSession::find_mut(const std::string& id) {
    return const_cast<DriveSession*>(static_cast<const MultiDriveSession*>(this)->find(id));
}

int64_t MultiDriveSession::moves() const {
    int64_t n = 0;
    for (const auto& s : sessions_) n += s.moves();
    return n;
}

std::size_t MultiDriveSession::arrived() const {
    std::size_t n = 0;
    for (const auto& s : sessions_) n += s.reached_destination() ? 1 : 0;
    return n;
}

int MultiDriveSession::worst_failed_exchanges() const {
    int n = 0;
    for (const auto& s : sessions_) n = std::max(n, s.failed_exchanges_in_a_row());
    return n;
}

const DriveSession& MultiDriveSession::worst_robot() const {
    const DriveSession* worst = &sessions_.front();
    for (const auto& s : sessions_) {
        if (severity(s.last_verdict()) > severity(worst->last_verdict())) worst = &s;
    }
    return *worst;
}

void MultiDriveSession::say(const std::string& robot, const std::string& text) {
    last_event_ = robot.empty() ? text : robot + ": " + text;
}

void MultiDriveSession::ping_all(AgentLink& link) {
    for (auto& s : sessions_) (void)s.ping(link);
}

void MultiDriveSession::apply_scheduled_faults(AgentLink& link) {
    for (const auto& f : preset_.faults) {
        if (f.at_step != steps_done_) continue;
        if (f.kind == "person" || f.kind == "obstacle") {
            const auto cls = f.kind == "person" ? zg::domain::DetectionClass::PERSON
                                                : zg::domain::DetectionClass::STATIC_OBSTACLE;
            for (auto& s : sessions_) s.add_actor(cls, f.x_m, f.y_m);
            say("", sessions_.front().last_event());

        } else if (f.kind == "site-stop" || f.kind == "clear-site-stop") {
            site_action(f.kind == "site-stop" ? KeyCommand::SITE_STOP : KeyCommand::SITE_CLEAR, link);
        } else if (DriveSession* s = find_mut(f.robot)) {
            if (f.kind == "emergency")            s->apply(KeyCommand::ESTOP, link);
            else if (f.kind == "clear-emergency") s->apply(KeyCommand::CLEAR, link);
            else if (f.kind == "stale")           s->apply(KeyCommand::STALE, link);
            else if (f.kind == "localization")    s->lose_localization();
            say(s->robot_id(), s->last_event());
        }
    }
}

int MultiDriveSession::site_stop() const {
    int state = -1;
    for (const auto& s : sessions_) state = std::max(state, s.site_stop());
    return state;
}

void MultiDriveSession::site_action(KeyCommand key, AgentLink& link) {
    // Sent once, for every robot (the message names none).  Every session learns the result.
    DriveSession& first = sessions_.front();
    first.apply(key, link);
    for (auto& s : sessions_) s.learn_site_stop(first.site_stop());
    say("", first.last_event());
}

void MultiDriveSession::apply(KeyCommand key, const std::string& robot, AgentLink& link) {
    if (key == KeyCommand::SITE_STOP || key == KeyCommand::SITE_CLEAR) {
        site_action(key, link);   // names no robot
        return;
    }
    DriveSession* target = robot.empty() ? &sessions_.front() : find_mut(robot);
    if (target == nullptr) {
        say("", "unknown robot '" + robot + "'");
        return;
    }
    switch (key) {
        case KeyCommand::PERSON:
        case KeyCommand::OBSTACLE: {
            const std::size_t before = target->actors().size();
            target->apply(key, link);
            if (target->actors().size() > before) {
                const auto a = target->actors().back();
                for (auto& s : sessions_) {
                    if (&s != target) s.add_actor(a.detection_class, a.position.x, a.position.y);
                }
            }
            say(target->robot_id(), target->last_event());
            break;
        }

        case KeyCommand::QUIT:
            quit_ = true;
            say("", "quit");
            break;
        case KeyCommand::NONE:
            break;
        default:
            target->apply(key, link);
            say(target->robot_id(), target->last_event());
            break;
    }
}

std::vector<StepResult> MultiDriveSession::step(AgentLink& link) {
    std::vector<StepResult> out;
    for (std::size_t i = 0; i < sessions_.size(); ++i) {
        if (sessions_[i].reached_destination()) continue;   // it stays where it is, as an obstacle
        std::vector<zg::geometry::Point2D> peers;
        for (std::size_t j = 0; j < sessions_.size(); ++j) {
            if (j != i) peers.push_back(sessions_[j].robot());
        }
        sessions_[i].set_peers(std::move(peers));
        out.push_back(sessions_[i].step(link));
    }

    ++steps_done_;
    return out;
}

}  // namespace zg::drive
