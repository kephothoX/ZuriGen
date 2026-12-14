// ---------------------------------------------------------------------------
// libs/transport/src/proposal_codec.cpp
// ---------------------------------------------------------------------------
#include "zg/transport/proposal_codec.hpp"

#include <array>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>

namespace zg::transport {

namespace {

using namespace zg::domain;

constexpr std::size_t kMaxLines       = 160;
constexpr std::size_t kMaxLineLength  = 128;

// ── Enum tables ────────────────────────────────────────────────────────────

constexpr std::array kModes = {
    RobotMode::IDLE, RobotMode::NAVIGATING, RobotMode::DELIVERING,
    RobotMode::PAUSED, RobotMode::FAULT, RobotMode::E_STOP};
constexpr std::array kHealths = {
    RobotHealth::OK, RobotHealth::DEGRADED, RobotHealth::FAULT};
constexpr std::array kMissionStatuses = {
    MissionStatus::PENDING, MissionStatus::ACTIVE, MissionStatus::PAUSED,
    MissionStatus::COMPLETE, MissionStatus::CANCELLED};
constexpr std::array kClasses = {
    DetectionClass::PERSON, DetectionClass::CART,
    DetectionClass::STATIC_OBSTACLE, DetectionClass::DOORWAY_BLOCKED};

template <typename E, std::size_t N>
std::optional<E> parse_enum(std::string_view s, const std::array<E, N>& all) {
    for (E e : all) {
        if (to_string(e) == s) return e;
    }
    return std::nullopt;
}

// ── Scalar parsing (no exceptions, full-string match) ──────────────────────

std::optional<int64_t> parse_i64(std::string_view s) {
    if (s.empty() || s.size() > 20) return std::nullopt;
    const std::string tmp(s);
    for (char c : tmp) {
        if (!((c >= '0' && c <= '9') || c == '-')) return std::nullopt;
    }
    errno = 0;
    char* end = nullptr;
    const long long v = std::strtoll(tmp.c_str(), &end, 10);
    if (errno != 0 || end != tmp.c_str() + tmp.size()) return std::nullopt;
    return static_cast<int64_t>(v);
}

std::optional<double> parse_f64(std::string_view s) {
    if (s.empty() || s.size() > 32) return std::nullopt;
    const std::string tmp(s);
    for (char c : tmp) {
        const bool ok = (c >= '0' && c <= '9') || c == '+' || c == '-' ||
                        c == '.' || c == 'e' || c == 'E';
        if (!ok) return std::nullopt;   // rejects nan, inf, hex floats, spaces
    }
    errno = 0;
    char* end = nullptr;
    const double v = std::strtod(tmp.c_str(), &end);
    if (errno != 0 || end != tmp.c_str() + tmp.size() || !std::isfinite(v)) {
        return std::nullopt;
    }
    return v;
}

std::optional<bool> parse_bool(std::string_view s) {
    if (s == "1") return true;
    if (s == "0") return false;
    return std::nullopt;
}

bool valid_id(const std::string& s) {
    if (s.empty() || s.size() > kMaxIdLength) return false;
    for (char c : s) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                        (c >= 'a' && c <= 'z') || c == '.' || c == '_' ||
                        c == ':' || c == '-';
        if (!ok) return false;
    }
    return true;
}

bool unit_interval(double v) { return v >= 0.0 && v <= 1.0; }

/// Semantic bounds shared by encoder and decoder.
bool validate(const ProposalRequest& r) {
    if (!valid_id(r.action_id) || !valid_id(r.robot_id) || !valid_id(r.mission_id)) {
        return false;
    }
    if (r.sequence < 0)                              return false;
    if (r.ttl_ms <= 0 || r.ttl_ms > kMaxTtlMs)      return false;
    if (r.speed_mps < 0.0 || r.robot_speed_mps < 0.0) return false;
    if (r.observations.size() > kMaxObservations)    return false;
    for (const auto& o : r.observations) {
        if (o.age_ms < 0 || o.age_ms > kMaxAgeMs)    return false;
        if (!unit_interval(o.confidence))            return false;
        if (o.detections.size() > kMaxDetectionsPerObs) return false;
        for (const auto& d : o.detections) {
            if (!unit_interval(d.confidence))        return false;
            if (!std::isfinite(d.x_m) || !std::isfinite(d.y_m)) return false;
        }
    }
    const double coords[] = {r.start_x_m, r.start_y_m, r.end_x_m, r.end_y_m,
                             r.speed_mps, r.robot_x_m, r.robot_y_m,
                             r.robot_speed_mps};
    for (double c : coords) {
        if (!std::isfinite(c)) return false;
    }
    return true;
}

// ── Key/value store with consumption tracking ──────────────────────────────

class Fields {
public:
    bool parse(std::string_view text) {
        std::size_t pos = 0, lines = 0;
        while (pos < text.size()) {
            auto nl = text.find('\n', pos);
            if (nl == std::string_view::npos) nl = text.size();
            const std::string_view line = text.substr(pos, nl - pos);
            pos = nl + 1;
            if (line.empty()) continue;
            if (++lines > kMaxLines || line.size() > kMaxLineLength) return false;
            const auto eq = line.find('=');
            if (eq == std::string_view::npos || eq == 0) return false;
            const std::string key(line.substr(0, eq));
            const std::string val(line.substr(eq + 1));
            if (!kv_.emplace(key, val).second) return false;   // duplicate
        }
        return !kv_.empty();
    }

