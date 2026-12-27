#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

/**
 * When an NPC copy takes its owner's health, and which number it takes.
 * Its owner sends the health again every 3 s; the copy's own number is only the sum of the blows that reached it.
 * Plain values in and out, so the unit tests check it without a game (ActorValueService applies it).
 */
namespace CopyHealthCorrection
{
/** A gap of this many points or fewer is left: the blows on their way carry it, and deaths go that way. */
constexpr float kLeftPoints = 10.f;

/** Nor a gap within this share of the owner's health. */
constexpr float kLeftShare = 0.1f;

/** The share never leaves more than this many points, so a big creature's copy is still put right. */
constexpr float kLeftAtMost = 50.f;

/** For this long after a blow in this game, the copy is not raised: the owner's number may be from before that blow reached it. */
constexpr float kAfterHitSeconds = 1.5f;

/**
 * Work out the health a copy takes from its owner's number, if any.
 *
 * @param aCurrent The copy's health now.
 * @param aOwner The owner's health, as sent.
 * @param aFloor The lowest a living copy is set to: a number alone never kills a copy.
 * @param aSecondsSinceHitHere Seconds since a blow on the copy in this game; a large number when there was none.
 * @return The health to set; nothing when the gap is left.
 */
inline std::optional<float> Target(const float aCurrent, const float aOwner, const float aFloor, const float aSecondsSinceHitHere) noexcept
{
    const float cTarget = std::max(aOwner, aFloor);
    const float cGap = std::fabs(aCurrent - cTarget);
    const float cLeft = std::max(kLeftPoints, std::min(kLeftShare * std::fabs(aOwner), kLeftAtMost));
    if (!(cGap > cLeft))
        return std::nullopt;
    if (cTarget > aCurrent && aSecondsSinceHitHere < kAfterHitSeconds)
        return std::nullopt;
    return cTarget;
}
} // namespace CopyHealthCorrection
