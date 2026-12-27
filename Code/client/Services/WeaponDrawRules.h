#pragma once

#include <WeaponDrawEvents.h>

#include <cstdint>
#include <optional>
#include <string_view>

/**
 * Whether a copy that arrived still needs its weapon drawn or sheathed by force, and which: plain values in and out, so the unit tests check it without the game.
 * The state a copy comes with is given to it twice, half a second and two seconds after it arrives, as the history of actions it replays holds no draws.
 * Its owner may have drawn or sheathed by then: the forced state would then put away a weapon the owner has drawn, and the game refuses its attacks from there.
 */
namespace WeaponDrawRules
{
//! The game's weapon states (ActorState::WeaponState) from sheathed to drawn; the two after it, asked to sheathe and sheathing, say nothing for sure, as an actor can stay in them.
constexpr uint32_t cSheathed = 0;
constexpr uint32_t cAskedToDraw = 1;
constexpr uint32_t cDrawing = 2;
constexpr uint32_t cDrawn = 3;
constexpr uint32_t cAskedToSheathe = 4;
constexpr uint32_t cSheathing = 5;

/** What the copy's owner did, as the actions replayed on the copy show; each moment is the owner's, on the server's clock. */
struct OwnerActions
{
    //! The newest action from before the copy arrived.
    uint64_t NewestBeforeArrival{};
    //! The last action replayed, taken by the game or not, and whether the owner had its weapon out by it (IsWeaponOut).
    uint64_t LastReplayed{};
    std::optional<bool> WeaponOutAtLast{};
    //! The last draw or sheathe the copy really played.
    uint64_t LastDrawPlayed{};
};

/**
 * Tell whether an actor has its weapon out by an action of its own: a draw or a sheathe says so itself, any other by the state recorded with it.
 * The state is recorded before the action, so a sheathe still carries "drawn".
 *
 * @param acEventName The action's event.
 * @param aWeaponState The weapon state recorded with it.
 * @return True when out or on its way, false when not; none when the state says nothing for sure.
 */
constexpr std::optional<bool> IsWeaponOut(const std::string_view acEventName, const uint32_t aWeaponState) noexcept
{
    if (const std::optional<bool> cDraws = WeaponDrawEvents::DrawsWeapon(acEventName))
        return cDraws;
    if (aWeaponState > cDrawn)
        return std::nullopt;
    return aWeaponState >= cAskedToDraw;
}

/**
 * Tell whether the copy has played its owner's own draw or sheathe since it arrived: it is where its owner is, and nothing needs forcing.
 *
 * @param acActions What its owner did.
 * @return True when it has.
 */
constexpr bool HasPlayedOwnersDraw(const OwnerActions& acActions) noexcept
{
    return acActions.LastDrawPlayed > acActions.NewestBeforeArrival;
}

/**
 * Find whether the copy's weapon is to be drawn: as its owner had it at an action newer than its arrival, else as it arrived.
 *
 * @param aArrivedDrawn The state the copy came with.
 * @param acActions What its owner did.
 * @return True to draw, false to sheathe.
 */
constexpr bool IsToBeDrawn(const bool aArrivedDrawn, const OwnerActions& acActions) noexcept
{
    return acActions.LastReplayed > acActions.NewestBeforeArrival ? acActions.WeaponOutAtLast.value_or(aArrivedDrawn) : aArrivedDrawn;
}

/** What a copy is queued for as it gets its 3D and its inventory: weapon drawn or sheathed, and the newest of its owner's actions that counts as old by then. */
struct Queued
{
    bool Drawn{};
    uint64_t NewestAction{};
};

/**
 * Decide what a copy is queued for as it gets its 3D and its inventory: as its owner had it at an action newer than its history, else as it came.
 * An owner's draw it already played counts as old: it was played before the weapon was on its body, so the draw is forced again.
 *
 * @param aCameDrawn The state the copy was made with.
 * @param acActions What its owner did.
 * @return What it is queued for.
 */
constexpr Queued AtArrival(const bool aCameDrawn, const OwnerActions& acActions) noexcept
{
    return Queued{IsToBeDrawn(aCameDrawn, acActions), acActions.LastReplayed > acActions.NewestBeforeArrival ? acActions.LastReplayed : acActions.NewestBeforeArrival};
}

//! How long a draw or a sheathe is given to end, in milliseconds: the slowest weapons take about two seconds.
constexpr uint64_t cDrawTakesMs = 3000;

/**
 * Tell whether an owner's draw or sheathe came to nothing, so the server, which took it at its word, is to be told how the weapon really is.
 * Only a weapon all the way out or away tells: slowed time stretches a draw or a sheathe beyond any wait, and an actor can stay on its way.
 *
 * @param aWeaponState The weapon state now.
 * @param aSaidByAction Whether the last draw or sheathe sent said the weapon would be out; none when nothing sent since says so.
 * @param aMsSinceAction How long the game has run since that was sent, in milliseconds.
 * @return True when it did.
 */
constexpr bool HasDrawFailed(const uint32_t aWeaponState, const std::optional<bool> aSaidByAction, const uint64_t aMsSinceAction) noexcept
{
    return aSaidByAction.has_value() && aWeaponState == (*aSaidByAction ? cSheathed : cDrawn) && aMsSinceAction >= cDrawTakesMs;
}

/** A pass that forces a copy's draw: half a second and two seconds after it arrives. */
struct DrawPass
{
    //! The first of the two.
    bool IsFirst{};
    //! Asked for a copy already in view, not one that just arrived.
    bool IsCorrection{};
    //! The first pass's draw only got as far as being asked for: the game had not started it.
    bool FirstNeverStarted{};
    //! The copy's weapon still hangs in its sheath; none when that cannot be told.
    std::optional<bool> WeaponInSheath{};
};

/**
 * Tell whether a copy that is to have its weapon out needs no more forcing, as its state says it is drawn.
 * A replayed action writes its owner's state over the copy's, so "drawn" proves nothing while the copy's own draw never started and its weapon hangs in the sheath.
 * Where the sheath cannot be read the state is believed: a draw forced on a weapon already out can leave the copy half-drawn for good.
 * One that arrives is forced once whatever its state says, and one really drawn is not forced again, or it would draw twice.
 *
 * @param aWeaponState The copy's weapon state.
 * @param acPass The pass.
 * @return True to leave it as it is.
 */
constexpr bool IsDrawDone(const uint32_t aWeaponState, const DrawPass& acPass) noexcept
{
    if (aWeaponState != cDrawn)
        return false;
    if (acPass.IsCorrection)
        return true;
    return !acPass.IsFirst && !(acPass.FirstNeverStarted && acPass.WeaponInSheath.value_or(false));
}
} // namespace WeaponDrawRules
