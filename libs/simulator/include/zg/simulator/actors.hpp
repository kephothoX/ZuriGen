#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include "zg/domain/types.hpp"
#include "zg/geometry/point.hpp"

namespace zg::simulator {

enum class ActorKind { PERSON, CART, STATIC_OBSTACLE };

struct SimActor {
    std::string           actor_id;
    ActorKind             kind{ActorKind::PERSON};
    zg::geometry::Point2D position;
    // Deterministic movement: position changes by delta each tick
    zg::geometry::Point2D velocity;  // m/ns (effectively zero for static)
    bool                  active{true};

    void tick(int64_t delta_ns);
};

class ActorManager {
public:
    void add_actor(SimActor actor);
    void remove_actor(const std::string& actor_id);
    void tick_all(int64_t delta_ns);

    [[nodiscard]] const std::vector<SimActor>& actors() const;

    // Build Observation from current actor positions (deterministic).
    // Uses SIMULATOR source, supplied monotonic_ns as timestamp.
    [[nodiscard]] zg::domain::Observation build_observation(
        int64_t monotonic_ns,
        int64_t sequence) const;

private:
    std::vector<SimActor> actors_;
};

}  // namespace zg::simulator
