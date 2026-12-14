#pragma once

#include "zg/geometry/point.hpp"
#include "zg/geometry/segment.hpp"

namespace zg::geometry {

/// Axis-aligned bounding rectangle for the navigable map.
struct MapBounds {
    double min_x{0.0};
    double min_y{0.0};
    double max_x{0.0};
    double max_y{0.0};

    /// Returns true iff all values are finite and min_x < max_x, min_y < max_y.
    [[nodiscard]] bool is_valid() const noexcept;

    /// Returns true iff p is within (or on the boundary of) the rectangle.
    [[nodiscard]] bool contains(const Point2D& p) const noexcept;

    /// Returns true iff both endpoints of seg are within (or on) the bounds.
    [[nodiscard]] bool segment_within_bounds(const Segment& seg) const noexcept;
};

} // namespace zg::geometry
