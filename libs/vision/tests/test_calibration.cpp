// Calibration: the documented image->map transform.
#include "zg/vision/calibration.hpp"

#include <gtest/gtest.h>

#include <cmath>

using zg::vision::load_calibration;
using zg::vision::parse_calibration;

namespace {

const std::string kCalibrationPath = std::string(ZG_SOURCE_DIR) + "/config/vision/corridor-camera.json";

std::string make_json(const std::string& homography, const std::string& region = "[0, 5, 20, 10]") {
    return R"({"schema_version":"1.0","camera_id":"cam","image_width":400,"image_height":100,)"
           R"("homography_image_to_map":)" + homography + R"(,"valid_map_region":)" + region + "}";
}

const std::string kGoodH = "[0.05,0,0, 0,-0.05,10, 0,0,1]";

}  // namespace

TEST(Calibration, SuppliedFileLoads) {
    std::string error;
    const auto cal = load_calibration(kCalibrationPath, &error);
    ASSERT_TRUE(cal.has_value()) << error;
    EXPECT_EQ(cal->camera_id, "corridor-cam-synthetic");
    EXPECT_EQ(cal->image_width, 400);
    EXPECT_EQ(cal->image_height, 100);
}

TEST(Calibration, MapsImageCornersAndCentreToCorridor) {
    const auto cal = load_calibration(kCalibrationPath);
    ASSERT_TRUE(cal.has_value());

    const auto top_left = cal->image_to_map(0, 0);          // north-west corner
    ASSERT_TRUE(top_left);
    EXPECT_NEAR(top_left->x, 0.0, 1e-9);
    EXPECT_NEAR(top_left->y, 10.0, 1e-9);

    const auto bottom_right = cal->image_to_map(400, 100);  // south-east corner
    ASSERT_TRUE(bottom_right);
    EXPECT_NEAR(bottom_right->x, 20.0, 1e-9);
    EXPECT_NEAR(bottom_right->y, 5.0, 1e-9);

    const auto path_point = cal->image_to_map(240, 50);     // on the robot's path
    ASSERT_TRUE(path_point);
    EXPECT_NEAR(path_point->x, 12.0, 1e-9);
    EXPECT_NEAR(path_point->y, 7.5, 1e-9);
}

TEST(Calibration, RefusesPointsOutsideImage) {
    const auto cal = load_calibration(kCalibrationPath);
    ASSERT_TRUE(cal.has_value());
    EXPECT_FALSE(cal->image_to_map(-1, 50));
    EXPECT_FALSE(cal->image_to_map(401, 50));
    EXPECT_FALSE(cal->image_to_map(10, 100.5));
    EXPECT_FALSE(cal->image_to_map(std::nan(""), 10));
}

TEST(Calibration, RefusesPointsOutsideVerifiedRegion) {
    // Region narrowed to x 0..10: the right half of the image is not trusted.
    const auto cal = parse_calibration(make_json(kGoodH, "[0, 5, 10, 10]"));
    ASSERT_TRUE(cal.has_value());
    EXPECT_TRUE(cal->image_to_map(100, 50));
    EXPECT_FALSE(cal->image_to_map(300, 50));
}

TEST(Calibration, RejectsMalformedFiles) {
    std::string error;
    EXPECT_FALSE(parse_calibration(make_json("[1,0,0, 0,1,0, 0,0,0]"), &error)) << "singular H";
    EXPECT_FALSE(parse_calibration(make_json("[0.05,0,0, 0,-0.05,10, 0,0]"), &error)) << "8 values";
    EXPECT_FALSE(parse_calibration(make_json("[0.05,0,0, 0,-0.05,10, 0,0,1,7]"), &error)) << "10 values";
    EXPECT_FALSE(parse_calibration(make_json(kGoodH, "[0, 5, 0, 10]"), &error)) << "empty region";
    EXPECT_FALSE(parse_calibration("{}", &error));
    EXPECT_FALSE(error.empty());

    std::string wrong_schema = make_json(kGoodH);
    wrong_schema.replace(wrong_schema.find("1.0"), 3, "2.0");
    EXPECT_FALSE(parse_calibration(wrong_schema));

    EXPECT_FALSE(load_calibration("does-not-exist.json", &error));
}
