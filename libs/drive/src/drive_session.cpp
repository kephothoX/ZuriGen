#include "zg/drive/drive_session.hpp"

#include "zg/transport/proposal_codec.hpp"
#include "zg/transport/robot_supervisor.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>

namespace zg::drive {

using zg::transport::MessageKind;

KeyCommand parse_key(char c) {
    switch (c) {
        case 'p': case 'P': return KeyCommand::PERSON;
        case 'o': case 'O': return KeyCommand::OBSTACLE;
        case 's': case 'S': return KeyCommand::STALE;
        case 'e': case 'E': return KeyCommand::ESTOP;
        case 'c': case 'C': return KeyCommand::CLEAR;
        case 'x': case 'X': return KeyCommand::SITE_STOP;
        case 'z': case 'Z': return KeyCommand::SITE_CLEAR;
        case 'q': case 'Q': return KeyCommand::QUIT;
        default:            return KeyCommand::NONE;
    }
}

namespace {

std::string at(double x, double y) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "(%.1f,%.1f)", x, y);
    return buf;
}

/// The payload that names one robot in PING / ESTOP / RESET.
std::string robot_payload(const std::string& robot_id) {
    return zg::transport::encode_robot_list({robot_id});
}

}  // namespace

DriveSession::DriveSession(const DrivePreset& preset, std::string robot_id)
    : preset_(preset), map_(zg::simulator::HospitalMap::create_multi_robot_map()),
      robot_id_(std::move(robot_id)) {
    if (const auto p = map_.find_point(preset_.start_point))       start_       = p->position;
    if (const auto p = map_.find_point(preset_.destination_point)) destination_ = p->position;
    robot_ = start_;
}

bool DriveSession::reached_destination() const {
    return std::hypot(destination_.x - robot_.x, destination_.y - robot_.y) <= kArrivalDistanceM;
}

std::string DriveSession::zone_name() const {
    const auto z = map_.zone_at(robot_);
    return z ? z->value : std::string("none");
}

AgentReply DriveSession::ping(AgentLink& link) {
    const AgentReply r = link.exchange(
        zg::drive::make_frame(MessageKind::HEALTH_PING, ++seq_, robot_payload(robot_id_)));
    if (r.ok && r.kind == MessageKind::HEALTH_PONG) {
        if (r.latched >= 0) latched_ = r.latched;
        learn_site_stop(r.site_stop);
    }
    return r;
}

void DriveSession::place_actor(zg::domain::DetectionClass cls, double x, double y) {
    if (actors_.size() >= kMaxActors) {
        note("cannot add more than 8 people/obstacles");
        return;
    }
    zg::simulator::Actor a;
    a.actor_id        = "actor-" + std::to_string(actors_.size());
    a.detection_class = cls;
    a.position        = {x, y};
    a.active          = true;
    actors_.push_back(std::move(a));
    const bool person = cls == zg::domain::DetectionClass::PERSON;
    note(std::string(person ? "person" : "obstacle") + " placed at " + at(x, y));
}

void DriveSession::send_estop(AgentLink& link) {
    const AgentReply r = link.exchange(
        make_frame(MessageKind::ESTOP_NOTIFY, ++seq_, robot_payload(robot_id_)));
    if (r.ok && r.kind == MessageKind::HEALTH_PONG) {
        latched_ = 1;
        note("emergency stop sent: " + robot_id_ + " is latched");
    } else if (r.ok) {
        note("emergency stop REFUSED by the agent (" + (r.refusal.empty() ? std::string("?") : r.refusal) + ")");
    } else {
        note("emergency stop NOT delivered (errno " + std::to_string(r.error) + ")");
    }
}

void DriveSession::send_reset(AgentLink& link) {
    const AgentReply r = link.exchange(
        make_frame(MessageKind::RESET_NOTIFY, ++seq_, robot_payload(robot_id_)));
    if (r.ok && r.kind == MessageKind::HEALTH_PONG) {
        latched_ = 0;
        // The agent stops this robot's watchdog on a reset; a HEALTH_PING naming it starts it again.
        (void)link.exchange(make_frame(MessageKind::HEALTH_PING, ++seq_, robot_payload(robot_id_)));
        note("operator reset accepted: latch cleared");
    } else if (r.ok) {
        note("reset REFUSED by the agent (" + (r.refusal.empty() ? std::string("?") : r.refusal) + ")");
    } else if (r.error == EPERM) {
        note("reset refused: not an operator (run: sudo ./zg-drive ... --operator-gid 3000, "
             "with the agent started with the same gid)");
    } else {
        note("reset NOT delivered (errno " + std::to_string(r.error) + ")");
    }
}

