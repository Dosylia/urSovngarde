#pragma once

#include <chrono>
#include <cstdint>

//! When the party leader's game may take over an NPC that sits on something its owner's game moves: a cart's seat, a horse's saddle.
//! Pure, so the unit tests check it (Code/tests/rider_claim.cpp).
namespace RiderClaimRule
{
//! The sit and sleep state of an NPC on its feet; any other is seated, asleep, or on the way in or out.
constexpr uint32_t kOnItsFeet = 0;
//! Above this speed at its owner, in game units per second, a seated NPC's seat is moving; one on a seat that stands still reports none.
constexpr float kMovingSeatSpeed = 50.f;
//! How long a rider must have been still, or off its seat, before the leader's game takes it over: a cart that halts for a moment is still on its way.
constexpr std::chrono::seconds kStillBeforeClaim{2};

/**
 * Check whether an NPC rides: it is seated or on a horse, or on its way in or out, while its owner's game moves it.
 * Taken over then, it loses its seat; taken over on a seat that stands still, it stays seated.
 *
 * @param aSitSleepState The NPC's sit and sleep state here: kOnItsFeet, or any other.
 * @param aOnHorse Whether its animation rides a horse.
 * @param aOwnerSpeed How fast its owner's game reports it moving, in game units per second; 0 when not known.
 * @return True while it is seated on something that moves.
 */
[[nodiscard]] inline bool IsRiding(const uint32_t aSitSleepState, const bool aOnHorse, const float aOwnerSpeed) noexcept
{
    const bool cSeated = aSitSleepState != kOnItsFeet || aOnHorse;
    return cSeated && aOwnerSpeed > kMovingSeatSpeed;
}
} // namespace RiderClaimRule
