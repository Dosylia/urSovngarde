#include <TiltedOnlinePCH.h>

#include <Copies/DeadAtOwner.h>

#include <Components.h>
#include <Actor.h>
#include <Copies/FrameStartKills.h>
#include <Games/ActorExtension.h>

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
void Set(RemoteComponent& aRemote, Actor* apActor, const bool aDead) noexcept
{
    aRemote.DeadAtOwner = aDead;
    SetOnActor(apActor, aDead);
}

/**
 * Record the owner's word on a copy's actor alone: one found after its RemoteComponent was set, or made again by the game.
 * Word that it lives calls off a kill still to be carried out here (FrameStartKills).
 *
 * @param apActor The copy, or null.
 * @param aDead Whether the owner's game has said the actor is dead.
 */
void SetOnActor(Actor* apActor, const bool aDead) noexcept
{
    if (!apActor)
        return;
    ActorExtension* pExtension = apActor->GetExtension();
    if (!pExtension)
        return;
    pExtension->DeadAtOwner = aDead;
    if (!aDead)
        FrameStartKills::CallOff(apActor);
}
} // namespace DeadAtOwner
