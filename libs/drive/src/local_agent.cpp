#include "zg/drive/local_agent.hpp"

#include "zg/domain/enums.hpp"
#include "zg/transport/proposal_codec.hpp"

#include <cerrno>
#include <string>
#include <vector>

namespace zg::drive {

using zg::transport::IpcMessage;
using zg::transport::MessageKind;
using zg::transport::Refusal;

namespace {

IpcMessage decision_frame(int64_t seq, zg::domain::Verdict v,
                          const std::vector<zg::domain::ReasonCode>& reasons,
                          const std::string& robot = {}, Refusal refusal = Refusal::NONE) {
    return make_frame(MessageKind::DECISION_REPLY, seq,
                      zg::transport::decision_json(seq, v, reasons, 0, robot, refusal));
}

IpcMessage refusal_frame(int64_t seq, Refusal why) {
    return decision_frame(seq, zg::domain::Verdict::INDETERMINATE,
                          {zg::domain::ReasonCode::INVALID_REQUEST}, {}, why);
}

AgentReply refused_for_operators_only() {
    AgentReply refused;
    refused.ok    = false;
    refused.error = EPERM;   // what MsgError(EPERM) gives the caller
    return refused;
}

}  // namespace

LocalAgent::LocalAgent(bool operator_caller)
    : policy_(zg::policy::make_demo_policy()),
      robots_({500'000'000, zg::transport::kDefaultForgetAfterMs * 1'000'000LL}),
      operator_caller_(operator_caller) {}

bool LocalAgent::latched(const std::string& robot_id) const {
    const auto* s = robots_.find(robot_id);
    return s != nullptr && s->latched.load() != 0;
}

void LocalAgent::tick(int64_t elapsed_ms) {
    now_ns_ += elapsed_ms * 1'000'000LL;
    robots_.tick(now_ns_);
}

AgentReply LocalAgent::exchange(const IpcMessage& request) {
    if (!zg::transport::is_frame_valid(request)) {
        return reply_from_frame(decision_frame(0, zg::domain::Verdict::INDETERMINATE,
                                               {zg::domain::ReasonCode::INVALID_REQUEST}));
    }
    const int64_t seq = request.sequence;
    const std::string payload = zg::transport::get_payload_string(request);
    auto pong = [&](const std::vector<std::string>& named) {
        return reply_from_frame(make_frame(MessageKind::HEALTH_PONG, seq, robots_.status_json(named)));
    };
    switch (static_cast<MessageKind>(request.header.kind)) {
        case MessageKind::HEALTH_PING: {
            ++pings_;
            const auto out = robots_.ping(payload, now_ns_);
            if (!out.ok()) return reply_from_frame(refusal_frame(seq, out.refusal));
            return pong(out.robots);
        }
        case MessageKind::ESTOP_NOTIFY: {
            const auto out = robots_.estop(payload, now_ns_);
            if (!out.ok()) return reply_from_frame(refusal_frame(seq, out.refusal));
            return pong(out.robots);
        }
        case MessageKind::RESET_NOTIFY: {
            if (!operator_caller_) return refused_for_operators_only();
            const auto out = robots_.reset(payload, now_ns_);
            if (!out.ok()) return reply_from_frame(refusal_frame(seq, out.refusal));
            return pong(out.robots);
        }

        case MessageKind::SITE_STOP_NOTIFY: {
            (void)robots_.site_stop(now_ns_);   // any caller may stop the site
            return pong({});
        }
        case MessageKind::SITE_CLEAR_NOTIFY: {
            if (!operator_caller_) return refused_for_operators_only();   // as RESET
            (void)robots_.site_clear(now_ns_);
            return pong({});
        }
        case MessageKind::PROPOSAL_REQUEST: {
            ++proposals_;
            now_ns_ += 100'000'000;
            const auto req = zg::transport::decode_proposal(payload);
            if (!req) {
                return reply_from_frame(decision_frame(seq, zg::domain::Verdict::INDETERMINATE,
                                                       {zg::domain::ReasonCode::INVALID_REQUEST}));
            }
            const auto o = robots_.propose(*req, policy_, evaluator_, now_ns_);
            return reply_from_frame(decision_frame(seq, o.verdict, o.reasons, o.robot_id, o.refusal));
        }
        default:
            return reply_from_frame(decision_frame(seq, zg::domain::Verdict::INDETERMINATE,
                                                   {zg::domain::ReasonCode::INVALID_REQUEST}));
    }
}

}  // namespace zg::drive