#include <TiltedOnlinePCH.h>

#include <Copies/SpawnDeathDiag.h>

#include <Actor.h>
#include <Games/ActorExtension.h>
#include <Games/LifeStates.h>
#include <Helpers/ModuleImage.h>
#ifdef SKYRIMVR
#include <Games/Skyrim/Watches/GameStack.h>

namespace
{
// Frames kept of the stack that killed the copy.
constexpr USHORT kStackFrames = 24;
} // namespace
#endif

namespace SpawnDeathDiag
{
/**
 * Note a life state the game gives an actor, and log it with its stack when it is a copy's death before its 3D step, or one its owner's game did not say.
 * Called from the game's Actor::SetLifeState, before the state is set; an actor that is no longer a copy, or already dead, is left out.
 *
 * @param apActor The actor.
 * @param aState The life state it is given.
 * @param apCaller The address Actor::SetLifeState returns to, named where no stack can be read (flat).
 */
void NoteLifeState(Actor* apActor, const uint32_t aState, const void* apCaller) noexcept
{
    ActorExtension* pExtension = apActor ? apActor->GetExtension() : nullptr;
    if (!pExtension || (aState != LifeStates::kDying && aState != LifeStates::kDead))
        return;
    const bool cBeforeFirst3D = pExtension->AwaitingFirst3D;
    pExtension->AwaitingFirst3D = false;
    if (!pExtension->IsRemote() || apActor->IsDead())
        return;

#ifdef SKYRIMVR
    if (!cBeforeFirst3D && (pExtension->IsPlayer() || apActor->IsDyingOnOwnersWord()))
        return;
    void* frames[kStackFrames];
    const USHORT cDepth = GameStack::Capture(frames, kStackFrames);
    spdlog::warn("SpawnDeathDiag: copy {:X} given life state {} {} (3D {}); the stack that killed it:\n{}", apActor->formID, aState,
                 cBeforeFirst3D ? "before its 3D step" : "without its owner's word", apActor->GetNiNode() != nullptr, GameStack::Describe(frames, cDepth));
#else
    if (!cBeforeFirst3D)
        return;
    spdlog::warn("SpawnDeathDiag: copy {:X} given life state {} before its 3D step (3D {}); the game's life state set from {}", apActor->formID, aState,
                 apActor->GetNiNode() != nullptr, ModuleImage::Where(apCaller));
#endif
}
} // namespace SpawnDeathDiag
