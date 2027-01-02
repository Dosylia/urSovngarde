#pragma once

struct Actor;

/**
 * Blows another player's copy strikes in this game: one on a friendly NPC this game runs is left out (CopyBlowRule).
 */
namespace CopyBlow
{
/**
 * Check whether this game lets a blow go, before any of it happens: no sound, no blood, no crime and no fight.
 *
 * @param apHitter Who strikes it.
 * @param apTarget Who it lands on.
 * @return True when the blow is left out.
 */
[[nodiscard]] bool IsLeftOut(Actor* apHitter, Actor* apTarget) noexcept;
} // namespace CopyBlow
