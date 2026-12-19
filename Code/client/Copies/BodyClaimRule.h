#pragma once

#include <chrono>

//! When this game asks for a dead body another game runs, because this player moves it here: by hand, or with a drawn blade.
//! Only the game that runs a body sends where it lies, so a body this player moves stays unseen by the others until this game runs it.
//! Pure, so the unit tests check it (Code/tests/body_claim.cpp).
namespace BodyClaimRule
{
//! A hand this near any node of a moving body holds it, in units.
constexpr float kHandReach = 40.f;
//! A drawn blade this near any node of a body touches it, in units: the node lies under the skin the blade is on.
constexpr float kBladeReach = 25.f;
//! A blade that touched the body this long before its motion was first seen still counts: the motion is sampled ten times a second.
constexpr std::chrono::milliseconds kBladeLead{300};
//! How long a body must have lain still before a blade's touch counts: a body falling from the blow that killed it falls along the blade.
constexpr std::chrono::milliseconds kRestBeforeBlade{1000};

/**
 * Check whether this player moves a body that is moving here.
 * A hand on it counts at once; a blade only on a body that lay still before it moved, and that no other player's hand holds.
 * A hand holding the body wins over a blade poking it: otherwise the body would go to this game at a poke and back at the other player's next pull.
 *
 * @param aNearestHand How near this player's nearer hand is to the body now, in units.
 * @param aNearestOtherHand How near the nearest hand of another player's copy is to the body now, in units.
 * @param aBladeNearAt When one of this player's drawn blades was last within kBladeReach of the body; the clock's zero when never.
 * @param aMovingSince When the body's motion was first seen.
 * @param aRestedFor How long the body lay still before that.
 * @return True when this game should ask for the body.
 */
[[nodiscard]] inline bool IsMovedByThisPlayer(const float aNearestHand, const float aNearestOtherHand, const std::chrono::steady_clock::time_point aBladeNearAt,
                                              const std::chrono::steady_clock::time_point aMovingSince, const std::chrono::milliseconds aRestedFor) noexcept
{
    if (aNearestHand <= kHandReach)
        return true;
    const bool cBladeOnIt = aBladeNearAt != std::chrono::steady_clock::time_point{} && aBladeNearAt + kBladeLead >= aMovingSince;
    return cBladeOnIt && aRestedFor >= kRestBeforeBlade && aNearestOtherHand > kHandReach;
}
} // namespace BodyClaimRule