    std::optional<std::string_view> get(const std::string& key) {
        auto it = kv_.find(key);
        if (it == kv_.end()) return std::nullopt;
        used_.insert(key);
        return std::string_view(it->second);
    }

    [[nodiscard]] bool all_consumed() const { return used_.size() == kv_.size(); }

private:
    std::map<std::string, std::string> kv_;
    std::set<std::string>              used_;
};

template <typename T, typename F>
bool take(Fields& f, const std::string& key, T& out, F&& parser) {
    const auto v = f.get(key);
    if (!v) return false;
    const auto parsed = parser(*v);
    if (!parsed) return false;
    out = *parsed;
    return true;
}

bool take_str(Fields& f, const std::string& key, std::string& out) {
    const auto v = f.get(key);
    if (!v) return false;
    out.assign(*v);
    return true;
}

std::string fmt_double(double v) {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%.9g", v);
    return buf;
}

}  // namespace

// ---------------------------------------------------------------------------
// encode
// ---------------------------------------------------------------------------

std::string encode_proposal(const ProposalRequest& r) {
    if (!validate(r)) return {};

    std::string s;
    auto kv = [&s](const std::string& k, const std::string& v) {
        s += k; s += '='; s += v; s += '\n';
    };
    kv("action_id", r.action_id);
    kv("robot_id", r.robot_id);
    kv("mission_id", r.mission_id);
    kv("seq", std::to_string(r.sequence));
    kv("ttl_ms", std::to_string(r.ttl_ms));
    kv("sx", fmt_double(r.start_x_m));
    kv("sy", fmt_double(r.start_y_m));
    kv("ex", fmt_double(r.end_x_m));
    kv("ey", fmt_double(r.end_y_m));
    kv("speed", fmt_double(r.speed_mps));
    kv("rx", fmt_double(r.robot_x_m));
    kv("ry", fmt_double(r.robot_y_m));
    kv("rspeed", fmt_double(r.robot_speed_mps));
    kv("loc", r.localization_valid ? "1" : "0");
    kv("mode", std::string(to_string(r.robot_mode)));
    kv("health", std::string(to_string(r.robot_health)));
    kv("mstatus", std::string(to_string(r.mission_status)));
    kv("obs", std::to_string(r.observations.size()));
    for (std::size_t i = 0; i < r.observations.size(); ++i) {
        const auto& o = r.observations[i];
        const std::string p = "o" + std::to_string(i) + ".";
        kv(p + "age_ms", std::to_string(o.age_ms));
        kv(p + "conf", fmt_double(o.confidence));
        kv(p + "ok", o.sensor_healthy ? "1" : "0");
        kv(p + "dets", std::to_string(o.detections.size()));
        for (std::size_t j = 0; j < o.detections.size(); ++j) {
            const auto& d = o.detections[j];
            const std::string q = p + "d" + std::to_string(j) + ".";
            kv(q + "cls", std::string(to_string(d.cls)));
            kv(q + "x", fmt_double(d.x_m));
            kv(q + "y", fmt_double(d.y_m));
            kv(q + "conf", fmt_double(d.confidence));
        }
    }
    return s;
}

