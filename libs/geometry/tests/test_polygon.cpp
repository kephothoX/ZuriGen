#include "zg/geometry/polygon.hpp"

#include <gtest/gtest.h>
#include <limits>

using zg::geometry::Point2D;
using zg::geometry::Polygon;
using zg::geometry::point_in_polygon;

static constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// ── Helper polygons ────────────────────────────────────────────────────────

/// Unit square [0,1]×[0,1], counter-clockwise.
static Polygon make_unit_square() {
    return Polygon{ { {0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0} } };
}

/// A self-intersecting "bow-tie" quad.
///  (0,0)-(1,1) crosses (1,0)-(0,1).
static Polygon make_bowtie() {
    return Polygon{ { {0.0, 0.0}, {1.0, 1.0}, {1.0, 0.0}, {0.0, 1.0} } };
}

// ═══════════════════════════════════════════════════════════════════════════
// Polygon::is_valid
// ═══════════════════════════════════════════════════════════════════════════

TEST(PolygonIsValid, UnitSquareIsValid) {
    EXPECT_TRUE(make_unit_square().is_valid());
}

TEST(PolygonIsValid, TriangleIsValid) {
    const Polygon tri{ { {0.0, 0.0}, {1.0, 0.0}, {0.5, 1.0} } };
    EXPECT_TRUE(tri.is_valid());
}

TEST(PolygonIsValid, TwoVerticesIsInvalid) {
    const Polygon p{ { {0.0, 0.0}, {1.0, 0.0} } };
    EXPECT_FALSE(p.is_valid());
}

TEST(PolygonIsValid, OneVertexIsInvalid) {
    const Polygon p{ { {0.0, 0.0} } };
    EXPECT_FALSE(p.is_valid());
}

TEST(PolygonIsValid, EmptyIsInvalid) {
    const Polygon p{};
    EXPECT_FALSE(p.is_valid());
}

TEST(PolygonIsValid, NaNVertexIsInvalid) {
    Polygon p = make_unit_square();
    p.vertices[1].x = kNaN;
    EXPECT_FALSE(p.is_valid());
}

TEST(PolygonIsValid, DuplicateConsecutiveVerticesIsInvalid) {
    const Polygon p{ { {0.0, 0.0}, {0.0, 0.0}, {1.0, 0.0}, {0.5, 1.0} } };
    EXPECT_FALSE(p.is_valid());
}

TEST(PolygonIsValid, SelfIntersectingIsInvalid) {
    // Bow-tie polygon must fail is_valid().
    EXPECT_FALSE(make_bowtie().is_valid());
}

// ═══════════════════════════════════════════════════════════════════════════
// Polygon::is_self_intersecting
// ═══════════════════════════════════════════════════════════════════════════

TEST(PolygonIsSelfIntersecting, UnitSquareIsNotSelfIntersecting) {
    EXPECT_FALSE(make_unit_square().is_self_intersecting());
}

TEST(PolygonIsSelfIntersecting, TriangleIsNotSelfIntersecting) {
    const Polygon tri{ { {0.0, 0.0}, {1.0, 0.0}, {0.5, 1.0} } };
    EXPECT_FALSE(tri.is_self_intersecting());
}

TEST(PolygonIsSelfIntersecting, BowtieIsSelfIntersecting) {
    EXPECT_TRUE(make_bowtie().is_self_intersecting());
}

// ═══════════════════════════════════════════════════════════════════════════
// point_in_polygon
// ═══════════════════════════════════════════════════════════════════════════

TEST(PointInPolygon, PointInsideSquareReturnsTrue) {
    EXPECT_TRUE(point_in_polygon({0.5, 0.5}, make_unit_square()));
}

TEST(PointInPolygon, PointOutsideSquareReturnsFalse) {
    EXPECT_FALSE(point_in_polygon({2.0, 2.0}, make_unit_square()));
}

TEST(PointInPolygon, PointOutsideNegativeReturnsFalse) {
    EXPECT_FALSE(point_in_polygon({-0.5, 0.5}, make_unit_square()));
}

// FR-004: boundary contact counts as intersection → returns true.
TEST(PointInPolygon, PointOnEdgeReturnsTrue) {
    // On the bottom edge y=0, x=0.5
    EXPECT_TRUE(point_in_polygon({0.5, 0.0}, make_unit_square()));
}

TEST(PointInPolygon, PointOnCornerReturnsTrue) {
    EXPECT_TRUE(point_in_polygon({0.0, 0.0}, make_unit_square()));
}

TEST(PointInPolygon, PointOnTopEdgeReturnsTrue) {
    EXPECT_TRUE(point_in_polygon({0.5, 1.0}, make_unit_square()));
}

TEST(PointInPolygon, PointOnRightEdgeReturnsTrue) {
    EXPECT_TRUE(point_in_polygon({1.0, 0.5}, make_unit_square()));
}

TEST(PointInPolygon, NanPointReturnsFalse) {
    EXPECT_FALSE(point_in_polygon({kNaN, 0.5}, make_unit_square()));
}

TEST(PointInPolygon, PolygonFewerThanThreeVerticesReturnsFalse) {
    const Polygon degenerate{ { {0.0, 0.0}, {1.0, 0.0} } };
    EXPECT_FALSE(point_in_polygon({0.5, 0.0}, degenerate));
}

TEST(PointInPolygon, PointInsideTriangle) {
    const Polygon tri{ { {0.0, 0.0}, {4.0, 0.0}, {2.0, 4.0} } };
    EXPECT_TRUE(point_in_polygon({2.0, 1.0}, tri));
}

TEST(PointInPolygon, PointOutsideTriangle) {
    const Polygon tri{ { {0.0, 0.0}, {4.0, 0.0}, {2.0, 4.0} } };
    EXPECT_FALSE(point_in_polygon({3.5, 3.5}, tri));
}
