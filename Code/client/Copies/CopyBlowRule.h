#pragma once

/**
 * Whether a blow struck by another player's copy is left out in this game.
 * Plain values in and out, so the unit tests check it (Code/tests/copy_blow.cpp).
 */
namespace CopyBlowRule
{
/** What the rule needs to know about one blow. */
struct Blow
{
    //! Another player's copy struck it.
    bool IsByPlayerCopy{};
    //! This game runs its target, so the target can fight back here.
    bool IsTargetRunHere{};
    //! It lands on a player, this game's own or another's copy.
    bool IsOnPlayer{};
    //! Its target is an enemy of the player whose copy struck it, or fights them already.
    bool IsOnEnemy{};
};

/**
 * Tell whether a blow is left out: another player's copy struck an NPC this game runs, which is no enemy of that player.
 * The copy swings by this game's own reach, so it hits NPCs the player's own game missed, and a friendly one would call the guards and fight back.
 * A blow the player really struck comes from that player's game, which sets the NPC on them (CombatService::FightBack).
 * So that blow, or an arrow, makes no sound and no blood here while the NPC is still friendly.
 *
 * @param acBlow The blow.
 * @return True when this game lets it go.
 */
[[nodiscard]] constexpr bool IsLeftOut(const Blow& acBlow) noexcept
{
    return acBlow.IsByPlayerCopy && acBlow.IsTargetRunHere && !acBlow.IsOnPlayer && !acBlow.IsOnEnemy;
}
} // namespace CopyBlowRule
