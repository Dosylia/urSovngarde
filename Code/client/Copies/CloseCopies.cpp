#include <TiltedOnlinePCH.h>

#include <Copies/CloseCopies.h>

#include <AI/AIProcess.h>
#include <Actor.h>
#include <Components.h>
#include <Games/ActorExtension.h>
#include <Helpers/GameScreens.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <World.h>

namespace
{
//! A copy farther from the player than this, in units, is left alone: its body is barely seen, and the game may not move it.
constexpr float cCloseBy = 6000.f;

/**
 * Tell whether an actor is up and about: switched on, drawn, alive, not thrown down, not bleeding out.
 *
 * @param apActor The actor.
 * @return True when it is.
 */
bool IsUp(Actor* apActor) noexcept
{
    const auto& cState = apActor->actorState;
    return !apActor->IsDisabled() && apActor->GetNiNode() && !apActor->IsDead() && !cState.IsDeadOrDying() && !cState.IsBleedingOut() && !cState.IsKnockedDown();
}

/**
 * Tell whether a copy is drawn by its own graph, which moves only with a middle process.
 *
 * @param apCopy The copy.
 * @param acInterpolation What its owner's game reports of it.
 * @return True when it is.
 */
bool IsDrawnByItsGraph(const Actor* apCopy, const InterpolationComponent& acInterpolation) noexcept
{
    return !acInterpolation.ForeignGraph && !acInterpolation.InterpolatedVRPose.HasData && apCopy->currentProcess && apCopy->currentProcess->middleProcess;
}
} // namespace

namespace CloseCopies
{
/**
 * Visit each NPC copy close to the player that is alive, not thrown down and run fully here.
 * Left out are player copies, bodies a hand or a headset poses, and copies whose owner's graph is another one.
 *
 * @param acVisitor Called for each copy.
 * @return False when nothing of the world is shown, in a loading screen or a pause: what was read before it no longer counts.
 */
bool Visit(const Visitor& acVisitor) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->GetNiNode() || GameScreens::IsLoading() || GameScreens::IsMainMenu() || UI::IsGamePaused())
        return false;

    const glm::vec3 cPlayerPosition(pPlayer->position);
    const auto view = World::Get().view<RemoteComponent, FormIdComponent, InterpolationComponent>();
    for (const auto cEntity : view)
    {
        Actor* pCopy = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(cEntity).Id));
        const ActorExtension* pExtension = pCopy ? pCopy->GetExtension() : nullptr;
        if (!pExtension || pExtension->IsPlayer() || !IsUp(pCopy))
            continue;
        const auto& cInterpolation = view.get<InterpolationComponent>(cEntity);
        if (IsDrawnByItsGraph(pCopy, cInterpolation) && glm::distance(glm::vec3(pCopy->position), cPlayerPosition) < cCloseBy)
            acVisitor(pCopy, cInterpolation);
    }
    return true;
}
} // namespace CloseCopies
