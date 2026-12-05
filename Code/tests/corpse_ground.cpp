#include <catch2/catch.hpp>

#include <Copies/CorpseGround.h>

using namespace CorpseGround;

// A copy's body is not moved down after its owner's corpse when that corpse lies more than kFarBelowGround under this game's land.
// A corpse on a slope, or a few tens of units in the ground, is still followed.
// Any move more than kMoveDownStep down reads the land first, so a corpse just past kFarBelowGround is caught too.

namespace
{
constexpr float kLand = -1300.f;
constexpr float kDeepFall = -17546.f;
constexpr float kAFewUnits = 10.f;
constexpr float kHighAbove = 400.f;
} // namespace

TEST_CASE("a corpse far under the land is far below it", "[corpse_ground]")
{
    REQUIRE(IsFarBelowGround(kDeepFall, kLand));
    REQUIRE(IsFarBelowGround(kLand - kFarBelowGround - 1.f, kLand));
}

TEST_CASE("a corpse on or near the land is not far below it", "[corpse_ground]")
{
    REQUIRE_FALSE(IsFarBelowGround(kLand, kLand));
    REQUIRE_FALSE(IsFarBelowGround(kLand - kAFewUnits, kLand));
    REQUIRE_FALSE(IsFarBelowGround(kLand - kFarBelowGround, kLand));
    REQUIRE_FALSE(IsFarBelowGround(kLand + kHighAbove, kLand));
}

TEST_CASE("a move more than a step down reads the land first", "[corpse_ground]")
{
    REQUIRE(IsMoveDown(kLand - kMoveDownStep - 1.f, kLand));
    REQUIRE(IsMoveDown(kDeepFall, kLand));
}

TEST_CASE("a small drop or a lift does not read the land", "[corpse_ground]")
{
    REQUIRE_FALSE(IsMoveDown(kLand, kLand));
    REQUIRE_FALSE(IsMoveDown(kLand - kMoveDownStep, kLand));
    REQUIRE_FALSE(IsMoveDown(kLand + kHighAbove, kLand));
}

namespace
{
// A body resting on flat land at height 0, outdoors, whose owner has its corpse somewhere else.
constexpr float kBodyOnLand = 0.f;
constexpr float kLandUnderBody = -10.f; // the body's root lies a little above the land
constexpr float kShortWait = 0.5f;
constexpr float kLongWait = 3.f;

/**
 * The facts of a move outdoors from the body on flat land to a wanted height.
 *
 * @param aWantedHeight Where its owner has it.
 * @param aLand What is known of the land there.
 * @param aSecondsWaiting Since the land there was first asked for.
 * @return The facts.
 */
MoveFacts MoveOutdoors(const float aWantedHeight, const LandAnswer aLand, const float aSecondsWaiting = 0.f)
{
    MoveFacts facts;
    facts.WantedHeight = aWantedHeight;
    facts.BodyHeight = kBodyOnLand;
    facts.Outdoors = true;
    facts.Land = aLand;
    facts.LandHeight = kLandUnderBody;
    facts.SecondsWaitingForLand = aSecondsWaiting;
    return facts;
}
} // namespace

TEST_CASE("a corpse fallen through the world is refused once the land is read", "[corpse_ground]")
{
    REQUIRE(DecideMove(MoveOutdoors(-2000.f, LandAnswer::Found)) == CorpseMove::Refuse);
    REQUIRE(DecideMove(MoveOutdoors(-111.f, LandAnswer::Found)) == CorpseMove::Refuse);
}

TEST_CASE("a corpse lying just under the land is still followed", "[corpse_ground]")
{
    // 80 under the body, 70 under the land: a body sunk into a slope, not a fall through the world.
    REQUIRE(DecideMove(MoveOutdoors(-80.f, LandAnswer::Found)) == CorpseMove::Follow);
    REQUIRE(DecideMove(MoveOutdoors(-110.f, LandAnswer::Found)) == CorpseMove::Follow);
}

TEST_CASE("a move down waits for the land, but not for long", "[corpse_ground]")
{
    REQUIRE(DecideMove(MoveOutdoors(-2000.f, LandAnswer::Waiting)) == CorpseMove::WaitForLand);
    REQUIRE(DecideMove(MoveOutdoors(-2000.f, LandAnswer::NoLand, kShortWait)) == CorpseMove::WaitForLand);
    REQUIRE(DecideMove(MoveOutdoors(-2000.f, LandAnswer::NoLand, kLongWait)) == CorpseMove::Follow);
    REQUIRE(DecideMove(MoveOutdoors(-2000.f, LandAnswer::Waiting, kLongWait)) == CorpseMove::Follow);
}

TEST_CASE("a body resting, lifted, settling or indoors follows without asking", "[corpse_ground]")
{
    REQUIRE(DecideMove(MoveOutdoors(-50.f, LandAnswer::Waiting)) == CorpseMove::Follow);
    REQUIRE(DecideMove(MoveOutdoors(400.f, LandAnswer::Waiting)) == CorpseMove::Follow);
    MoveFacts indoors = MoveOutdoors(-2000.f, LandAnswer::Waiting);
    indoors.Outdoors = false;
    REQUIRE(DecideMove(indoors) == CorpseMove::Follow);
    REQUIRE_FALSE(NeedsLand(false, -2000.f, kBodyOnLand));
    REQUIRE(NeedsLand(true, -2000.f, kBodyOnLand));
}

TEST_CASE("every corpse far under the land is reached by a move that reads it", "[corpse_ground]")
{
    // A body resting on the land and a corpse just past kFarBelowGround under it: the move reads the land, and the rule refuses it.
    const float cJustTooDeep = kLand - kFarBelowGround - 1.f;
    REQUIRE(IsMoveDown(cJustTooDeep, kLand));
    REQUIRE(IsFarBelowGround(cJustTooDeep, kLand));
}
