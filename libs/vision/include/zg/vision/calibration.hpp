#pragma once
// ---------------------------------------------------------------------------
// zg/vision/calibration.hpp
//
// Image-to-map calibration for one fixed camera.
//
// Rule: image-space detections MUST NOT be treated as map positions
// without a documented calibration transform.  This type IS that transform:
// a 3x3 planar homography H such that
//
//     [x, y, w]^T = H * [u, v, 1]^T,   map point = (x / w, y / w)
//
// plus the image size it was derived for and the map region it is valid in.
// Anything outside either is refused (nullopt), never extrapolated.
//
// Portable C++ only (no image library), so it is unit-tested on every host build.
// ---------------------------------------------------------------------------

#include "zg/geometry/point.hpp"

#include <array>
#include <optional>
#include <string>

namespace zg::vision {

struct MapRegion {
    double min_x{0.0}, min_y{0.0}, max_x{0.0}, max_y{0.0};
};

struct Calibration {
    std::string           camera_id;
    int                   image_width{0};
    int                   image_height{0};
    std::array<double, 9> homography{};   ///< row-major, image -> map
    MapRegion             valid_region;

    /// Structural checks: positive image size, finite values, non-singular H,
    /// non-empty region.
    [[nodiscard]] bool is_valid() const;

    /// Map an image point (pixels, origin top-left) to map metres.
    /// Returns nullopt when the pixel is outside the image, the projection
    /// is degenerate, or the result falls outside valid_region.
    [[nodiscard]] std::optional<zg::geometry::Point2D> image_to_map(double u, double v) const;
};

/// Load a calibration from the JSON file format in config/vision/README.md.
/// On failure returns nullopt and, if `error` is non-null, a reason.
[[nodiscard]] std::optional<Calibration> load_calibration(const std::string& path,
                                                          std::string* error = nullptr);

/// Parse the same format from an in-memory string (used by tests).
[[nodiscard]] std::optional<Calibration> parse_calibration(const std::string& json,
                                                           std::string* error = nullptr);

}  // namespace zg::vision
