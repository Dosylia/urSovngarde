#pragma once

#include <cstdint>

struct World;

/**
 * TEMPORARY: whether NPC copies near this player attack here, whether their hits reach this player, and whom the NPCs this game runs fight.
 * An NPC's hit on a player is decided only in that player's game, by its copy replaying its owner's attack (HookDamageActor).
 * A player stood next to a spider another game ran and was never hurt; no line said whether it attacked here, nor whom it fought.
 * One line every 10 s while any attack or hit happens, and one each time an NPC turns its fight onto a player, off one, or to another.
 */
namespace NpcHitDiag
{
/**
 * Count an action an NPC copy replayed here, when it is an attack or a spell's release and the copy is near this player.
 *
 * @param aCopyFormId The copy.
 * @param acpEvent The action's graph event name.
 * @param aDistance How far the copy is from this player, in units.
 * @param aTaken Whether the copy's graph took it.
 */
void NoteReplay(uint32_t aCopyFormId, const char* acpEvent, float aDistance, bool aTaken) noexcept;

/**
 * Count a hit an NPC deals this player, as the damage code applies it. Any thread.
 *
 * @param aAttackerFormId The NPC.
 * @param aDamage The damage the hit does.
 */
void NoteHitOnPlayer(uint32_t aAttackerFormId, float aDamage) noexcept;

/**
 * Log each time an NPC this game runs turns its fight onto a player, off one, or from one player to another.
 * Each frame, from the world's update; it looks every 250 ms.
 *
 * @param aWorld The world, for this game's NPCs and the players' copies.
 */
void NoteTargets(World& aWorld) noexcept;

/**
 * Log what was counted, once its 10 s are over. Each frame, from the world's update.
 */
void Report() noexcept;
} // namespace NpcHitDiag
