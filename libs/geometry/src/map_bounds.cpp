#include "zg/geometry/map_bounds.hpp"

#include <cmath>

namespace zg::geometry {

bool MapBounds::is_valid() const noexcept {
    return std::isfinite(min_x) && std::isfinite(min_y)
        && std::isfinite(max_x) && std::isfinite(max_y)
        && min_x < max_x
        && min_y < max_y;
}

bool MapBounds::contains(const Point2D& p) const noexcept {
    return p.is_finite()
        && p.x >= min_x && p.x <= max_x
        && p.y >= min_y && p.y <= max_y;
}

bool MapBounds::segment_within_bounds(const Segment& seg) const noexcept {
    return contains(seg.start) && contains(seg.end);
}

} // namespace zg::geometry
