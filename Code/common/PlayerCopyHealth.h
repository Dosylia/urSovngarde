#pragma once

#include <algorithm>

/**
 * The least health a player's copy is given in another game.
 * One at 1 health goes down on the next hit and stops being drawn, while only its player's own game decides when it does.
 */
namespace PlayerCopyHealth
{
//! In points, whatever its most is.
constexpr float kLeastHealth = 25.f;
//! As a share of its most, when the copy is made.
constexpr float kLeastShareAtStart = 0.25f;

/**
 * Work out the least health a copy starts with.
 *
 * @param aMost The most health its player can have; 0 or less when unknown.
 * @return The health, in points.
 */
constexpr float LeastAtStart(const float aMost) noexcept
{
    return std::max(kLeastHealth, aMost * kLeastShareAtStart);
}
} // namespace PlayerCopyHealth
