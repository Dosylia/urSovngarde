#pragma once

struct Actor;
struct TESObjectREFR;

/**
 * TEMPORARY: what a dragon does in the game that runs it, and whether its copy in the other games does it too.
 * A wall that a dragon breaks is furniture the dragon uses, and it stays whole in a game whose copy of the dragon does not do the same.
 * Kept until the two logs of one such moment show where the copy falls short.
 */
namespace DragonActionDiag
{
/**
 * Log a dragon's action, once while the same one repeats; any other actor's is left out.
 *
 * @param apActor The actor.
 * @param acpEvent The action's graph event.
 * @param apTarget What the action is aimed at; null for nothing.
 * @param acpTargetEvent The event for the target's graph.
 * @param aReplayed Whether its owner's game performed it and it is replayed on the copy here.
 * @param aTaken Whether the game carried it out here.
 */
void Note(Actor* apActor, const char* acpEvent, const TESObjectREFR* apTarget, const char* acpTargetEvent, bool aReplayed, bool aTaken) noexcept;
} // namespace DragonActionDiag
