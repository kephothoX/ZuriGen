#include "zg/drive/agent_reply.hpp"

#include <cerrno>
#include <cstdlib>

namespace zg::drive {

using zg::transport::IpcMessage;
using zg::transport::MessageKind;

IpcMessage make_frame(MessageKind kind, int64_t sequence, const std::string& payload) {
    IpcMessage m{};
    m.header.magic   = zg::transport::kMagic;
    m.header.version = zg::transport::kProtocolVersion;
    m.header.kind    = static_cast<uint8_t>(kind);
    m.header.flags   = zg::transport::MessageFlags::SIMULATION_ONLY;
    m.sequence       = sequence;
    zg::transport::set_payload_string(m, payload);
    zg::transport::seal(m);
    return m;
}

namespace {

// The agent writes flat JSON with fixed keys; read just those.
std::string string_field(const std::string& j, const std::string& key) {
    const std::string needle = "\"" + key + "\":\"";
    auto p = j.find(needle);
    if (p == std::string::npos) return {};
    p += needle.size();
    const auto q = j.find('"', p);
    if (q == std::string::npos) return {};
    return j.substr(p, q - p);
}

bool int_field(const std::string& j, const std::string& key, int64_t& out) {
    const std::string needle = "\"" + key + "\":";
    auto p = j.find(needle);
    if (p == std::string::npos) return false;
    p += needle.size();
    char* end = nullptr;
    const long long v = std::strtoll(j.c_str() + p, &end, 10);
    if (end == j.c_str() + p) return false;
    out = v;
    return true;
}

std::vector<std::string> reason_list(const std::string& j) {
    std::vector<std::string> out;
    const std::string needle = "\"reason_codes\":[";
    auto p = j.find(needle);
    if (p == std::string::npos) return out;
    p += needle.size();
    const auto end = j.find(']', p);
    if (end == std::string::npos) return out;
    while (p < end) {
        const auto a = j.find('"', p);
        if (a == std::string::npos || a >= end) break;
        const auto b = j.find('"', a + 1);
        if (b == std::string::npos || b > end) break;
        out.push_back(j.substr(a + 1, b - a - 1));
        p = b + 1;
    }
    return out;
}

std::vector<RobotLatchState> robot_states(const std::string& j) {
    std::vector<RobotLatchState> out;
    const std::string needle = "\"robots\":[";
    auto p = j.find(needle);
    if (p == std::string::npos) return out;
    p += needle.size();
    const auto end = j.find("]}", p);
    const std::string body = j.substr(p, end == std::string::npos ? std::string::npos : end - p + 1);
    std::size_t pos = 0;
    while (true) {
        const auto open = body.find('{', pos);
        if (open == std::string::npos) break;
        const auto close = body.find('}', open);
        if (close == std::string::npos) break;
        const std::string obj = body.substr(open, close - open + 1);
        RobotLatchState s;
        s.id = string_field(obj, "id");
        int64_t v = 0;
        s.latched = int_field(obj, "latched", v) && v != 0;
        s.armed   = int_field(obj, "armed", v) && v != 0;
        if (!s.id.empty()) out.push_back(std::move(s));
        pos = close + 1;
    }
    return out;
}

bool known_verdict(const std::string& v) {
    return v == "PERMIT" || v == "REJECT" || v == "STOP_REQUESTED" || v == "INDETERMINATE";
}

}  // namespace

AgentReply reply_from_frame(const IpcMessage& frame) {
    AgentReply r;
    if (!zg::transport::is_frame_valid(frame)) {
        r.error = EBADMSG;
        return r;
    }
    r.ok   = true;
    r.kind = static_cast<MessageKind>(frame.header.kind);
    const std::string json = zg::transport::get_payload_string(frame);

    if (r.kind == MessageKind::HEALTH_PONG) {
        int64_t v = 0;
        if (int_field(json, "latched", v)) r.latched = v != 0 ? 1 : 0;
        if (int_field(json, "site_stop", v)) r.site_stop = v != 0 ? 1 : 0;
        r.robots = robot_states(json);
        return r;
    }
    if (r.kind == MessageKind::DECISION_REPLY) {
        const std::string verdict = string_field(json, "verdict");
        if (known_verdict(verdict)) r.verdict = verdict;
        r.reasons = reason_list(json);
        r.robot   = string_field(json, "robot");
        r.refusal = string_field(json, "refusal");
        int64_t seq = -1;
        if (int_field(json, "seq", seq)) r.seq = seq;
    }
    return r;
}

}  // namespace zg::drive
