#include "zg/transport/robot_supervisor.hpp"

#include "zg/transport/context_builder.hpp"

#include <algorithm>

namespace zg::transport {

using zg::domain::ReasonCode;
using zg::domain::Verdict;

// ── Robot IDs and lists ────────────────────────────────────────────────────

bool is_valid_robot_id(std::string_view id) noexcept {
    if (id.empty() || id.size() > kMaxIdLength) return false;
    for (const char c : id) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == ':';
        if (!ok) return false;
    }
    return true;
}

std::optional<std::vector<std::string>> decode_robot_list(std::string_view payload) {
    std::vector<std::string> ids;
    if (payload.empty()) return ids;
    constexpr std::string_view kKey = "robots=";
    if (payload.substr(0, kKey.size()) != kKey) return std::nullopt;
    payload.remove_prefix(kKey.size());
    if (!payload.empty() && payload.back() == '\n') payload.remove_suffix(1);
    if (payload.empty()) return std::nullopt;
    std::size_t pos = 0;
    while (pos <= payload.size()) {
        std::size_t comma = payload.find(',', pos);
        if (comma == std::string_view::npos) comma = payload.size();
        const std::string_view item = payload.substr(pos, comma - pos);
        if (!is_valid_robot_id(item)) return std::nullopt;
        if (std::find(ids.begin(), ids.end(), item) != ids.end()) return std::nullopt;
        if (ids.size() >= kMaxRobots) return std::nullopt;
        ids.emplace_back(item);
        if (comma == payload.size()) break;
        pos = comma + 1;
    }
    return ids;
}

std::string encode_robot_list(const std::vector<std::string>& ids) {
    if (ids.empty()) return {};
    std::string out = "robots=";
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (i) out += ',';
        out += ids[i];
    }
    out += '\n';
    return out;
}

const char* to_string(Refusal r) noexcept {
    switch (r) {
        case Refusal::NONE:             return "none";
        case Refusal::BAD_ROBOT_ID:     return "bad_robot_id";
        case Refusal::BAD_ROBOT_LIST:   return "bad_robot_list";
        case Refusal::NO_ROBOT_NAMED:   return "no_robot_named";
        case Refusal::UNKNOWN_ROBOT:    return "unknown_robot";
        case Refusal::ROBOT_TABLE_FULL: return "robot_table_full";
    }
    return "unknown";
}

std::string decision_json(int64_t seq, zg::domain::Verdict verdict,
                          const std::vector<zg::domain::ReasonCode>& reasons, int64_t eval_ns,
                          const std::string& robot_id, Refusal refusal) {
    std::string j = "{\"verdict\":\"";
    j += zg::domain::to_string(verdict);
    j += "\",\"reason_codes\":[";
    for (std::size_t i = 0; i < reasons.size(); ++i) {
        if (i) j += ",";
        j += "\"";
        j += zg::domain::to_string(reasons[i]);
        j += "\"";
    }
    j += "],\"seq\":" + std::to_string(seq) + ",\"eval_ns\":" + std::to_string(eval_ns);
    if (!robot_id.empty()) j += ",\"robot\":\"" + robot_id + "\"";
    if (refusal != Refusal::NONE) j += std::string(",\"refusal\":\"") + to_string(refusal) + "\"";
    j += "}";
    return j;
}

std::string RobotSlot::id_string() const {
    std::string s;
    for (const auto& c : id) {
        const char ch = c.load(std::memory_order_relaxed);
        if (ch == '\0') break;
        s += ch;
    }
    return s;
}

// ── Table ──────────────────────────────────────────────────────────────────

RobotSupervisor::RobotSupervisor(Limits limits) : limits_(limits) {}

std::size_t RobotSupervisor::robot_count() const {
    std::size_t n = 0;
    for (const auto& s : slots_) n += s.used.load() ? 1 : 0;
    return n;
}

bool RobotSupervisor::any_latched() const {
    for (const auto& s : slots_) {
        if (s.used.load() && s.latched.load()) return true;
    }
    return false;
}

bool RobotSupervisor::any_armed() const {
    for (const auto& s : slots_) {
        if (s.used.load() && s.armed.load()) return true;
    }
    return false;
}

const RobotSlot* RobotSupervisor::find(std::string_view id) const {
    for (const auto& s : slots_) {
        if (s.used.load() && s.id_string() == id) return &s;
    }
    return nullptr;
}

RobotSlot* RobotSupervisor::find_mut(std::string_view id) {
    return const_cast<RobotSlot*>(static_cast<const RobotSupervisor*>(this)->find(id));
}