void DriveSession::send_site_stop(AgentLink& link) {
    // The payload names no robot: the site-wide STOP is for every robot.
    const AgentReply r = link.exchange(make_frame(MessageKind::SITE_STOP_NOTIFY, ++seq_, {}));
    if (r.ok && r.kind == MessageKind::HEALTH_PONG) {
        site_stop_ = 1;
        note("SITE-WIDE STOP sent: every robot is stopped");
    } else if (r.ok) {
        note("site-wide STOP REFUSED by the agent (" + (r.refusal.empty() ? std::string("?") : r.refusal) + ")");
    } else {
        note("site-wide STOP NOT delivered (errno " + std::to_string(r.error) + ")");
    }
}
void DriveSession::send_site_clear(AgentLink& link) {
    const AgentReply r = link.exchange(make_frame(MessageKind::SITE_CLEAR_NOTIFY, ++seq_, {}));
    if (r.ok && r.kind == MessageKind::HEALTH_PONG) {
        site_stop_ = 0;
        note("operator cleared the site-wide STOP: per-robot latches stay as they are");
    } else if (r.ok) {
        note("site clear REFUSED by the agent (" + (r.refusal.empty() ? std::string("?") : r.refusal) + ")");
    } else if (r.error == EPERM) {
        note("site clear refused: not an operator (run: sudo ./zg-drive ... --operator-gid 3000, "
             "with the agent started with the same gid)");
    } else {
        note("site clear NOT delivered (errno " + std::to_string(r.error) + ")");
    }
}
void DriveSession::apply_scheduled_faults(AgentLink& link) {
    for (const auto& f : preset_.faults) {
        if (f.at_step != steps_done_) continue;
        if (f.kind == "person") {
            place_actor(zg::domain::DetectionClass::PERSON, f.x_m, f.y_m);
        } else if (f.kind == "obstacle") {
            place_actor(zg::domain::DetectionClass::STATIC_OBSTACLE, f.x_m, f.y_m);
        } else if (f.kind == "stale") {
            stale_next_ = true;
            note("next camera frame will be 400 ms old");
        } else if (f.kind == "emergency") {
            send_estop(link);
        } else if (f.kind == "clear-emergency") {
            send_reset(link);
        } else if (f.kind == "site-stop") {
            send_site_stop(link);
        } else if (f.kind == "clear-site-stop") {
            send_site_clear(link);

        } else if (f.kind == "localization") {
            localization_ok_ = false;
            note("localization lost");
        }
    }
}

void DriveSession::apply(KeyCommand key, AgentLink& link) {
    switch (key) {
        case KeyCommand::PERSON:
        case KeyCommand::OBSTACLE: {
            // 2.0 m ahead of the robot, toward the destination.
            const double dx = destination_.x - robot_.x;
            const double dy = destination_.y - robot_.y;
            const double d  = std::hypot(dx, dy);
            const double ux = d > 1e-9 ? dx / d : 1.0;
            const double uy = d > 1e-9 ? dy / d : 0.0;
            place_actor(key == KeyCommand::PERSON ? zg::domain::DetectionClass::PERSON
                                                   : zg::domain::DetectionClass::STATIC_OBSTACLE,
                        robot_.x + 2.0 * ux, robot_.y + 2.0 * uy);
            break;
        }
        case KeyCommand::STALE:
            stale_next_ = true;
            note("next camera frame will be 400 ms old");
            break;
        case KeyCommand::ESTOP:         send_estop(link);        break;
        case KeyCommand::CLEAR:         send_reset(link);        break;
        case KeyCommand::SITE_STOP:     send_site_stop(link);    break;
        case KeyCommand::SITE_CLEAR:    send_site_clear(link);   break;
        case KeyCommand::QUIT:   quit_ = true; note("quit"); break;
        case KeyCommand::NONE:   break;
    }
}

