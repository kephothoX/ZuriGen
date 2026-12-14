#include "zg/geometry/polygon.hpp"
#include "zg/geometry/segment.hpp"

#include <algorithm>
#include <cmath>

namespace zg::geometry {

// ── Floating-point tolerance ───────────────────────────────────────────────
// Same epsilon as segment.cpp (1e-9) used for collinearity tests.
static constexpr double kEps = 1.0e-9;

// ── Polygon::is_self_intersecting ──────────────────────────────────────────

bool Polygon::is_self_intersecting() const {
    const std::size_t n = vertices.size();
    if (n < 4) {
        // A triangle can never be self-intersecting.
        return false;
    }
    // O(n²) edge-pair test; acceptable for small polygons (map zones).
    for (std::size_t i = 0; i < n; ++i) {
        const Segment ei{ vertices[i], vertices[(i + 1) % n] };
        for (std::size_t j = i + 2; j < n; ++j) {
            // Skip adjacent edges (they share a vertex and always "touch").
            if (i == 0 && j == n - 1) continue;
            const Segment ej{ vertices[j], vertices[(j + 1) % n] };
            if (segments_intersect(ei, ej)) {
                return true;
            }
        }
    }
    return false;
}

// ── Polygon::is_valid ──────────────────────────────────────────────────────

bool Polygon::is_valid() const {
    if (vertices.size() < 3) return false;
    for (const auto& v : vertices) {
        if (!v.is_finite()) return false;
    }
    // No two consecutive vertices may be identical.
    const std::size_t n = vertices.size();
    for (std::size_t i = 0; i < n; ++i) {
        const auto& a = vertices[i];
        const auto& b = vertices[(i + 1) % n];
        if (std::abs(a.x - b.x) <= kEps && std::abs(a.y - b.y) <= kEps) {
            return false;  // degenerate (zero-length) edge
        }
    }
    if (is_self_intersecting()) return false;
    return true;
}

// ── point_in_polygon ───────────────────────────────────────────────────────
//
// Ray-casting algorithm (Jordan curve theorem).
// A horizontal ray is cast from p to +∞.  For each polygon edge, check
// whether the ray crosses it.  An odd number of crossings means inside.
//
// Boundary treatment (FR-004): a point exactly on an edge returns true.
// The on-edge check uses the same kEps collinearity epsilon.

bool point_in_polygon(const Point2D& p, const Polygon& poly) {
    if (!p.is_finite()) return false;

    const std::size_t n = poly.vertices.size();
    if (n < 3) return false;

    // On-boundary check: if p lies on any edge, return true immediately.
    for (std::size_t i = 0; i < n; ++i) {
        const Point2D& a = poly.vertices[i];
        const Point2D& b = poly.vertices[(i + 1) % n];
        // Cross product (b-a)×(p-a); if ~0, p is collinear with edge.
        const double cross = (b.x - a.x) * (p.y - a.y)
                           - (b.y - a.y) * (p.x - a.x);
        if (std::abs(cross) <= kEps) {
            // Collinear: check if p is between a and b.
            if (std::min(a.x, b.x) <= p.x && p.x <= std::max(a.x, b.x)
             && std::min(a.y, b.y) <= p.y && p.y <= std::max(a.y, b.y)) {
                return true;
            }
        }
    }

    // Ray-casting for strictly interior points.
    bool inside = false;
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
        const double xi = poly.vertices[i].x;
        const double yi = poly.vertices[i].y;
        const double xj = poly.vertices[j].x;
        const double yj = poly.vertices[j].y;

        // Does the edge cross the horizontal ray from p rightward?
        const bool crosses_y = (yi > p.y) != (yj > p.y);
        if (crosses_y) {
            // x-coordinate of edge at y = p.y
            const double x_intersect = xj + (p.y - yj) / (yi - yj) * (xi - xj);
            if (p.x < x_intersect) {
                inside = !inside;
            }
        }
    }
    return inside;
}

} // namespace zg::geometry
