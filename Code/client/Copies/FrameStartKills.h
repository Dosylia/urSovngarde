#pragma once

struct Actor;

/**
 * Kills to carry out on the main thread at the start of a frame, where the game carries out its own.
 * The client's update runs on one of the game's job threads, in the middle of a frame.
 * A kill there drives the body to a standing pose in one step of the physics, and whatever it stood off that pose becomes speed: the body is flung away.
 */
namespace FrameStartKills
{
/**
 * Queue an actor to be killed at the start of the next frame (ActorExtension::KillQueued until then).
 * Whether it is a copy, which dies on its owner's word, is taken now: this game can come to run it before the frame starts.
 *
 * @param apActor The actor.
 * @param apKiller Its killer, or null.
 */
void Queue(Actor* apActor, const Actor* apKiller) noexcept;

/**
 * Call off the kills of a copy that were asked for on its owner's word, as its owner's game has it alive again.
 * A kill of this game's own, such as another player's blow on an NPC it runs, stays.
 *
 * @param apActor The copy.
 */
void CallOff(Actor* apActor) noexcept;

/**
 * Kill the actors queued since the last frame.
 * Called on the main thread at the start of a frame.
 */
void CarryOut() noexcept;
} // namespace FrameStartKills
