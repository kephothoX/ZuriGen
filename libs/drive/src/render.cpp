#include "zg/drive/render.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace zg::drive {

namespace {

int col_of(double x) {
    return std::clamp(static_cast<int>(std::floor(x * 2.0)), 0, kMapCols - 1);
}
int row_of(double y) {
    return std::clamp(static_cast<int>(std::floor(y)), 0, kMapRows - 1);
}

char zone_fill(const zg::simulator::HospitalMap& map, int col, int row) {
    // Sample the middle of the cell so cell edges never sit on a zone boundary.
    const zg::geometry::Point2D p{col * 0.5 + 0.25, row + 0.5};
    for (const auto& z : map.zones) {
        if (!zg::geometry::point_in_polygon(p, z.boundary)) continue;
        if (z.kind == zg::policy::ZoneKind::RESTRICTED) return '#';
        if (z.zone_id.value == "storage-area")          return '-';
        return '.';
    }
    return ' ';
}

std::string fit(std::string s, std::size_t width) {
    if (s.size() > width) {
        s.resize(width - 3);
        s += "...";
    }
    return s;
}

constexpr const char* kSiteStopBanner =
    "*** SITE-WIDE STOP: every robot is stopped. Operator clear: z ***\n";

std::string join(const std::vector<std::string>& v) {
    if (v.empty()) return "-";
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) out += ",";
        out += v[i];
    }
    return out;
}

}  // namespace

std::string render_frame(const DriveSession& s, const FrameInfo& info) {
    std::vector<std::string> grid(kMapRows, std::string(kMapCols, ' '));
    for (int r = 0; r < kMapRows; ++r) {
        for (int c = 0; c < kMapCols; ++c) grid[r][c] = zone_fill(s.map(), c, r);
    }
    auto put = [&](const zg::geometry::Point2D& p, char ch) {
        grid[row_of(p.y)][col_of(p.x)] = ch;
    };
    put(s.start(), 'D');
    put(s.destination(), 'T');
    for (const auto& a : s.actors()) {
        if (!a.active) continue;
        put(a.position, a.detection_class == zg::domain::DetectionClass::PERSON ? 'P' : 'X');
    }
    put(s.robot(), 'R');

    std::string out;
    out += "ZuriGen zg-drive   SIMULATION ONLY\n";
    for (int r = kMapRows - 1; r >= 0; --r) {
        char label[8];
        std::snprintf(label, sizeof(label), "%2d ", r);
        out += label;
        out += grid[r];
        out += "\n";
    }
    out += "   +" + std::string(kMapCols - 1, '-') + "  x: 0 .. 20 m\n";

    char line[160];
    std::snprintf(line, sizeof(line), "scenario %s   step %03lld   moves %lld",
                  s.preset().id.c_str(), static_cast<long long>(s.steps_done()),
                  static_cast<long long>(s.moves()));
    out += fit(line, 79) + "\n";
    std::snprintf(line, sizeof(line), "robot (%.1f,%.1f)  zone %s  target (%.1f,%.1f)",
                  s.robot().x, s.robot().y, s.zone_name().c_str(),
                  s.destination().x, s.destination().y);
    out += fit(line, 79) + "\n";
    out += fit("verdict " + s.last_verdict() + "  reasons " + join(s.last_reasons()), 79) + "\n";
    const int latched = s.agent_latched();
    out += std::string("agent latch: ") +
           (latched == 1 ? "LATCHED (press c)" : latched == 0 ? "clear" : "unknown") + "\n";
    if (s.site_stop() == 1) out += kSiteStopBanner;
    out += fit("event: " + (s.last_event().empty() ? std::string("-") : s.last_event()), 79) + "\n";
    if (info.show_keys) {
        out += "keys: p person  o obstacle  s stale frame  e e-stop  c reset  q quit\n";
        out += "      x SITE-WIDE STOP (every robot)  z clear site-wide STOP (operator)\n";
    }
    return out;
}

std::string render_multi_frame(const MultiDriveSession& s, const FrameInfo& info) {
    std::vector<std::string> grid(kMapRows, std::string(kMapCols, ' '));
    for (int r = 0; r < kMapRows; ++r) {
        for (int c = 0; c < kMapCols; ++c) grid[r][c] = zone_fill(s.map(), c, r);
    }
    auto put = [&](const zg::geometry::Point2D& p, char ch) {
        grid[row_of(p.y)][col_of(p.x)] = ch;
    };
    for (std::size_t i = 0; i < s.robot_count(); ++i) put(s.robot(i).destination(), 'T');
    for (const auto& a : s.robot(0).actors()) {
        if (!a.active) continue;
        put(a.position, a.detection_class == zg::domain::DetectionClass::PERSON ? 'P' : 'X');
    }
    for (std::size_t i = 0; i < s.robot_count(); ++i) {
        put(s.robot(i).robot(), static_cast<char>('1' + (i % 9)));
    }
    std::string out;
    out += "ZuriGen zg-drive   SIMULATION ONLY   several robots\n";
    for (int r = kMapRows - 1; r >= 0; --r) {
        char label[8];
        std::snprintf(label, sizeof(label), "%2d ", r);
        out += label;
        out += grid[r];
        out += "\n";
    }
    out += "   +" + std::string(kMapCols - 1, '-') + "  x: 0 .. 20 m\n";
    char line[200];
    std::snprintf(line, sizeof(line), "scenario %s   step %03lld   moves %lld   arrived %zu/%zu",
                  s.preset().id.c_str(), static_cast<long long>(s.steps_done()),
                  static_cast<long long>(s.moves()), s.arrived(), s.robot_count());
    out += fit(line, 79) + "\n";
    for (std::size_t i = 0; i < s.robot_count(); ++i) {
        const DriveSession& d = s.robot(i);
        const char* state = d.agent_latched() == 1 ? "LATCHED" : "";
        std::snprintf(line, sizeof(line), "%zu %s (%.1f,%.1f) %s %s %s",
                      i + 1, d.robot_id().c_str(), d.robot().x, d.robot().y,
                      d.reached_destination() ? "ARRIVED" : d.last_verdict().c_str(),
                      join(d.last_reasons()).c_str(), state);
        out += fit(line, 79) + "\n";
    }

    if (s.site_stop() == 1) out += kSiteStopBanner;
    out += fit("event: " + (s.last_event().empty() ? std::string("-") : s.last_event()), 79) + "\n";
    if (info.show_keys) {
        out += "keys: p person  o obstacle  s stale frame  e e-stop  c reset  q quit\n";
        out += "      x SITE-WIDE STOP (every robot)  z clear site-wide STOP (operator)\n";
    }
    return out;
}

}  // namespace zg::drive