// ---------------------------------------------------------------------------
// decode
// ---------------------------------------------------------------------------

std::optional<ProposalRequest> decode_proposal(std::string_view text) {
    Fields f;
    if (!f.parse(text)) return std::nullopt;

    ProposalRequest r;
    int64_t obs_count = 0;

    bool ok =
        take_str(f, "action_id", r.action_id) &&
        take_str(f, "robot_id", r.robot_id) &&
        take_str(f, "mission_id", r.mission_id) &&
        take(f, "seq", r.sequence, parse_i64) &&
        take(f, "ttl_ms", r.ttl_ms, parse_i64) &&
        take(f, "sx", r.start_x_m, parse_f64) &&
        take(f, "sy", r.start_y_m, parse_f64) &&
        take(f, "ex", r.end_x_m, parse_f64) &&
        take(f, "ey", r.end_y_m, parse_f64) &&
        take(f, "speed", r.speed_mps, parse_f64) &&
        take(f, "rx", r.robot_x_m, parse_f64) &&
        take(f, "ry", r.robot_y_m, parse_f64) &&
        take(f, "rspeed", r.robot_speed_mps, parse_f64) &&
        take(f, "loc", r.localization_valid, parse_bool) &&
        take(f, "mode", r.robot_mode,
             [](std::string_view v) { return parse_enum(v, kModes); }) &&
        take(f, "health", r.robot_health,
             [](std::string_view v) { return parse_enum(v, kHealths); }) &&
        take(f, "mstatus", r.mission_status,
             [](std::string_view v) { return parse_enum(v, kMissionStatuses); }) &&
        take(f, "obs", obs_count, parse_i64);
    if (!ok) return std::nullopt;
    if (obs_count < 0 || obs_count > static_cast<int64_t>(kMaxObservations)) {
        return std::nullopt;
    }

    for (int64_t i = 0; i < obs_count; ++i) {
        ObservationWire o;
        int64_t det_count = 0;
        const std::string p = "o" + std::to_string(i) + ".";
        ok = take(f, p + "age_ms", o.age_ms, parse_i64) &&
             take(f, p + "conf", o.confidence, parse_f64) &&
             take(f, p + "ok", o.sensor_healthy, parse_bool) &&
             take(f, p + "dets", det_count, parse_i64);
        if (!ok) return std::nullopt;
        if (det_count < 0 || det_count > static_cast<int64_t>(kMaxDetectionsPerObs)) {
            return std::nullopt;
        }
        for (int64_t j = 0; j < det_count; ++j) {
            DetectionWire d;
            const std::string q = p + "d" + std::to_string(j) + ".";
            ok = take(f, q + "cls", d.cls,
                      [](std::string_view v) { return parse_enum(v, kClasses); }) &&
                 take(f, q + "x", d.x_m, parse_f64) &&
                 take(f, q + "y", d.y_m, parse_f64) &&
                 take(f, q + "conf", d.confidence, parse_f64);
            if (!ok) return std::nullopt;
            o.detections.push_back(d);
        }
        r.observations.push_back(std::move(o));
    }

    if (!f.all_consumed()) return std::nullopt;   // unknown / surplus keys
    if (!validate(r)) return std::nullopt;
    return r;
}

}  // namespace zg::transport
