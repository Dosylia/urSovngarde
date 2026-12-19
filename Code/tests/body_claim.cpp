// When this game asks for a dead body another game runs, because this player moves it (client/Copies/BodyClaimRule.h).
// The distances are those of a play session: a sword pushing a spider's corpse with the hand 74 units from it, a skeever's with the hand 53 units away.
// The other player handled the same spider's body by hand seconds before and after that push.

#include <catch2/catch.hpp>

#include <Copies/BodyClaimRule.h>

using namespace std::chrono_literals;

TEST_CASE("A body moving here is asked for when this player's hand or blade moves it", "[body-claim]")
{
    const auto cMovingSince = std::chrono::steady_clock::time_point{} + 1h;
    const std::chrono::steady_clock::time_point cNever{};
    constexpr float cNoOtherHand = 1e9f;

    SECTION("a hand on it counts at once, even on a body that is still falling")
    {
        REQUIRE(BodyClaimRule::IsMovedByThisPlayer(BodyClaimRule::kHandReach, cNoOtherHand, cNever, cMovingSince, 0ms));
        REQUIRE(BodyClaimRule::IsMovedByThisPlayer(12.f, cNoOtherHand, cNever, cMovingSince, 100ms));
    }
    SECTION("a blade on a body that lay still counts, the hand far off")
    {
        REQUIRE(BodyClaimRule::IsMovedByThisPlayer(74.f, cNoOtherHand, cMovingSince, cMovingSince, 4400ms));
        REQUIRE(BodyClaimRule::IsMovedByThisPlayer(53.f, cNoOtherHand, cMovingSince + 200ms, cMovingSince, 2s));
    }
    SECTION("a blade that touched it just before its motion was seen counts, one that touched it well before does not")
    {
        REQUIRE(BodyClaimRule::IsMovedByThisPlayer(74.f, cNoOtherHand, cMovingSince - BodyClaimRule::kBladeLead, cMovingSince, 2s));
        REQUIRE_FALSE(BodyClaimRule::IsMovedByThisPlayer(74.f, cNoOtherHand, cMovingSince - BodyClaimRule::kBladeLead - 1ms, cMovingSince, 2s));
    }
    SECTION("a blade in a body that falls from the blow that killed it does not")
    {
        REQUIRE_FALSE(BodyClaimRule::IsMovedByThisPlayer(60.f, cNoOtherHand, cMovingSince, cMovingSince, 100ms));
        REQUIRE_FALSE(BodyClaimRule::IsMovedByThisPlayer(60.f, cNoOtherHand, cMovingSince, cMovingSince, BodyClaimRule::kRestBeforeBlade - 1ms));
        REQUIRE(BodyClaimRule::IsMovedByThisPlayer(60.f, cNoOtherHand, cMovingSince, cMovingSince, BodyClaimRule::kRestBeforeBlade));
    }
    SECTION("a blade does not count on a body another player's hand holds; this player's hand still does")
    {
        REQUIRE_FALSE(BodyClaimRule::IsMovedByThisPlayer(74.f, BodyClaimRule::kHandReach, cMovingSince, cMovingSince, 4400ms));
        REQUIRE(BodyClaimRule::IsMovedByThisPlayer(74.f, BodyClaimRule::kHandReach + 1.f, cMovingSince, cMovingSince, 4400ms));
        REQUIRE(BodyClaimRule::IsMovedByThisPlayer(12.f, 10.f, cNever, cMovingSince, 0ms));
    }
    SECTION("neither hand nor blade on it: left to its owner")
    {
        REQUIRE_FALSE(BodyClaimRule::IsMovedByThisPlayer(BodyClaimRule::kHandReach + 1.f, cNoOtherHand, cNever, cMovingSince, 10s));
        REQUIRE_FALSE(BodyClaimRule::IsMovedByThisPlayer(326.f, cNoOtherHand, cNever, cMovingSince, 10s));
    }
}
