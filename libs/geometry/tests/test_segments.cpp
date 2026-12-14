#include "zg/geometry/segment.hpp"
#include "zg/geometry/polygon.hpp"

#include <gtest/gtest.h>
#include <limits>
#include <cmath>

using zg::geometry::Point2D;
using zg::geometry::Segment;
using zg::geometry::Polygon;
using zg::geometry::segments_intersect;
using zg::geometry::segment_intersects_polygon;
using zg::geometry::segment_within_radius;

static constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
static constexpr double kInf = std::numeric_limits<double>::infinity();

// ── Helper: build a unit square polygon [0,1] × [0,1] ─────────────────────

static Polygon make_unit_square() {
    return Polygon{ { {0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0} } };
}

// ═══════════════════════════════════════════════════════════════════════════
// segments_intersect
// ═══════════════════════════════════════════════════════════════════════════

TEST(SegmentsIntersect, CrossingSegments) {
    // X shape: (0,1)-(1,0) and (0,0)-(1,1)
    const Segment a{ {0.0, 1.0}, {1.0, 0.0} };
    const Segment b{ {0.0, 0.0}, {1.0, 1.0} };
    EXPECT_TRUE(segments_intersect(a, b));
}

TEST(SegmentsIntersect, ParallelNonTouching) {
    const Segment a{ {0.0, 0.0}, {1.0, 0.0} };
    const Segment b{ {0.0, 1.0}, {1.0, 1.0} };
    EXPECT_FALSE(segments_intersect(a, b));
}

TEST(SegmentsIntersect, CollinearNonOverlapping) {
    const Segment a{ {0.0, 0.0}, {1.0, 0.0} };
    const Segment b{ {2.0, 0.0}, {3.0, 0.0} };
    EXPECT_FALSE(segments_intersect(a, b));
}

TEST(SegmentsIntersect, CollinearOverlapping) {
    // Both segments share a portion of the x-axis.
    const Segment a{ {0.0, 0.0}, {2.0, 0.0} };
    const Segment b{ {1.0, 0.0}, {3.0, 0.0} };
    EXPECT_TRUE(segments_intersect(a, b));
}

// FR-004: boundary contact counts as intersection.
TEST(SegmentsIntersect, BoundaryTouchCountsAsIntersection) {
    // Segments share one endpoint.
    const Segment a{ {0.0, 0.0}, {1.0, 0.0} };
    const Segment b{ {1.0, 0.0}, {1.0, 1.0} };
    EXPECT_TRUE(segments_intersect(a, b));
}

TEST(SegmentsIntersect, TEndpointOnSegment) {
    // The end of b lies exactly on the interior of a.
    const Segment a{ {0.0, 0.0}, {4.0, 0.0} };
    const Segment b{ {2.0, 1.0}, {2.0, 0.0} };
    EXPECT_TRUE(segments_intersect(a, b));
}

TEST(SegmentsIntersect, NearMissDoesNotIntersect) {
    // Segments pass close but do not cross.
    const Segment a{ {0.0, 0.0}, {1.0, 0.0} };
    const Segment b{ {0.5, 0.1}, {0.5, 1.0} };
    EXPECT_FALSE(segments_intersect(a, b));
}

TEST(SegmentsIntersect, NanInputReturnsFalse) {
    const Segment a{ {kNaN, 0.0}, {1.0, 0.0} };
    const Segment b{ {0.0, 0.0}, {1.0, 1.0} };
    EXPECT_FALSE(segments_intersect(a, b));
}

TEST(SegmentsIntersect, InfInputReturnsFalse) {
    const Segment a{ {kInf, 0.0}, {1.0, 0.0} };
    const Segment b{ {0.0, 0.0}, {1.0, 1.0} };
    EXPECT_FALSE(segments_intersect(a, b));
}

// ═══════════════════════════════════════════════════════════════════════════
// segment_intersects_polygon
// ═══════════════════════════════════════════════════════════════════════════

TEST(SegmentIntersectsPolygon, SegmentFullyInside) {
    const Polygon sq = make_unit_square();
    const Segment seg{ {0.2, 0.2}, {0.8, 0.8} };
    EXPECT_TRUE(segment_intersects_polygon(seg, sq));
}

