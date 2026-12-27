#pragma once

#include <glm/glm.hpp>

#include <cmath>

/**
 * Moving a kept world transform along with its root: what a copy's pose is in its own body's terms stays, wherever the game has since placed the body.
 */
namespace Rebase
{
/**
 * A world transform in glm's terms: the game's rotation, translation and uniform scale.
 */
struct Transform
{
    glm::mat3 Rotate{1.f};
    glm::vec3 Translate{0.f};
    float Scale = 1.f;
};

/**
 * Tell whether a transform can be carried and drawn: a finite place, a usable scale, and a rotation that is a real rotation.
 * A rotation read while another thread was writing it is a mix of two, with axes that are no longer one long or square to each other.
 *
 * @param acTransform The transform.
 * @return True when it is usable.
 */
inline bool IsUsable(const Transform& acTransform) noexcept
{
    // Float rounding leaves a clean rotation within a few millionths; a mixed one is off by far more.
    constexpr float cTolerance = 0.002f;
    if (!(acTransform.Scale > 0.0001f) || !(acTransform.Scale < 1000.f))
        return false;
    for (int i = 0; i < 3; ++i)
    {
        if (!(std::abs(acTransform.Translate[i]) < 1.0e7f))
            return false;
        if (!(std::abs(glm::length(acTransform.Rotate[i]) - 1.f) < cTolerance))
            return false;
        if (!(std::abs(glm::dot(acTransform.Rotate[i], acTransform.Rotate[(i + 1) % 3])) < cTolerance))
            return false;
    }
    return true;
}

/**
 * Take the rounding out of a rotation that is turned a little further every frame: its axes become one long and square to each other again.
 *
 * @param acRotation The rotation; a mirrored one stays mirrored.
 * @return The clean rotation; the same matrix when an axis is too short to be told from the others.
 */
inline glm::mat3 Straighten(const glm::mat3& acRotation) noexcept
{
    constexpr float cShortest = 0.1f;
    glm::mat3 clean = acRotation;
    for (int i = 0; i < 3; ++i)
    {
        for (int before = 0; before < i; ++before)
            clean[i] -= clean[before] * glm::dot(clean[before], clean[i]);
        const float cLength = glm::length(clean[i]);
        if (!(cLength > cShortest))
            return acRotation;
        clean[i] /= cLength;
    }
    return clean;
}

/**
 * Carry a transform taken while its root was at one place to the root's new place, keeping where it is relative to the root.
 *
 * @param acValue The transform as kept.
 * @param acFrom The root's world transform when it was kept.
 * @param acTo The root's world transform now.
 * @return The transform at the same place relative to the root now; the value itself when the kept root's scale is unusable.
 */
inline Transform Onto(const Transform& acValue, const Transform& acFrom, const Transform& acTo) noexcept
{
    if (!(acFrom.Scale > 0.0001f))
        return acValue;
    const glm::mat3 cFromInverse = glm::transpose(acFrom.Rotate);
    const glm::mat3 cRelativeRotate = cFromInverse * acValue.Rotate;
    const glm::vec3 cRelativeTranslate = cFromInverse * (acValue.Translate - acFrom.Translate) / acFrom.Scale;
    const float cRelativeScale = acValue.Scale / acFrom.Scale;

    Transform moved;
    moved.Rotate = acTo.Rotate * cRelativeRotate;
    moved.Translate = acTo.Translate + acTo.Rotate * (cRelativeTranslate * acTo.Scale);
    moved.Scale = acTo.Scale * cRelativeScale;
    return moved;
}
} // namespace Rebase
