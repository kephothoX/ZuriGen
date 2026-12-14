// ---------------------------------------------------------------------------
// libs/vision/src/observation_builder.cpp
// ---------------------------------------------------------------------------
#include "zg/vision/observation_builder.hpp"

#include <algorithm>
#include <cmath>

namespace zg::vision {

namespace {

double clamp01(double value) {
    if (!std::isfinite(value)) return 0.0;
    return std::clamp(value, 0.0, 1.0);
}

bool blob_is_finite(const ImageBlob& b) {
    return std::isfinite(b.center_u) && std::isfinite(b.center_v) &&
           std::isfinite(b.width_px) && std::isfinite(b.height_px) &&
           std::isfinite(b.score);
}

}  // namespace

ObservationBuilder::ObservationBuilder(Calibration calibration)
    : calibration_(std::move(calibration)) {}

zg::domain::Observation ObservationBuilder::build(const FrameDetections& frame) const {
    zg::domain::Observation obs;
    obs.observation_id.value = calibration_.camera_id + "-f" + std::to_string(frame.frame_index);
    obs.source               = zg::domain::ObservationSource::OPENCV;
    obs.capture_timestamp_ns = frame.capture_timestamp_ns;
    obs.frame_sequence       = frame.frame_index;

    // Start pessimistic; upgrade only when every check passes.
    obs.sensor_healthy = false;
    obs.confidence     = 0.0;

    // ── Frame-level checks ─────────────────────────────────────────────────
    const bool size_matches = frame.frame_width == calibration_.image_width &&
                              frame.frame_height == calibration_.image_height;
    if (!frame.frame_ok || !size_matches || !std::isfinite(frame.occluded_fraction)) {
        return obs;   // camera unusable for this frame
    }
    if (frame.blobs.size() > kMaxBlobsPerFrame) {
        return obs;   // implausible clutter: do not trust any of it
    }

    // ── Detections: image pixels -> map metres ─────────────────────────────
    for (std::size_t i = 0; i < frame.blobs.size(); ++i) {
        const ImageBlob& blob = frame.blobs[i];
        if (!blob_is_finite(blob)) return obs;

        const auto position = calibration_.image_to_map(blob.center_u, blob.center_v);
        if (!position) {
            // We can see something but cannot say where it is, so the whole
            // observation is marked unreliable.  (The policy would also refuse
            // an unplaced detection with DETECTION_UNLOCALIZED; failing here
            // as well keeps the adapter safe on its own.)
            return obs;
        }

        zg::domain::Detection det;
        det.detection_id.value = obs.observation_id.value + "-d" + std::to_string(i);
        det.detection_class    = blob.detection_class;
        det.map_x_m            = position->x;
        det.map_y_m            = position->y;
        det.confidence         = clamp01(blob.score);
        obs.detections.push_back(std::move(det));
    }

    // ── Overall confidence: how much of the corridor we could actually see ─
    obs.sensor_healthy = true;
    obs.confidence     = clamp01(1.0 - frame.occluded_fraction);
    return obs;
}

}  // namespace zg::vision
