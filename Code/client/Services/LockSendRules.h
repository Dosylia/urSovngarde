#pragma once

#include <cstdint>
#include <optional>

/**
 * Which of this game's lock changes go to the other players.
 * The game reports a lock change for every lock a script or its own routine sets: house doors lock at night in cells nobody has loaded,
 * and some doors are locked again every few seconds without changing.
 * Only a change of a lock in a cell loaded here, to a state other than the one last sent or heard, goes to the other players.
 */
namespace LockSendRules
{
//! A lock as it is: locked or not, and its level, which counts only while locked.
struct LockState
{
    bool Locked = false;
    int32_t Level = 0;
};

/**
 * Check if two lock states are the same for a player: an open lock's level does not count.
 *
 * @param acA One state.
 * @param acB The other.
 * @return True when both are open, or both locked at the same level.
 */
constexpr bool IsSame(const LockState& acA, const LockState& acB) noexcept
{
    return acA.Locked == acB.Locked && (!acA.Locked || acA.Level == acB.Level);
}

/**
 * Check if a lock change of this game goes to the other players.
 *
 * @param aCellLoadedHere Whether the lock's cell is loaded (attached) in this game; a lock elsewhere is the game's own routine.
 * @param acLastKnown The state last sent for this lock, or last heard from another game, this session; none when neither happened.
 * @param acNow The lock's state now.
 * @return True when the cell is loaded here and the state differs from the last one known.
 */
constexpr bool ShouldSend(const bool aCellLoadedHere, const std::optional<LockState>& acLastKnown, const LockState& acNow) noexcept
{
    return aCellLoadedHere && (!acLastKnown || !IsSame(*acLastKnown, acNow));
}
} // namespace LockSendRules
