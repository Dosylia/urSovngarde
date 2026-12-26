#pragma once

#include <cstdint>

#include <Games/LifeStates.h>

/**
 * What a replayed action may do to a copy's life: an action carries its owner's life state, and only the owner's death message may let a copy die.
 * That message runs the game's own death; a copy merely marked dead gets none, so its body has no ground under it and falls through the floor.
 * Pure, so the unit tests check it (Code/tests/replayed_life.cpp).
 */
namespace ReplayedLifeRule
{
/** How long an action of an owner that is dead there waits for the death message, in ms of the copy's clock: the message comes a tenth of a second behind it. */
constexpr uint64_t kDeathMessageWait = 500;

/**
 * Check if a life state is a death.
 *
 * @param aLifeState The life state (LifeStates names them).
 * @return True for dying and dead.
 */
[[nodiscard]] constexpr bool IsDeath(const uint32_t aLifeState) noexcept
{
    return aLifeState == LifeStates::kDying || aLifeState == LifeStates::kDead;
}

/**
 * Check if a copy keeps its own life state when an action is replayed on it.
 * A dead copy does, or an action from before the death would stand it up; so does a living one whose owner is dead, as the death message brings that.
 * When the game refused the death that message brought, as the flat game does for a protected NPC, the mark is all it gets.
 *
 * @param aCopyLife The copy's life state now.
 * @param aOwnerLife The owner's life state when it did the action.
 * @param aDeathRefused Whether the death message came and the copy lives on all the same.
 * @return True when the owner's life state must not be written over the copy's.
 */
[[nodiscard]] constexpr bool KeepsOwnLife(const uint32_t aCopyLife, const uint32_t aOwnerLife, const bool aDeathRefused) noexcept
{
    return IsDeath(aCopyLife) || (IsDeath(aOwnerLife) && !aDeathRefused);
}

/**
 * Check if an action has to wait until the copy has died too: its owner did it dying or dead, and the copy still lives.
 *
 * @param aCopyLife The copy's life state now.
 * @param aOwnerLife The owner's life state when it did the action.
 * @param aLateBy How long ago the action came due, in ms of the copy's clock.
 * @return True while the death message may still come; false once kDeathMessageWait has passed, so the actions behind it are not held up.
 */
[[nodiscard]] constexpr bool WaitsForDeath(const uint32_t aCopyLife, const uint32_t aOwnerLife, const uint64_t aLateBy) noexcept
{
    return IsDeath(aOwnerLife) && !IsDeath(aCopyLife) && aLateBy < kDeathMessageWait;
}
} // namespace ReplayedLifeRule
