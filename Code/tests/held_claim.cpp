// When this game asks for a living NPC another game runs, because this player's hand holds it (client/Copies/HeldClaimRule.h).

#include <catch2/catch.hpp>

#include <Copies/HeldClaimRule.h>

using namespace std::chrono_literals;
using HeldClaimRule::EndHold;
using HeldClaimRule::Hold;
using HeldClaimRule::NextStep;
using HeldClaimRule::StaysWithOwner;
using HeldClaimRule::Step;

namespace
{
constexpr std::chrono::steady_clock::time_point cGrabbedAt{1h};

/**
 * Judge a hold at one moment, as the game does at every update.
 *
 * @param aHold What is known of the NPC, brought up to date.
 * @param aHeldFor How long the hand has held it.
 * @param aSits Whether its copy reads as sitting then.
 * @return What the rule says to do.
 */
Step At(Hold& aHold, const std::chrono::milliseconds aHeldFor, const bool aSits)
{
    return NextStep(aHold, cGrabbedAt + aHeldFor, aHeldFor, aSits);
}
} // namespace

TEST_CASE("A held NPC on its feet is asked for once, after a third of a second", "[held-claim]")
{
    Hold hold;
    REQUIRE(At(hold, 0ms, false) == Step::Nothing);
    REQUIRE(At(hold, 299ms, false) == Step::Nothing);
    REQUIRE(At(hold, 300ms, false) == Step::Ask);
    REQUIRE(At(hold, 316ms, false) == Step::Nothing);
    REQUIRE(At(hold, 10s, false) == Step::Nothing);
    REQUIRE_FALSE(StaysWithOwner(hold, cGrabbedAt + 10s));
}

TEST_CASE("A held NPC that sits stays with its owner, which is said once", "[held-claim]")
{
    Hold hold;
    REQUIRE(At(hold, 0ms, true) == Step::Nothing);
    REQUIRE(StaysWithOwner(hold, cGrabbedAt));
    REQUIRE(At(hold, 300ms, true) == Step::SayItStays);
    REQUIRE(At(hold, 316ms, true) == Step::Nothing);
    REQUIRE(At(hold, 60s, true) == Step::Nothing);
    REQUIRE(StaysWithOwner(hold, cGrabbedAt + 60s));
}

TEST_CASE("A held NPC that reads as on its feet for a moment is not asked for", "[held-claim]")
{
    SECTION("in the middle of a hold")
    {
        Hold hold;
        REQUIRE(At(hold, 300ms, true) == Step::SayItStays);
        REQUIRE(At(hold, 5000ms, true) == Step::Nothing);
        REQUIRE(At(hold, 5016ms, false) == Step::Nothing);
        REQUIRE(At(hold, 6999ms, false) == Step::Nothing);
        // Its bones go on to its owner meanwhile, so the other player sees no gap.
        REQUIRE(StaysWithOwner(hold, cGrabbedAt + 6999ms));
        REQUIRE(At(hold, 7000ms, true) == Step::Nothing);
        REQUIRE(At(hold, 8999ms, false) == Step::Nothing);
    }
    SECTION("at the very moment it would be asked for")
    {
        Hold hold;
        REQUIRE(At(hold, 284ms, true) == Step::Nothing);
        REQUIRE(At(hold, 300ms, false) == Step::Nothing);
        REQUIRE(At(hold, 316ms, true) == Step::SayItStays);
    }
}

TEST_CASE("A held NPC that got up is asked for once it has been on its feet for a while", "[held-claim]")
{
    Hold hold;
    REQUIRE(At(hold, 300ms, true) == Step::SayItStays);
    REQUIRE(At(hold, 1000ms, true) == Step::Nothing);
    REQUIRE(At(hold, 2999ms, false) == Step::Nothing);
    REQUIRE(At(hold, 3000ms, false) == Step::Ask);
    REQUIRE(At(hold, 3016ms, false) == Step::Nothing);
    REQUIRE_FALSE(StaysWithOwner(hold, cGrabbedAt + 3000ms));
}

TEST_CASE("A new hold is judged afresh, and the last reason outlives the hold", "[held-claim]")
{
    SECTION("one that sits is said to stay again")
    {
        Hold hold;
        REQUIRE(At(hold, 300ms, true) == Step::SayItStays);
        EndHold(hold);
        REQUIRE(StaysWithOwner(hold, cGrabbedAt + 1300ms));
        REQUIRE(NextStep(hold, cGrabbedAt + 1500ms, 300ms, true) == Step::SayItStays);
    }
    SECTION("one on its feet is asked for again")
    {
        Hold hold;
        REQUIRE(At(hold, 300ms, false) == Step::Ask);
        EndHold(hold);
        REQUIRE(NextStep(hold, cGrabbedAt + 1500ms, 300ms, false) == Step::Ask);
    }
}
