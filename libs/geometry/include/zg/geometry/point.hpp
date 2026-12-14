#pragma once

#include <cmath>

namespace zg::geometry {

/// A 2-D point in map-space metres.
struct Point2D {
    double x{0.0};
    double y{0.0};

    /// Returns true iff both components are finite (not NaN, not Inf).
    [[nodiscard]] bool is_finite() const noexcept {
        return std::isfinite(x) && std::isfinite(y);
    }
};

/// Euclidean distance between two points.
/// Returns NaN if either point is non-finite.
[[nodiscard]] double distance(const Point2D& a, const Point2D& b);

} // namespace zg::geometry
