#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <optional>

/**
 * Where an arm's joints go so that its hand lands on a target: two-bone inverse kinematics on positions alone.
 * Pure, so the unit tests try it on any arm (Code/tests/arm_reach.cpp).
 */
namespace ArmReach
{
/**
 * Where a bent arm's elbow and wrist belong.
 */
struct Bend
{
    glm::vec3 Elbow;
    glm::vec3 Wrist;
};

/**
 * Bend an arm so that its wrist lands on a target, keeping its bones' lengths and the elbow on the side it already bends to.
 * A target beyond the arm's reach, or nearer than it can fold, is met as far as the arm goes, on the line from the shoulder.
 *
 * @param acShoulder The shoulder, where it stays.
 * @param acElbow The elbow as posed.
 * @param acWrist The wrist as posed.
 * @param acTarget Where the wrist should be.
 * @param acDown The body's own downwards, which a straight arm bends to, as an elbow does.
 * @return Where elbow and wrist belong; nothing for a bad read: a number that is not one, a bone or a reach under 1 unit,
 *         a target further than two arm lengths, or no plane to bend in.
 */
[[nodiscard]] inline std::optional<Bend> Solve(const glm::vec3& acShoulder, const glm::vec3& acElbow, const glm::vec3& acWrist, const glm::vec3& acTarget,
                                               const glm::vec3& acDown) noexcept
{
    const float cUpper = glm::distance(acShoulder, acElbow);
    const float cFore = glm::distance(acElbow, acWrist);
    const glm::vec3 cToTarget = acTarget - acShoulder;
    const float cReach = glm::length(cToTarget);
    if (!std::isfinite(cReach) || !(cUpper >= 1.f) || !(cFore >= 1.f) || cReach < 1.f || cReach > 2.f * (cUpper + cFore))
        return std::nullopt;

    const float cClamped = glm::clamp(cReach, std::fabs(cUpper - cFore) + 0.5f, cUpper + cFore - 0.5f);
    const glm::vec3 cAlong = cToTarget / cReach;

    // The plane the arm bends in, from how it bends now.
    glm::vec3 normal = glm::cross(acElbow - acShoulder, acWrist - acShoulder);
    if (glm::dot(normal, normal) < 1e-4f)
        normal = glm::cross(cAlong, acDown);
    if (glm::dot(normal, normal) < 1e-6f)
        return std::nullopt;
    glm::vec3 side = glm::normalize(glm::cross(glm::normalize(normal), cAlong));
    if (glm::dot(acElbow - acShoulder, side) < 0.f)
        side = -side;

    const float cCosine = glm::clamp((cUpper * cUpper + cClamped * cClamped - cFore * cFore) / (2.f * cUpper * cClamped), -1.f, 1.f);
    const float cSine = std::sqrt(std::max(0.f, 1.f - cCosine * cCosine));
    return Bend{acShoulder + cUpper * (cCosine * cAlong + cSine * side), acShoulder + cClamped * cAlong};
}
} // namespace ArmReach
