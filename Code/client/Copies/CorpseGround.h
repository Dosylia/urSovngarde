#pragma once

#include <cstdint>

/**
 * The ground rule for a dead body's copy: it is never moved down after a corpse that its owner's game has under this game's ground.
 * There, the owner's body fell through the world, and this game's body, resting on the ground, would fall with it into the void.
 */
namespace CorpseGround
{
// A move takes a body down only past this: a smaller drop is a body settling on a slope.
constexpr float kMoveDownStep = 64.f;
// Further under the land than a body lying on it reaches: its owner's body fell through the world there.
constexpr float kFarBelowGround = 100.f;
// So a body resting on the land reads it for every corpse far under it.
static_assert(kFarBelowGround > kMoveDownStep);
// Two places closer than this, seen from above, have the same land under them: across it a slope changes the land's height far less than kFarBelowGround.
constexpr float kSameLandDistance = 16.f;
// How long a move waits for the land under its place before it follows as before: a cell still attaching, or a worldspace with no land at all.
constexpr float kLandWaitSeconds = 2.f;

/**
 * What is known of the land under a place, as the frame end last read it.
 */
enum class LandAnswer : uint8_t
{
    Waiting, // the frame end has not read it yet
    NoLand,  // no land was read there: a cell not loaded or still attaching, or a worldspace without land
    Found    // the land's height there is known
};

/**
 * What PlaceCorpse does with a body whose owner has it elsewhere.
 */
enum class CorpseMove : uint8_t
{
    Follow,      // move it to where its owner has it, as before
    WaitForLand, // not yet: the land under that place is read at this frame's end
    Refuse       // never: that place is far under the land, so the body stays where it rests
};

/**
 * What PlaceCorpse knows when it decides a move.
 */
struct MoveFacts
{
    float WantedHeight = 0.f;          // where its owner has it, in game units
    float BodyHeight = 0.f;            // where it rests here, in game units
    bool Outdoors = false;             // its cell is in a worldspace, so the ground is the land
    LandAnswer Land = LandAnswer::Waiting;
    float LandHeight = 0.f;            // the land's height under the wanted place, when found
    float SecondsWaitingForLand = 0.f; // since the land under that place was first asked for
};

/**
 * Tell whether moving a body to a place takes it down, so the land under that place must be read first.
 *
 * @param aWantedHeight The height the body would be moved to, in game units.
 * @param aBodyHeight The height the body rests at now, in game units.
 * @return True when the place is more than kMoveDownStep below the body.
 */
constexpr bool IsMoveDown(const float aWantedHeight, const float aBodyHeight) noexcept
{
    return aWantedHeight < aBodyHeight - kMoveDownStep;
}

/**
 * Tell whether a height lies far under the ground.
 *
 * @param aHeight The height looked at, in game units.
 * @param aGroundHeight The ground's height at that place, in game units.
 * @return True when the height is more than kFarBelowGround under the ground.
 */
constexpr bool IsFarBelowGround(const float aHeight, const float aGroundHeight) noexcept
{
    return aHeight < aGroundHeight - kFarBelowGround;
}

/**
 * Tell whether a move needs the land's height first: a move down, outdoors.
 * Indoors there is no land and another floor may lie below, so a body there follows as before.
 *
 * @param aOutdoors True when the body's cell is in a worldspace.
 * @param aWantedHeight The height the body would be moved to, in game units.
 * @param aBodyHeight The height the body rests at now, in game units.
 * @return True when the land under the wanted place must be read before the move.
 */
constexpr bool NeedsLand(const bool aOutdoors, const float aWantedHeight, const float aBodyHeight) noexcept
{
    return aOutdoors && IsMoveDown(aWantedHeight, aBodyHeight);
}

/**
 * Decide what to do with a body whose owner has it elsewhere: follow, wait for the land, or refuse a place far under it.
 * A wait never lasts longer than kLandWaitSeconds: past it, a place with no land read is followed as before.
 *
 * @param acMove What is known when deciding.
 * @return The move to make.
 */
constexpr CorpseMove DecideMove(const MoveFacts& acMove) noexcept
{
    if (!NeedsLand(acMove.Outdoors, acMove.WantedHeight, acMove.BodyHeight))
        return CorpseMove::Follow;
    if (acMove.Land == LandAnswer::Found)
        return IsFarBelowGround(acMove.WantedHeight, acMove.LandHeight) ? CorpseMove::Refuse : CorpseMove::Follow;
    return acMove.SecondsWaitingForLand < kLandWaitSeconds ? CorpseMove::WaitForLand : CorpseMove::Follow;
}
} // namespace CorpseGround