void RobotSupervisor::forget_expired(int64_t now_ns) {
    for (auto& s : slots_) {
        if (!s.used.load() || s.latched.load()) continue;   // a latched robot is never forgotten
        if (now_ns - s.last_rx_ns.load() > limits_.forget_after_ns) {
            s.used.store(false);
            forgotten_.fetch_add(1);
        }
    }
}

/// Existing slot, or a new one.  nullptr when the table is full.
RobotSlot* RobotSupervisor::admit(std::string_view id, int64_t now_ns) {
    if (RobotSlot* s = find_mut(id)) return s;
    if (robot_count() >= kMaxRobots) forget_expired(now_ns);
    for (auto& s : slots_) {
        if (s.used.load()) continue;
        for (std::size_t i = 0; i < s.id.size(); ++i) {
            s.id[i].store(i < id.size() ? id[i] : '\0', std::memory_order_relaxed);
        }
        s.latched.store(0);
        s.armed.store(0);
        s.last_sequence.store(-1);
        s.last_rx_ns.store(now_ns);
        s.requests.store(0);
        s.permits.store(0);
        s.rejects.store(0);
        s.stops.store(0);
        s.indeterminate.store(0);
        s.watchdog_trips.store(0);
        s.used.store(true);
        return &s;
    }
    return nullptr;
}

// ── Proposals ──────────────────────────────────────────────────────────────

ProposalOutcome RobotSupervisor::propose(const ProposalRequest& req,
                                         const zg::policy::PolicyConfig& config,
                                         const zg::policy::PolicyEvaluator& evaluator,
                                         int64_t now_ns) {
    ProposalOutcome out;
    out.reasons = {ReasonCode::INVALID_REQUEST};
    if (!is_valid_robot_id(req.robot_id)) {
        out.refusal = Refusal::BAD_ROBOT_ID;
        refused_other_.fetch_add(1);
        return out;
    }
    out.robot_id = req.robot_id;
    RobotSlot* slot = admit(req.robot_id, now_ns);
    if (slot == nullptr) {
        out.refusal = Refusal::ROBOT_TABLE_FULL;
        refused_full_.fetch_add(1);
        return out;
    }
    slot->last_rx_ns.store(now_ns);
    slot->requests.fetch_add(1);
    out.reasons.clear();

    const bool latched = slot->latched.load() != 0;
    {
        const auto ctx = build_context(req, config, now_ns, slot->last_sequence.load(), latched);
        const auto d   = evaluator.evaluate(ctx);
        out.verdict    = d.verdict;
        out.reasons    = d.reason_codes;
        if (site_stop_.load()) {
            // Fail closed for every robot, also one admitted just now.  The normal
            // evaluation still ran, so a latch or a bad request keeps its own reason.
            out.verdict = Verdict::STOP_REQUESTED;
            out.reasons.push_back(ReasonCode::SITE_STOP_ACTIVE);
        }
        if (out.verdict == Verdict::PERMIT) slot->last_sequence.store(req.sequence);
    }
    switch (out.verdict) {
        case Verdict::PERMIT:         slot->permits.fetch_add(1); break;
        case Verdict::REJECT:         slot->rejects.fetch_add(1); break;
        case Verdict::STOP_REQUESTED: slot->stops.fetch_add(1); break;
        case Verdict::INDETERMINATE:  slot->indeterminate.fetch_add(1); break;
    }
    return out;
}

// ── Control messages ───────────────────────────────────────────────────────

ControlOutcome RobotSupervisor::ping(std::string_view payload, int64_t now_ns) {
    ControlOutcome out;
    auto list = decode_robot_list(payload);
    if (!list) {
        out.refusal = Refusal::BAD_ROBOT_LIST;
        refused_other_.fetch_add(1);
        return out;
    }
    out.robots = std::move(*list);
    // All-or-nothing: count the robots that would be new before adding any.
    std::size_t fresh = 0;
    for (const auto& id : out.robots) fresh += find(id) == nullptr ? 1 : 0;
    if (fresh > 0 && robot_count() + fresh > kMaxRobots) {
        forget_expired(now_ns);
        if (robot_count() + fresh > kMaxRobots) {
            out.refusal = Refusal::ROBOT_TABLE_FULL;
            refused_full_.fetch_add(1);
            return out;
        }
    }
    for (const auto& id : out.robots) {
        RobotSlot* s = admit(id, now_ns);
        if (s == nullptr) {   // cannot happen after the check above; stay closed anyway
            out.refusal = Refusal::ROBOT_TABLE_FULL;
            refused_full_.fetch_add(1);
            return out;
        }
        s->last_rx_ns.store(now_ns);
        s->armed.store(1);
    }
    return out;
}

