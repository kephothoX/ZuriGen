#include "zg/geometry/segment.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace zg::geometry {

// ── Floating-point tolerance ───────────────────────────────────────────────
//
// FR-004 requires documented treatment of floating-point tolerances.
//
// kEps is used as the near-zero threshold for cross products.  A cross product
// whose absolute value is <= kEps is treated as zero (collinear/on-line).
// Value chosen: 1e-9.  At metre-scale hospital map coordinates (typically
// 0–100 m) with double precision this gives a lateral tolerance of roughly
// 1 nanometre, well below any sensor or localisation noise.
//
// segment_within_radius uses a clamped parameter t in [0, 1]; no epsilon is
// needed there because the clamp is exact integer arithmetic.

static constexpr double kEps = 1.0e-9;

// ── Internal helpers ───────────────────────────────────────────────────────

/// 2-D cross product of vectors (b–a) × (c–a).
static double cross2(const Point2D& a, const Point2D& b, const Point2D& c) noexcept {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

/// Returns true iff point p lies on the closed segment [a, b],
/// assuming p is known to be collinear with a and b.
static bool on_segment(const Point2D& a, const Point2D& b, const Point2D& p) noexcept {
    return std::min(a.x, b.x) <= p.x && p.x <= std::max(a.x, b.x)
        && std::min(a.y, b.y) <= p.y && p.y <= std::max(a.y, b.y);
}

// ── segments_intersect ─────────────────────────────────────────────────────
//
// General segment intersection using the orientation / cross-product method.
// See: Cormen et al., "Introduction to Algorithms", §33.1.
//
// Four cases are handled:
//  1. The general case: the two endpoints of each segment straddle the other
//     segment's supporting line (opposite orientation signs).
//  2. Collinear special cases: one endpoint lies on the other segment.
//
// Boundary contact counts as intersection per FR-004.

bool segments_intersect(const Segment& a, const Segment& b) {
    // Guard against non-finite inputs — return false rather than NaN/UB.
    if (!a.start.is_finite() || !a.end.is_finite()
     || !b.start.is_finite() || !b.end.is_finite()) {
        return false;
    }

    const double d1 = cross2(b.start, b.end, a.start);
    const double d2 = cross2(b.start, b.end, a.end);
    const double d3 = cross2(a.start, a.end, b.start);
    const double d4 = cross2(a.start, a.end, b.end);

    // General case: each pair of endpoints has opposite sign orientations.
    // Using kEps so near-boundary points are treated as on the boundary.
    const bool a_straddles_b = (d1 > kEps && d2 < -kEps) || (d1 < -kEps && d2 > kEps);
    const bool b_straddles_a = (d3 > kEps && d4 < -kEps) || (d3 < -kEps && d4 > kEps);
    if (a_straddles_b && b_straddles_a) {
        return true;
    }

    // Collinear / boundary cases
    if (std::abs(d1) <= kEps && on_segment(b.start, b.end, a.start)) return true;
    if (std::abs(d2) <= kEps && on_segment(b.start, b.end, a.end))   return true;
    if (std::abs(d3) <= kEps && on_segment(a.start, a.end, b.start)) return true;
    if (std::abs(d4) <= kEps && on_segment(a.start, a.end, b.end))   return true;

    return false;
}

// ── segment_intersects_polygon ─────────────────────────────────────────────

bool segment_intersects_polygon(const Segment& seg, const Polygon& poly) {
    if (poly.vertices.size() < 3) return false;

    // Check if either endpoint is inside (or on the boundary of) the polygon.
    if (point_in_polygon(seg.start, poly)) return true;
    if (point_in_polygon(seg.end,   poly)) return true;

    // Check if the segment crosses any polygon edge.
    const std::size_t n = poly.vertices.size();
    for (std::size_t i = 0; i < n; ++i) {
        const Segment edge{ poly.vertices[i], poly.vertices[(i + 1) % n] };
        if (segments_intersect(seg, edge)) return true;
    }
    return false;
}

// ── segment_within_radius ──────────────────────────────────────────────────
//
// Minimum distance from a point to a closed segment, then compare to radius.
//
// Parameterise the segment as P(t) = start + t*(end - start), t in [0,1].
// Project (center - start) onto (end - start) to find the closest t,
// then clamp to [0,1] and compute the distance.

bool segment_within_radius(const Segment& seg, const Point2D& center, double radius) {
    // Guard against non-finite inputs.
    if (!seg.start.is_finite() || !seg.end.is_finite()
     || !center.is_finite()    || !std::isfinite(radius)) {
        return false;
    }

    const double dx = seg.end.x - seg.start.x;
    const double dy = seg.end.y - seg.start.y;
    const double len_sq = dx * dx + dy * dy;

    double closest_x{};
    double closest_y{};

    if (len_sq <= kEps * kEps) {
        // Degenerate segment (zero length): closest point is the start point.
        closest_x = seg.start.x;
        closest_y = seg.start.y;
    } else {
        // t = dot(center - start, end - start) / |end - start|^2
        const double t_raw = ((center.x - seg.start.x) * dx
                            + (center.y - seg.start.y) * dy) / len_sq;
        const double t = std::clamp(t_raw, 0.0, 1.0);
        closest_x = seg.start.x + t * dx;
        closest_y = seg.start.y + t * dy;
    }

    const double cdx = center.x - closest_x;
    const double cdy = center.y - closest_y;
    return (cdx * cdx + cdy * cdy) <= radius * radius;
}

} // namespace zg::geometry
