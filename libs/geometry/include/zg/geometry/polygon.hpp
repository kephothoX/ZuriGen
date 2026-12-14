#pragma once

#include "zg/geometry/point.hpp"

#include <vector>

namespace zg::geometry {

/// A simple closed polygon defined by an ordered list of vertices.
///
/// Winding order is not mandated; algorithms use the ray-casting and
/// cross-product methods which are winding-independent for simple polygons.
struct Polygon {
    std::vector<Point2D> vertices;  ///< at least 3

    /// Returns true iff:
    ///  - there are at least 3 vertices;
    ///  - all vertices are finite;
    ///  - no two consecutive vertices are identical (degenerate edge);
    ///  - the polygon is not self-intersecting.
    [[nodiscard]] bool is_valid() const;

    /// Returns true iff any two non-adjacent edges of the polygon cross.
    /// A polygon with fewer than 4 vertices cannot be self-intersecting.
    [[nodiscard]] bool is_self_intersecting() const;
};

/// Point-in-polygon test using the ray-casting algorithm.
/// Points on the boundary are considered inside (returns true).
///
/// FR-004: boundary contact counts as intersection.
[[nodiscard]] bool point_in_polygon(const Point2D& p, const Polygon& poly);

} // namespace zg::geometry
