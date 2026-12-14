#pragma once

#include "zg/geometry/point.hpp"
#include "zg/geometry/polygon.hpp"

namespace zg::geometry {

/// A directed line segment from start to end.
struct Segment {
    Point2D start;
    Point2D end;
};

/// Returns true iff segments a and b intersect or touch.
///
/// Implementation uses the cross-product orientation test.
/// Collinear overlapping segments are considered intersecting.
/// A floating-point epsilon of 1e-9 is used for near-zero cross products to
/// decide collinearity; touching a boundary counts as intersecting.
///
/// Boundary contact counts as intersection (FR-004).
[[nodiscard]] bool segments_intersect(const Segment& a, const Segment& b);

/// Returns true iff the segment:
///  - has at least one endpoint inside the polygon, OR
///  - intersects or touches any edge of the polygon.
///
/// Boundary contact counts as intersection (FR-004).
[[nodiscard]] bool segment_intersects_polygon(const Segment& seg, const Polygon& poly);

/// Returns true iff the minimum distance from center to any point on the
/// closed segment [seg.start, seg.end] is <= radius.
///
/// Returns false for non-finite inputs rather than propagating NaN.
[[nodiscard]] bool segment_within_radius(const Segment&  seg,
                                         const Point2D&  center,
                                         double          radius);

} // namespace zg::geometry
