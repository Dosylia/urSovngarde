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
//! How long a rider must have been off its seat before the leader's game takes it over.
constexpr std::chrono::seconds kOffSeatBeforeClaim{2};

/**
 * Check whether an NPC rides: it is seated or on a horse, or on its way in or out, and its owner's game moves it or has moved it since it got on.
 * Taken over then, it loses its seat.
 * A cart that has stopped still carries its riders: one taken over on it climbs out from where this game has it, through the middle of the cart.
 * An NPC on a seat that never moved, a chair or a bed, does not ride and stays seated when it is taken over.
 *
 * @param aHasRidden Whether it was found riding before, and has not been off its seat for kOffSeatBeforeClaim since.
 * @param aSitSleepState The NPC's sit and sleep state here: kOnItsFeet, or any other.
 * @param aOnHorse Whether its animation rides a horse.
 * @param aOwnerSpeed How fast its owner's game reports it moving, in game units per second; 0 when not known.
 * @return True while it is seated on something that moves or has moved.
 */
[[nodiscard]] inline bool IsRiding(const bool aHasRidden, const uint32_t aSitSleepState, const bool aOnHorse, const float aOwnerSpeed) noexcept
{
    const bool cSeated = aSitSleepState != kOnItsFeet || aOnHorse;
    return cSeated && (aHasRidden || aOwnerSpeed > kMovingSeatSpeed);
}
} // namespace RiderClaimRule
