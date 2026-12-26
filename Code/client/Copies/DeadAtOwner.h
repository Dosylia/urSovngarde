#pragma once

#include <cstdint>

struct RemoteComponent;
struct Actor;

/**
 * Whether the owner's game has said an NPC copy is dead, kept on the copy's ActorExtension as well as on its RemoteComponent.
 * The hit hooks run on job threads, where the components cannot be read (Actor::HookDamageActor).
 */
namespace DeadAtOwner
{
/**
 * Record the owner's word on a copy's death: on its RemoteComponent, and on the copy's actor when the caller holds it.
 * The actor is never looked up by the component's id: the game reuses form ids, and a copy being made is not named there yet.
 *
 * @param aRemote The copy's RemoteComponent.
 * @param apActor The copy as the caller holds it, or null when it has none here yet.
 * @param aDead Whether the owner's game has said the actor is dead.
 */
void Set(RemoteComponent& aRemote, Actor* apActor, bool aDead) noexcept;

/**
 * Record the owner's word on a copy's actor alone: one found after its RemoteComponent was set, or made again by the game.
 * Word that it lives calls off a kill still to be carried out here (FrameStartKills).
 *
 * @param apActor The copy, or null.
 * @param aDead Whether the owner's game has said the actor is dead.
 */
void SetOnActor(Actor* apActor, bool aDead) noexcept;
} // namespace DeadAtOwner