ControlOutcome RobotSupervisor::estop(std::string_view payload, int64_t now_ns) {
    (void)now_ns;
    ControlOutcome out;
    auto list = decode_robot_list(payload);
    if (!list) { out.refusal = Refusal::BAD_ROBOT_LIST; refused_other_.fetch_add(1); return out; }
    if (list->empty()) { out.refusal = Refusal::NO_ROBOT_NAMED; refused_other_.fetch_add(1); return out; }
    out.robots = std::move(*list);
    std::vector<RobotSlot*> slots;
    for (const auto& id : out.robots) {
        RobotSlot* s = find_mut(id);
        if (s == nullptr) { out.refusal = Refusal::UNKNOWN_ROBOT; refused_other_.fetch_add(1); return out; }
        slots.push_back(s);
    }
    for (RobotSlot* s : slots) s->latched.store(1);
    return out;
}

ControlOutcome RobotSupervisor::reset(std::string_view payload, int64_t now_ns) {
    (void)now_ns;
    ControlOutcome out;
    auto list = decode_robot_list(payload);
    if (!list) { out.refusal = Refusal::BAD_ROBOT_LIST; refused_other_.fetch_add(1); return out; }
    if (list->empty()) { out.refusal = Refusal::NO_ROBOT_NAMED; refused_other_.fetch_add(1); return out; }
    out.robots = std::move(*list);
    std::vector<RobotSlot*> slots;
    for (const auto& id : out.robots) {
        RobotSlot* s = find_mut(id);
        if (s == nullptr) { out.refusal = Refusal::UNKNOWN_ROBOT; refused_other_.fetch_add(1); return out; }
        slots.push_back(s);
    }
    for (RobotSlot* s : slots) {
        s->latched.store(0);
        s->armed.store(0);   // a PING with the robot's ID arms its watchdog again
        s->last_sequence.store(-1);
    }
    return out;
}

ControlOutcome RobotSupervisor::site_stop(int64_t now_ns) {
    (void)now_ns;
    site_stop_.store(true);
    site_stops_.fetch_add(1);
    return {};
}
ControlOutcome RobotSupervisor::site_clear(int64_t now_ns) {
    (void)now_ns;
    site_stop_.store(false);   // latches and watchdog state are left exactly as they are
    site_clears_.fetch_add(1);
    return {};
}
// ── Time ───────────────────────────────────────────────────────────────────

int RobotSupervisor::tick(int64_t now_ns, std::vector<std::string>* tripped) {
    int trips = 0;
    for (auto& s : slots_) {
        if (!s.used.load()) continue;
        if (s.armed.load() && !s.latched.load() &&
            (now_ns - s.last_rx_ns.load()) > limits_.watchdog_ns) {
            s.latched.store(1);
            s.watchdog_trips.fetch_add(1);
            ++trips;
            if (tripped) tripped->push_back(s.id_string());
        }
    }
    forget_expired(now_ns);
    return trips;
}

// ── Reports ────────────────────────────────────────────────────────────────

std::string RobotSupervisor::status_json(const std::vector<std::string>& named) const {
    bool all_latched = true;
    bool any_known   = false;
    if (named.empty()) {
        all_latched = any_latched();
    } else {
        for (const auto& id : named) {
            const RobotSlot* s = find(id);
            any_known = true;
            if (s == nullptr || !s->latched.load()) all_latched = false;
        }
        if (!any_known) all_latched = false;
    }
    std::string j = std::string("{\"latched\":") + (all_latched ? "1" : "0") +
                    ",\"site_stop\":" + (site_stop_.load() ? "1" : "0") + ",\"robots\":[";
    bool first = true;
    auto add = [&](const RobotSlot& s) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":\"" + s.id_string() + "\",\"latched\":" + (s.latched.load() ? "1" : "0") +
             ",\"armed\":" + (s.armed.load() ? "1" : "0") + "}";
    };
    if (named.empty()) {
        for (const auto& s : slots_) {
            if (s.used.load()) add(s);
        }
    } else {
        for (const auto& id : named) {
            if (const RobotSlot* s = find(id)) add(*s);
        }
    }
    j += "]}";
    return j;
}

}  // namespace zg::transport
