// When the party leader's game may take over an NPC that sits on something its owner's game moves (client/Copies/RiderClaimRule.h).
// The speeds are those its owners reported for an alternate start's cart riders and for NPCs on chairs.

#include <catch2/catch.hpp>

#include <Copies/RiderClaimRule.h>

TEST_CASE("A seated NPC is not taken over while its seat moves", "[rider-claim]")
{
    constexpr uint32_t cSitting = 3;
    constexpr uint32_t cGettingOn = 2;
    constexpr uint32_t cOnFoot = RiderClaimRule::kOnItsFeet;

    SECTION("a prisoner in a moving cart, and a rider getting onto a moving horse, ride")
    {
        REQUIRE(RiderClaimRule::IsRiding(cSitting, false, 140.f));
        REQUIRE(RiderClaimRule::IsRiding(cSitting, false, 4446.f));
        REQUIRE(RiderClaimRule::IsRiding(cGettingOn, false, 223.f));
    }
    SECTION("a rider whose animation is on a horse rides, whatever its sit state here")
    {
        REQUIRE(RiderClaimRule::IsRiding(cOnFoot, true, 300.f));
    }
    SECTION("an NPC on a chair, in a cart that has stopped, or on a horse that stands, does not")
    {
        REQUIRE_FALSE(RiderClaimRule::IsRiding(cSitting, false, 0.f));
        REQUIRE_FALSE(RiderClaimRule::IsRiding(cSitting, false, RiderClaimRule::kMovingSeatSpeed));
        REQUIRE_FALSE(RiderClaimRule::IsRiding(cOnFoot, true, 0.f));
    }
    SECTION("an NPC on foot does not, however fast it goes")
    {
        REQUIRE_FALSE(RiderClaimRule::IsRiding(cOnFoot, false, 166.f));
        REQUIRE_FALSE(RiderClaimRule::IsRiding(cOnFoot, false, 4446.f));
    }
}