TEST(SegmentIntersectsPolygon, SegmentFullyOutside) {
    const Polygon sq = make_unit_square();
    const Segment seg{ {2.0, 2.0}, {3.0, 3.0} };
    EXPECT_FALSE(segment_intersects_polygon(seg, sq));
}

TEST(SegmentIntersectsPolygon, SegmentCrossesPolygon) {
    const Polygon sq = make_unit_square();
    // Goes from outside to outside but through the square.
    const Segment seg{ {-0.5, 0.5}, {1.5, 0.5} };
    EXPECT_TRUE(segment_intersects_polygon(seg, sq));
}

TEST(SegmentIntersectsPolygon, SegmentTouchesBoundary) {
    // FR-004: boundary touch counts.
    const Polygon sq = make_unit_square();
    const Segment seg{ {-1.0, 0.0}, {0.0, 0.0} };  // end is on corner
    EXPECT_TRUE(segment_intersects_polygon(seg, sq));
}

TEST(SegmentIntersectsPolygon, SegmentAlongOutsideEdge) {
    // A segment that is collinear with one edge but outside — does NOT touch.
    const Polygon sq = make_unit_square();
    const Segment seg{ {2.0, 0.0}, {3.0, 0.0} };
    EXPECT_FALSE(segment_intersects_polygon(seg, sq));
}

// ═══════════════════════════════════════════════════════════════════════════
// segment_within_radius
// ═══════════════════════════════════════════════════════════════════════════

TEST(SegmentWithinRadius, PointCloseToMiddleOfSegment) {
    // Segment along x-axis from 0 to 10; center at (5, 0.5); radius 1.0
    const Segment seg{ {0.0, 0.0}, {10.0, 0.0} };
    const Point2D center{5.0, 0.5};
    EXPECT_TRUE(segment_within_radius(seg, center, 1.0));
}

TEST(SegmentWithinRadius, PointFarFromSegment) {
    const Segment seg{ {0.0, 0.0}, {10.0, 0.0} };
    const Point2D center{5.0, 5.0};
    EXPECT_FALSE(segment_within_radius(seg, center, 1.0));
}

TEST(SegmentWithinRadius, PointCloseToEndpoint) {
    // Closest point is the endpoint (projection falls outside [0,1]).
    const Segment seg{ {0.0, 0.0}, {1.0, 0.0} };
    const Point2D center{1.5, 0.3};
    // Distance from center to end (1,0): sqrt(0.25+0.09) ≈ 0.583
    EXPECT_TRUE(segment_within_radius(seg, center, 0.6));
    EXPECT_FALSE(segment_within_radius(seg, center, 0.5));
}

TEST(SegmentWithinRadius, ExactBoundaryIsWithinRadius) {
    // Distance exactly equals radius.
    const Segment seg{ {0.0, 0.0}, {4.0, 0.0} };
    const Point2D center{2.0, 1.0};  // perpendicular distance = 1.0
    EXPECT_TRUE(segment_within_radius(seg, center, 1.0));
}

TEST(SegmentWithinRadius, DegenerateSegmentPointDistance) {
    // Zero-length segment; distance is from center to that single point.
    const Segment seg{ {3.0, 4.0}, {3.0, 4.0} };
    const Point2D center{0.0, 0.0};
    // Distance = 5.0
    EXPECT_TRUE(segment_within_radius(seg, center, 5.0));
    EXPECT_FALSE(segment_within_radius(seg, center, 4.9));
}

TEST(SegmentWithinRadius, NanInputReturnsFalse) {
    const Segment seg{ {kNaN, 0.0}, {1.0, 0.0} };
    const Point2D center{0.5, 0.0};
    EXPECT_FALSE(segment_within_radius(seg, center, 1.0));
}

TEST(SegmentWithinRadius, InfiniteRadiusReturnsFalse) {
    // Non-finite radius — guard returns false.
    const Segment seg{ {0.0, 0.0}, {1.0, 0.0} };
    const Point2D center{0.5, 0.0};
    EXPECT_FALSE(segment_within_radius(seg, center, kInf));
}
