#pragma once

#include <cstdint>

struct Actor;
struct VRPose;

/**
 * An NPC this game runs that another player holds in a hand while it stays with this game, as one that sits would lose its seat by changing games.
 * The holder's game sends its bones, the server passes them on (RelayHeldBones), and they are drawn on the NPC here.
 * They only bend it: where it stands and what it does stay this game's.
 * Any other held NPC is taken over by the holder's game (CharacterService::AskForHeldNpc).
 */
namespace HeldElsewhere
{
/**
 * Keep the bones the holder's game sent, to be drawn from the next update on.
 * Left alone when the NPC cannot be bent now: dead, down, or in this player's own hand.
 *
 * @param apActor The NPC, run by this game.
 * @param aServerId Its id on the server, for the log.
 * @param aTick The moment the bones are of, on the server's clock; older ones than the last are dropped.
 * @param acPose The pose; only its bones are taken.
 */
void NoteBones(Actor* apActor, uint32_t aServerId, uint64_t aTick, const VRPose& acPose) noexcept;

/**
 * Give each held NPC its bones for this update, and let go of those whose holder sent none for a moment.
 */
void ShowHolds() noexcept;
} // namespace HeldElsewhere