zg::transport::IpcMessage DriveSession::proposal_frame(zg::geometry::Point2D& end) {
    const double dx   = destination_.x - robot_.x;
    const double dy   = destination_.y - robot_.y;
    const double dist = std::hypot(dx, dy);
    end = destination_;
    if (dist > kStepSizeM) {
        end = {robot_.x + dx / dist * kStepSizeM, robot_.y + dy / dist * kStepSizeM};
    }

    zg::transport::ProposalRequest req;
    req.action_id  = robot_id_ == kDefaultRobotId
                         ? "act-" + preset_.id + "-seq" + std::to_string(seq_)
                         : "act-" + preset_.id + "-" + robot_id_ + "-seq" + std::to_string(seq_);
    req.robot_id   = robot_id_;
    req.mission_id = "mission-" + preset_.id;
    req.sequence   = seq_;
    req.ttl_ms     = 500;
    req.start_x_m  = robot_.x;  req.start_y_m = robot_.y;
    req.end_x_m    = end.x;     req.end_y_m   = end.y;
    req.speed_mps  = kRequestSpeedMps;
    req.robot_x_m  = robot_.x;  req.robot_y_m = robot_.y;
    req.robot_speed_mps    = 0.0;
    req.localization_valid = localization_ok_;

    const int64_t age_ms = stale_next_ ? 400 : 10;
    zg::transport::ObservationWire obs;
    obs.age_ms         = age_ms;
    obs.confidence     = 0.95;
    obs.sensor_healthy = true;
    for (const auto& a : actors_) {
        if (!a.active) continue;
        zg::transport::DetectionWire d;
        d.cls        = a.detection_class;
        d.x_m        = a.position.x;
        d.y_m        = a.position.y;
        d.confidence = 0.95;
        obs.detections.push_back(d);
    }
    stale_next_ = false;   // a stale frame lasts one proposal
    req.observations.push_back(std::move(obs));

    // The other robots are obstacles to this one (a second observation, so
    // they never take room from the people and obstacles above).
    if (!peers_.empty()) {
        zg::transport::ObservationWire others;
        others.age_ms         = age_ms;
        others.confidence     = 0.95;
        others.sensor_healthy = true;
        for (const auto& p : peers_) {
            if (others.detections.size() >= zg::transport::kMaxDetectionsPerObs) break;
            zg::transport::DetectionWire d;
            d.cls        = zg::domain::DetectionClass::CART;
            d.x_m        = p.x;
            d.y_m        = p.y;
            d.confidence = 0.95;
            others.detections.push_back(d);
        }
        req.observations.push_back(std::move(others));
    }
    return make_frame(MessageKind::PROPOSAL_REQUEST, seq_, zg::transport::encode_proposal(req));
}

StepResult DriveSession::step(AgentLink& link) {
    StepResult out;
    out.robot = robot_id_;
    out.step = steps_done_;
    out.from = robot_;
    ++seq_;

    zg::geometry::Point2D end;
    const zg::transport::IpcMessage frame = proposal_frame(end);
    gate_.arm(seq_);
    out.seq   = seq_;
    out.reply = link.exchange(frame);

    // A decision for another robot, or a refusal, is never a permit for this one.
    AgentReply for_gate = out.reply;
    if (out.reply.ok && ((!out.reply.robot.empty() && out.reply.robot != robot_id_) ||
                         !out.reply.refusal.empty())) {
        for_gate.verdict = "INDETERMINATE";
    }

    failures_ = out.reply.ok ? 0 : failures_ + 1;
    last_verdict_ = out.reply.ok ? for_gate.verdict : std::string("NO_REPLY");
    last_reasons_ = out.reply.reasons;
    if (!out.reply.ok) {
        note("agent did not answer (errno " + std::to_string(out.reply.error) + "): robot stays");
    } else {
        for (const auto& r : out.reply.reasons) {
            if (r == "EMERGENCY_LATCHED") latched_ = 1;
        }
        if (for_gate.verdict == "PERMIT") latched_ = 0;
        // While the site-wide STOP is set every decision carries SITE_STOP_ACTIVE,
        // so a decision without it means the STOP is not (or no longer) set.
        if (out.reply.kind == MessageKind::DECISION_REPLY && out.reply.refusal.empty()) {
            site_stop_ = std::find(out.reply.reasons.begin(), out.reply.reasons.end(),
                                   "SITE_STOP_ACTIVE") != out.reply.reasons.end() ? 1 : 0;
        }
    }

    // The only place the robot moves.
    if (permit_allows_move(gate_, for_gate)) {
        robot_     = end;
        out.moved  = true;
        ++moves_;
    }
    out.to = robot_;
    ++steps_done_;
    return out;
}

}  // namespace zg::drive
