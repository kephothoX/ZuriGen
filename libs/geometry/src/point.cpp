#include "zg/geometry/point.hpp"

#include <cmath>

namespace zg::geometry {

double distance(const Point2D& a, const Point2D& b) {
    const double dx = a.x - b.x;
    const double dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

} // namespace zg::geometry
