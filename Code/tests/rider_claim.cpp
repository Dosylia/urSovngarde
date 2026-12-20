// When the party leader's game may take over an NPC that sits on something its owner's game moves, or a horse that draws a cart (client/Copies/RiderClaimRule.h).
// The speeds are those its owners reported for an alternate start's cart riders and for NPCs on chairs.

#include <catch2/catch.hpp>

#include <Copies/RiderClaimRule.h>

using RiderClaimRule::Ride;
using RiderClaimRule::RideOf;
using RiderClaimRule::Seen;

namespace
{
constexpr uint32_t cOnFoot = RiderClaimRule::kOnItsFeet;
constexpr uint32_t cGettingOn = 2;
constexpr uint32_t cSitting = 3;
} // namespace

TEST_CASE("A seated NPC is not taken over while its seat moves", "[rider-claim]")
{
    SECTION("a prisoner in a moving cart, and a rider getting onto a moving horse, ride")
    {
        REQUIRE(RideOf(Seen{.SitSleepState = cSitting, .OwnerSpeed = 140.f}) == Ride::OnOne);
        REQUIRE(RideOf(Seen{.SitSleepState = cSitting, .OwnerSpeed = 4446.f}) == Ride::OnOne);
        REQUIRE(RideOf(Seen{.SitSleepState = cGettingOn, .OwnerSpeed = 223.f}) == Ride::OnOne);
    }
    SECTION("a rider whose animation is on a horse rides, whatever its sit state here")
    {
        REQUIRE(RideOf(Seen{.SitSleepState = cOnFoot, .OnHorse = true, .OwnerSpeed = 300.f}) == Ride::OnOne);
    }
    SECTION("an NPC on a chair, in a cart that has not driven, or on a horse that stands, does not")
    {
        REQUIRE(RideOf(Seen{.SitSleepState = cSitting, .OwnerSpeed = 0.f}) == Ride::None);
        REQUIRE(RideOf(Seen{.SitSleepState = cSitting, .OwnerSpeed = RiderClaimRule::kMovingSpeed}) == Ride::None);
        REQUIRE(RideOf(Seen{.OnHorse = true, .OwnerSpeed = 0.f}) == Ride::None);
    }
    SECTION("a rider whose cart or horse has stopped still rides, until it is off its seat")
    {
        REQUIRE(RideOf(Seen{.HasRidden = true, .SitSleepState = cSitting, .OwnerSpeed = 0.f}) == Ride::OnOne);
        REQUIRE(RideOf(Seen{.HasRidden = true, .SitSleepState = cGettingOn, .OwnerSpeed = 0.f}) == Ride::OnOne);
        REQUIRE(RideOf(Seen{.HasRidden = true, .OnHorse = true, .OwnerSpeed = 0.f}) == Ride::OnOne);
        REQUIRE(RideOf(Seen{.HasRidden = true, .SitSleepState = cOnFoot, .OwnerSpeed = 0.f}) == Ride::None);
        REQUIRE(RideOf(Seen{.HasRidden = true, .SitSleepState = cOnFoot, .OwnerSpeed = 166.f}) == Ride::None);
    }
    SECTION("an NPC on foot does not, however fast it goes")
    {
        REQUIRE(RideOf(Seen{.OwnerSpeed = 166.f}) == Ride::None);
        REQUIRE(RideOf(Seen{.OwnerSpeed = 4446.f}) == Ride::None);
    }
}

TEST_CASE("A cart horse is not taken over while it draws its cart", "[rider-claim]")
{
    REQUIRE(RideOf(Seen{.CartHorse = true, .OwnerSpeed = 147.f}) == Ride::OnOne);
    REQUIRE(RideOf(Seen{.CartHorse = true, .OwnerSpeed = 0.f}) == Ride::None);
    // It has no seat to get off: once it stands, only RiderClaimRule::kOffSeatBeforeClaim holds it back.
    REQUIRE(RideOf(Seen{.HasRidden = true, .CartHorse = true, .OwnerSpeed = 0.f}) == Ride::None);
}

TEST_CASE("A seated NPC or a cart horse is not judged before its owner's movement is known", "[rider-claim]")
{
    REQUIRE(RideOf(Seen{.SitSleepState = cSitting}) == Ride::NotKnown);
    REQUIRE(RideOf(Seen{.OnHorse = true}) == Ride::NotKnown);
    REQUIRE(RideOf(Seen{.CartHorse = true}) == Ride::NotKnown);
    // One found riding before still rides, and one on foot is on no ride.
    REQUIRE(RideOf(Seen{.HasRidden = true, .SitSleepState = cSitting}) == Ride::OnOne);
    REQUIRE(RideOf(Seen{}) == Ride::None);
}
