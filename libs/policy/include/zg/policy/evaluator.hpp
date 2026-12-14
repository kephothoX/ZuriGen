#pragma once
#include <optional>
#include <string>
#include <vector>
#include "zg/domain/types.hpp"
#include "zg/policy/evaluation_context.hpp"

namespace zg::policy {

class PolicyEvaluator {
public:
    explicit PolicyEvaluator() = default;

    // Main evaluation entry point.
    // Returns a Decision with verdict, reason_codes, and plain_explanation.
    // DETERMINISTIC: same inputs => same outputs.
    [[nodiscard]] zg::domain::Decision evaluate(const EvaluationContext& ctx) const;

private:
    // Each method returns a Decision if this rule causes rejection,
    // or std::nullopt if the check passes.

    // Step 1: framing and expiry
    [[nodiscard]] std::optional<zg::domain::Decision> check_request_validity(
        const EvaluationContext& ctx) const;

    // Step 2: robot identity and state
    [[nodiscard]] std::optional<zg::domain::Decision> check_robot_state(
        const EvaluationContext& ctx) const;

    // Step 3: emergency, fault, paused
    [[nodiscard]] std::optional<zg::domain::Decision> check_emergency_and_fault(
        const EvaluationContext& ctx) const;

    // Step 4: mission existence, status, destination
    [[nodiscard]] std::optional<zg::domain::Decision> check_mission(
        const EvaluationContext& ctx) const;

    // Step 5: observation freshness and confidence
    [[nodiscard]] std::optional<zg::domain::Decision> check_observations(
        const EvaluationContext& ctx) const;

    // Step 6: map bounds and zone authorization
    [[nodiscard]] std::optional<zg::domain::Decision> check_map_and_zones(
        const EvaluationContext& ctx) const;

    // Step 7: restricted zone intersection
    [[nodiscard]] std::optional<zg::domain::Decision> check_restricted_zones(
        const EvaluationContext& ctx) const;

    // Step 8: person/obstacle in protective envelope
    [[nodiscard]] std::optional<zg::domain::Decision> check_protective_envelope(
        const EvaluationContext& ctx) const;

    // Step 9: speed threshold
    [[nodiscard]] std::optional<zg::domain::Decision> check_speed(
        const EvaluationContext& ctx) const;

    // Step 10: issue permit
    [[nodiscard]] zg::domain::Decision issue_permit(
        const EvaluationContext& ctx) const;

    // Build a rejection Decision, filling all required fields.
    [[nodiscard]] zg::domain::Decision make_rejection(
        const EvaluationContext& ctx,
        zg::domain::Verdict verdict,
        std::vector<zg::domain::ReasonCode> codes,
        std::string explanation) const;
};

}  // namespace zg::policy
