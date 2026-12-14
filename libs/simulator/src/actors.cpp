#include "zg/simulator/actors.hpp"

#include <algorithm>
#include <string>

namespace zg::simulator {

// ── SimActor ─────────────────────────────────────────────────────────────────

void SimActor::tick(int64_t delta_ns) {
    if (!active) return;
    // Deterministic Euler integration: position += velocity * delta_ns
    position.x += velocity.x * static_cast<double>(delta_ns);
    position.y += velocity.y * static_cast<double>(delta_ns);
}

// ── ActorManager ─────────────────────────────────────────────────────────────

void ActorManager::add_actor(SimActor actor) {
    actors_.push_back(std::move(actor));
}

void ActorManager::remove_actor(const std::string& actor_id) {
    actors_.erase(
        std::remove_if(actors_.begin(), actors_.end(),
                       [&actor_id](const SimActor& a) {
                           return a.actor_id == actor_id;
                       }),
        actors_.end());
}

void ActorManager::tick_all(int64_t delta_ns) {
    for (auto& a : actors_) {
        a.tick(delta_ns);
    }
}

const std::vector<SimActor>& ActorManager::actors() const {
    return actors_;
}

zg::domain::Observation ActorManager::build_observation(
    int64_t monotonic_ns,
    int64_t sequence) const
{
    zg::domain::Observation obs;
    // Deterministic ID: "obs-<sequence>"
    obs.observation_id      = { "obs-" + std::to_string(sequence) };
    obs.source              = zg::domain::ObservationSource::SIMULATOR;
    obs.capture_timestamp_ns = monotonic_ns;
    obs.frame_sequence      = sequence;
    obs.sensor_healthy      = true;
    obs.confidence          = 1.0;  // simulator source is fully trusted

    int64_t det_seq = 0;
    for (const auto& actor : actors_) {
        if (!actor.active) continue;

        zg::domain::Detection det;
        det.detection_id = { "det-" + std::to_string(sequence)
                             + "-" + std::to_string(det_seq++) };
        det.confidence   = 1.0;
        det.map_x_m      = actor.position.x;
        det.map_y_m      = actor.position.y;

        switch (actor.kind) {
            case ActorKind::PERSON:
                det.detection_class = zg::domain::DetectionClass::PERSON;
                break;
            case ActorKind::CART:
                det.detection_class = zg::domain::DetectionClass::CART;
                break;
            case ActorKind::STATIC_OBSTACLE:
                det.detection_class = zg::domain::DetectionClass::STATIC_OBSTACLE;
                break;
        }
        obs.detections.push_back(std::move(det));
    }

    return obs;
}

}  // namespace zg::simulator
