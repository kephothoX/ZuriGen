// ObservationBuilder: image-space detections -> normalized, fail-closed Observations.
#include "zg/vision/observation_builder.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

using zg::domain::DetectionClass;
using zg::domain::ObservationSource;
using zg::vision::Calibration;
using zg::vision::FrameDetections;
using zg::vision::ImageBlob;
using zg::vision::ObservationBuilder;

namespace {

Calibration corridor_calibration() {
    Calibration cal;
    cal.camera_id    = "cam";
    cal.image_width  = 400;
    cal.image_height = 100;
    cal.homography   = {0.05, 0, 0, 0, -0.05, 10, 0, 0, 1};
    cal.valid_region = {0, 5, 20, 10};
    return cal;
}

FrameDetections healthy_frame() {
    FrameDetections f;
    f.frame_index          = 7;
    f.capture_timestamp_ns = 1'000'000'000;
    f.frame_ok             = true;
    f.frame_width          = 400;
    f.frame_height         = 100;
    return f;
}

ImageBlob person_at_pixel(double u, double v) {
    return ImageBlob{DetectionClass::PERSON, u, v, 12, 12, 0.8};
}

}  // namespace

TEST(ObservationBuilder, HealthyEmptyFrameIsAConfidentClearObservation) {
    const ObservationBuilder builder(corridor_calibration());
    const auto obs = builder.build(healthy_frame());

    EXPECT_TRUE(obs.sensor_healthy);
    EXPECT_DOUBLE_EQ(obs.confidence, 1.0);
    EXPECT_TRUE(obs.detections.empty());
    EXPECT_EQ(obs.source, ObservationSource::OPENCV);
    EXPECT_EQ(obs.capture_timestamp_ns, 1'000'000'000);   // passed through for the age check
    EXPECT_EQ(obs.frame_sequence, 7);
    EXPECT_EQ(obs.observation_id.value, "cam-f7");
}

TEST(ObservationBuilder, DetectionIsConvertedToMapMetres) {
    const ObservationBuilder builder(corridor_calibration());
    auto frame = healthy_frame();
    frame.blobs.push_back(person_at_pixel(240, 50));

    const auto obs = builder.build(frame);
    ASSERT_EQ(obs.detections.size(), 1u);
    const auto& det = obs.detections[0];
    EXPECT_EQ(det.detection_class, DetectionClass::PERSON);
    ASSERT_TRUE(det.map_x_m && det.map_y_m);
    EXPECT_NEAR(*det.map_x_m, 12.0, 1e-9);
    EXPECT_NEAR(*det.map_y_m, 7.5, 1e-9);
    EXPECT_DOUBLE_EQ(det.confidence, 0.8);
    EXPECT_EQ(det.detection_id.value, "cam-f7-d0");
}

TEST(ObservationBuilder, OcclusionLowersConfidence) {
    const ObservationBuilder builder(corridor_calibration());
    auto frame = healthy_frame();
    frame.occluded_fraction = 0.75;

    const auto obs = builder.build(frame);
    EXPECT_TRUE(obs.sensor_healthy);
    EXPECT_DOUBLE_EQ(obs.confidence, 0.25);   // policy minimum is 0.65 -> INDETERMINATE
}

TEST(ObservationBuilder, UndecodedFrameIsUnhealthy) {
    const ObservationBuilder builder(corridor_calibration());
    auto frame = healthy_frame();
    frame.frame_ok = false;

    const auto obs = builder.build(frame);
    EXPECT_FALSE(obs.sensor_healthy);
    EXPECT_DOUBLE_EQ(obs.confidence, 0.0);
}

TEST(ObservationBuilder, FrameOfWrongSizeIsUnhealthy) {
    const ObservationBuilder builder(corridor_calibration());
    auto frame = healthy_frame();
    frame.frame_width = 640;   // not the image the calibration was made for

    EXPECT_FALSE(builder.build(frame).sensor_healthy);
}

TEST(ObservationBuilder, UnmappableDetectionMakesWholeObservationUnhealthy) {
    // Only the left half of the view is calibrated.
    auto cal = corridor_calibration();
    cal.valid_region = {0, 5, 10, 10};
    const ObservationBuilder builder(cal);

    auto frame = healthy_frame();
    frame.blobs.push_back(person_at_pixel(350, 50));   // x = 17.5 m: outside region

    const auto obs = builder.build(frame);
    EXPECT_FALSE(obs.sensor_healthy) << "a person we cannot place must not be dropped silently";
    EXPECT_TRUE(obs.detections.empty());
}

TEST(ObservationBuilder, NonFiniteInputIsUnhealthy) {
    const ObservationBuilder builder(corridor_calibration());

    auto bad_blob = healthy_frame();
    bad_blob.blobs.push_back(person_at_pixel(std::nan(""), 50));
    EXPECT_FALSE(builder.build(bad_blob).sensor_healthy);

    auto bad_occlusion = healthy_frame();
    bad_occlusion.occluded_fraction = std::numeric_limits<double>::infinity();
    EXPECT_FALSE(builder.build(bad_occlusion).sensor_healthy);
}

TEST(ObservationBuilder, ImplausibleClutterIsUnhealthy) {
    const ObservationBuilder builder(corridor_calibration());
    auto frame = healthy_frame();
    for (std::size_t i = 0; i <= ObservationBuilder::kMaxBlobsPerFrame; ++i) {
        frame.blobs.push_back(person_at_pixel(10.0 + static_cast<double>(i), 50));
    }
    EXPECT_FALSE(builder.build(frame).sensor_healthy);
}

TEST(ObservationBuilder, ScoresAndOcclusionAreClampedToUnitInterval) {
    const ObservationBuilder builder(corridor_calibration());
    auto frame = healthy_frame();
    frame.occluded_fraction = -0.5;   // detector bug: must not raise confidence above 1
    auto blob = person_at_pixel(100, 50);
    blob.score = 3.0;
    frame.blobs.push_back(blob);

    const auto obs = builder.build(frame);
    EXPECT_DOUBLE_EQ(obs.confidence, 1.0);
    ASSERT_EQ(obs.detections.size(), 1u);
    EXPECT_DOUBLE_EQ(obs.detections[0].confidence, 1.0);
}
