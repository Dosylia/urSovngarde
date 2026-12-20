#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

//! When the party leader's game may take over an NPC that sits on something its owner's game moves (a cart's seat, a horse's saddle), or a horse that draws a cart.
//! Pure, so the unit tests check it (Code/tests/rider_claim.cpp).
namespace RiderClaimRule
{
//! The sit and sleep state of an NPC on its feet; any other is seated, asleep, or on the way in or out.
constexpr uint32_t kOnItsFeet = 0;
//! Above this speed at its owner, in game units per second, a seated NPC's seat or a cart horse is moving; one that stands still reports none.
constexpr float kMovingSpeed = 50.f;
//! How long a rider must have been off its seat, or a cart horse must have stood, before the leader's game takes it over.
constexpr std::chrono::seconds kOffSeatBeforeClaim{2};

/** What this game sees of an NPC another game runs. */
struct Seen
{
    //! It was found on a ride before, and that has not been over for kOffSeatBeforeClaim since.
    bool HasRidden = false;
    //! Its sit and sleep state here: kOnItsFeet, or any other.
    uint32_t SitSleepState = kOnItsFeet;
    //! Its animation rides a horse.
    bool OnHorse = false;
    //! It is a horse that draws a cart.
    bool CartHorse = false;
    //! How fast its owner's game reports it moving, in game units per second; none before its owner has reported two places.
    std::optional<float> OwnerSpeed{};
};

/** Whether an NPC is on a ride in its owner's game. */
enum class Ride
{
    None,
    NotKnown,
    OnOne
};

/**
 * Find out whether an NPC is on a ride: seated or on a horse, or on its way in or out, where its owner's game moves it or has moved it since it got on.
 * Taken over then, it loses its seat.
 * A cart that has stopped still carries its riders: one taken over on it climbs out from where this game has it, through the middle of the cart.
 * An NPC on a seat that never moved, a chair or a bed, is on none and stays seated when it is taken over.
 * A cart horse is on one only while it walks: taken over then, it stops until the new game's AI walks it on, and the cart behind it closes up.
 *
 * @param acSeen What this game sees of the NPC.
 * @return Whether it is on a ride; NotKnown for one that could be, with its owner's movement not known here yet.
 */
[[nodiscard]] inline Ride RideOf(const Seen& acSeen) noexcept
{
    const bool cSeated = acSeen.SitSleepState != kOnItsFeet || acSeen.OnHorse;
    if (!cSeated && !acSeen.CartHorse)
        return Ride::None;
    if (cSeated && acSeen.HasRidden)
        return Ride::OnOne;
    if (!acSeen.OwnerSpeed)
        return Ride::NotKnown;
    return *acSeen.OwnerSpeed > kMovingSpeed ? Ride::OnOne : Ride::None;
}
} // namespace RiderClaimRule
