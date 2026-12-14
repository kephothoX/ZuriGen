#pragma once
// ---------------------------------------------------------------------------
// zg/vision/observation_builder.hpp
//
// Turns what a detector saw in one frame (image space) into a normalized
// domain Observation (map space) that the policy can evaluate.
//
//   detector  ->  FrameDetections  ->  ObservationBuilder  ->  Observation
//   (any detector) (pixels, scores)    (calibration, rules)    (metres, [0,1])
//
// This stage is where "untrusted perception" is made conservative.  It
// never produces a command and has no access to the simulator; the result is
// only data for zg::policy.
//
// Fail-closed rules (each is unit-tested):
//   * frame not decoded / wrong size / non-finite values -> sensor unhealthy
//   * a detection that cannot be mapped through the calibration
//     (outside the verified region)                       -> sensor unhealthy
//   * too many blobs to be credible                       -> sensor unhealthy
//   * occlusion lowers the observation confidence:
//       confidence = 1 - occluded_fraction                -> policy compares
//                                                            with its minimum
//   * staleness is NOT decided here: the capture time is passed through and
//     the policy compares its age with max_observation_age_ms.
//
// An unhealthy sensor makes the policy answer INDETERMINATE
// (OBSERVATION_MISSING): an unreliable camera never yields "corridor clear".
// ---------------------------------------------------------------------------

#include "zg/domain/types.hpp"
#include "zg/vision/calibration.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace zg::vision {

/// One connected region a detector found, in image pixels.
struct ImageBlob {
    zg::domain::DetectionClass detection_class{zg::domain::DetectionClass::PERSON};
    double center_u{0.0};     ///< pixels from the left edge
    double center_v{0.0};     ///< pixels from the top edge
    double width_px{0.0};
    double height_px{0.0};
    double score{0.0};        ///< detector-specific quality in [0, 1]
};

/// Everything the detector produced for one frame.
struct FrameDetections {
    int64_t frame_index{0};
    int64_t capture_timestamp_ns{0};   ///< monotonic, same clock as the policy
    bool    frame_ok{false};           ///< decoded, expected size
    int     frame_width{0};
    int     frame_height{0};
    double  occluded_fraction{0.0};    ///< share of the view hidden, [0, 1]
    std::vector<ImageBlob> blobs;
};

class ObservationBuilder {
public:
    static constexpr std::size_t kMaxBlobsPerFrame = 32;

    explicit ObservationBuilder(Calibration calibration);

    /// Build the Observation for one frame.  Always returns an Observation;
    /// unreliable input is expressed through sensor_healthy / confidence.
    [[nodiscard]] zg::domain::Observation build(const FrameDetections& frame) const;

    [[nodiscard]] const Calibration& calibration() const { return calibration_; }

private:
    Calibration calibration_;
};

}  // namespace zg::vision
