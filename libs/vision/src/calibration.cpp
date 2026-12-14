// ---------------------------------------------------------------------------
// libs/vision/src/calibration.cpp
// ---------------------------------------------------------------------------
#include "zg/vision/calibration.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace zg::vision {

namespace {

constexpr double kEpsilon = 1e-12;

void set_error(std::string* error, const std::string& message) {
    if (error != nullptr) *error = message;
}

// The calibration file is small and has a fixed shape, so a few targeted
// lookups are clearer (and easier to audit) than a general JSON parser.

/// Position just after `"key":` (and any spaces), or npos.
std::size_t value_start(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos) return std::string::npos;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::string::npos;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    return pos;
}

std::optional<double> read_number(const std::string& json, std::size_t& pos) {
    const char* begin = json.c_str() + pos;
    char*       end   = nullptr;
    const double value = std::strtod(begin, &end);
    if (end == begin || !std::isfinite(value)) return std::nullopt;
    pos += static_cast<std::size_t>(end - begin);
    return value;
}

std::optional<double> number_field(const std::string& json, const std::string& key) {
    std::size_t pos = value_start(json, key);
    if (pos == std::string::npos) return std::nullopt;
    return read_number(json, pos);
}

std::optional<std::string> string_field(const std::string& json, const std::string& key) {
    std::size_t pos = value_start(json, key);
    if (pos == std::string::npos || json[pos] != '"') return std::nullopt;
    const std::size_t close = json.find('"', pos + 1);
    if (close == std::string::npos) return std::nullopt;
    return json.substr(pos + 1, close - pos - 1);
}

/// Reads exactly N numbers from a JSON array value.
template <std::size_t N>
std::optional<std::array<double, N>> number_array_field(const std::string& json,
                                                        const std::string& key) {
    std::size_t pos = value_start(json, key);
    if (pos == std::string::npos || json[pos] != '[') return std::nullopt;
    ++pos;
    std::array<double, N> out{};
    for (std::size_t i = 0; i < N; ++i) {
        while (pos < json.size() && (std::isspace(static_cast<unsigned char>(json[pos])) ||
                                     json[pos] == ',')) {
            ++pos;
        }
        const auto value = read_number(json, pos);
        if (!value) return std::nullopt;
        out[i] = *value;
    }
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (pos >= json.size() || json[pos] != ']') return std::nullopt;   // too many values
    return out;
}

double determinant(const std::array<double, 9>& h) {
    return h[0] * (h[4] * h[8] - h[5] * h[7]) -
           h[1] * (h[3] * h[8] - h[5] * h[6]) +
           h[2] * (h[3] * h[7] - h[4] * h[6]);
}

}  // namespace

// ---------------------------------------------------------------------------

bool Calibration::is_valid() const {
    if (camera_id.empty() || image_width <= 0 || image_height <= 0) return false;
    for (double value : homography) {
        if (!std::isfinite(value)) return false;
    }
    if (std::abs(determinant(homography)) < kEpsilon) return false;
    const MapRegion& r = valid_region;
    const bool finite = std::isfinite(r.min_x) && std::isfinite(r.min_y) &&
                        std::isfinite(r.max_x) && std::isfinite(r.max_y);
    return finite && r.max_x > r.min_x && r.max_y > r.min_y;
}

std::optional<zg::geometry::Point2D> Calibration::image_to_map(double u, double v) const {
    if (!std::isfinite(u) || !std::isfinite(v)) return std::nullopt;
    if (u < 0.0 || v < 0.0 || u > image_width || v > image_height) return std::nullopt;

    const auto& h = homography;
    const double x = h[0] * u + h[1] * v + h[2];
    const double y = h[3] * u + h[4] * v + h[5];
    const double w = h[6] * u + h[7] * v + h[8];
    if (std::abs(w) < kEpsilon) return std::nullopt;

    const zg::geometry::Point2D p{x / w, y / w};
    const MapRegion& r = valid_region;
    if (p.x < r.min_x || p.x > r.max_x || p.y < r.min_y || p.y > r.max_y) {
        return std::nullopt;   // outside the area the calibration was verified for
    }
    return p;
}

std::optional<Calibration> parse_calibration(const std::string& json, std::string* error) {
    const auto schema = string_field(json, "schema_version");
    if (!schema || *schema != "1.0") {
        set_error(error, "schema_version must be \"1.0\"");
        return std::nullopt;
    }

    Calibration cal;
    const auto camera = string_field(json, "camera_id");
    const auto width  = number_field(json, "image_width");
    const auto height = number_field(json, "image_height");
    const auto matrix = number_array_field<9>(json, "homography_image_to_map");
    const auto region = number_array_field<4>(json, "valid_map_region");
    if (!camera || !width || !height || !matrix || !region) {
        set_error(error, "missing or malformed field (camera_id, image_width, image_height, "
                         "homography_image_to_map[9], valid_map_region[4])");
        return std::nullopt;
    }

    cal.camera_id    = *camera;
    cal.image_width  = static_cast<int>(*width);
    cal.image_height = static_cast<int>(*height);
    cal.homography   = *matrix;
    cal.valid_region = MapRegion{(*region)[0], (*region)[1], (*region)[2], (*region)[3]};

    if (!cal.is_valid()) {
        set_error(error, "calibration values are invalid (size, finiteness, singular "
                         "homography or empty region)");
        return std::nullopt;
    }
    return cal;
}

std::optional<Calibration> load_calibration(const std::string& path, std::string* error) {
    std::ifstream file(path);
    if (!file) {
        set_error(error, "cannot open " + path);
        return std::nullopt;
    }
    std::ostringstream text;
    text << file.rdbuf();
    return parse_calibration(text.str(), error);
}

}  // namespace zg::vision
