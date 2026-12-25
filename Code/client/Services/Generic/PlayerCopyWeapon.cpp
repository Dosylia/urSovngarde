#include <TiltedOnlinePCH.h>

#include <Services/Generic/PlayerCopyWeapon.h>

#include <World.h>
#include <Components.h>
#include <Services/CharacterService.h>
#include <Messages/NotifyDrawWeapon.h>
#include <Messages/CharacterSpawnRequest.h>
#include <Actor.h>
#include <Games/ActorExtension.h>
#include <Games/Skyrim/Interface/UI.h>
#ifdef SKYRIMVR
#include <Games/Skyrim/VR/VRBodySync.h>
#endif

namespace
{
struct Wanted
{
    bool Drawn{};
    // When the copy was first seen showing the other state, while this game ran; empty while it matches.
    std::chrono::steady_clock::time_point MismatchSince{};
    // Draws or sheathes asked for this state: a copy the game will not change (a kill move, a beast form) is not asked forever.
    uint32_t Tries{};
    // The owner drew while this game was paused, so the draw's animation was refused here for sure.
    // The owner's later actions can still set the copy's state to drawn with the sword left in its sheath, so it is drawn once this game runs, whatever its state says.
    bool DrewWhilePaused{};
    // Since when this game has run again, for that draw.
    std::chrono::steady_clock::time_point RunningSince{};
    // Since when the copy has shown its weapon in a sheath while it and its owner have it drawn; empty while it does not.
    std::chrono::steady_clock::time_point InSheathSince{};
    // Moves from a sheath to the hand since the sheath was last seen empty: a move that never takes is not tried forever.
    uint32_t HandMovesSinceEmpty{};
};

bool IsPaused() noexcept
{
    const UI* pUi = UI::Get();
    return pUi && pUi->numPausesGame > 0;
}
// By server id.
TiltedPhoques::Map<uint32_t, Wanted> s_wanted;
// The last frame this game was paused.
// The owner sends its state on a half-second poll once the draw is done, so the draw's animation came up to about 1.5 s before the state.
std::chrono::steady_clock::time_point s_lastPaused{};

#ifdef SKYRIMVR
/**
 * Move a weapon's 3D from its sheath to the hand, as the game's draw animation event does: the weapon state, graph and sounds are left alone.
 * It calls Actor's virtual at byte 0x5B0 (SE 36383), which may queue the move: the weapon is under the hand a moment later.
 *
 * @param apActor The actor.
 * @param apWeapon The weapon in its right hand.
 */
void MoveRightWeaponToHand(Actor* apActor, TESForm* apWeapon) noexcept
{
    constexpr size_t cAttachWeaponSlot = 0xB6;
    using TAttachWeapon = void(Actor* apThis, TESForm* apWeapon, bool aToHand, bool aLeftHand);
    auto** ppVtable = *reinterpret_cast<void***>(apActor);
    reinterpret_cast<TAttachWeapon*>(ppVtable[cAttachWeaponSlot])(apActor, apWeapon, true, false);
}

/**
 * Put a weapon its owner holds drawn into the copy's hand once the copy has shown it in its sheath for a second while drawn.
 * The game hangs a weapon equipped on a drawn copy in its sheath, and only its equip animation, which a copy never plays, moves it to the hand.
 *
 * @param apActor The copy.
 * @param aWanted Its owner's state and this step's own timer and count.
 * @param aState The copy's weapon state.
 * @param aDown Whether the copy is down or dying.
 * @param aNow This run's time.
 */
void MoveWeaponOutOfSheath(Actor* apActor, Wanted& aWanted, const ActorState::WeaponState aState, const bool aDown, const std::chrono::steady_clock::time_point aNow) noexcept
{
    constexpr uint32_t cMostMoves = 3;
    const bool cWatched = aWanted.Drawn && apActor && apActor->GetNiNode() && apActor->GetExtension()->IsRemotePlayer() && !aDown &&
                          aState == ActorState::WeaponState::Drawn;
    const bool cStuckInSheath = cWatched && VRBodySync::HasWeaponInSheath(apActor);
    if (!cStuckInSheath)
    {
        aWanted.InSheathSince = {};
        if (cWatched)
            aWanted.HandMovesSinceEmpty = 0;
        return;
    }
    if (aWanted.HandMovesSinceEmpty >= cMostMoves)
        return;
    if (aWanted.InSheathSince == std::chrono::steady_clock::time_point{})
    {
        aWanted.InSheathSince = aNow;
        return;
    }
    TESForm* pWeapon = apActor->GetEquippedWeapon(1);
    if (aNow - aWanted.InSheathSince < std::chrono::seconds(1) || !pWeapon || pWeapon->formType != FormType::Weapon)
        return;

    aWanted.InSheathSince = {};
    ++aWanted.HandMovesSinceEmpty;
    spdlog::info("PlayerCopyWeapon: copy {:X} showed {:X} in its sheath for a second, drawn as its owner has it; moving it to its hand (try {} of {})", apActor->formID,
                 pWeapon->formID, aWanted.HandMovesSinceEmpty, cMostMoves);
    MoveRightWeaponToHand(apActor, pWeapon);
}
#endif
} // namespace

namespace PlayerCopyWeapon
{
/**
 * The owner drew or sheathed: its new state is kept, with fresh timers and counts.
 *
 * @param acMessage The owner's state, relayed by the server.
 */
void OnNotify(const NotifyDrawWeapon& acMessage) noexcept
{
    const bool cPausedLately = IsPaused() || std::chrono::steady_clock::now() - s_lastPaused < std::chrono::seconds(2);
    s_wanted[acMessage.Id] = Wanted{acMessage.IsWeaponDrawn, {}, 0, acMessage.IsWeaponDrawn && cPausedLately, {}};
}

/**
 * A copy made, or sent again: on VR a player's copy is watched from its arrival with the owner's state the server sent.
 * A player whose copy arrived with the hands out may never draw again, and a weapon then equipped hangs in the copy's sheath until something moves it.
 * A state kept here that matches the spawn's is left as it is, so the server's routine re-sends do not start the limited tries again.
 * Otherwise, and on flat, an older state kept here is dropped.
 *
 * @param acMessage The spawn, with the owner's weapon state as the server has it.
 */
void OnSpawn(const CharacterSpawnRequest& acMessage) noexcept
{
#ifdef SKYRIMVR
    if (acMessage.IsPlayer)
    {
        const auto cKept = s_wanted.find(acMessage.ServerId);
        if (cKept == s_wanted.end() || cKept->second.Drawn != acMessage.IsWeaponDrawn)
            s_wanted[acMessage.ServerId] = Wanted{acMessage.IsWeaponDrawn};
        return;
    }
#endif
    s_wanted.erase(acMessage.ServerId);
}

/**
 * Twice a second: a copy that has shown the other state for 1.5 s while this game runs is drawn or sheathed, twice at most for each state received.
 *
 * @param aWorld The world.
 * @param aConnected Whether the game is connected; what is kept is dropped when not.
 */
void Run(World& aWorld, const bool aConnected) noexcept
{
    // Server ids are given out again after a reconnection.
    if (!aConnected)
    {
        s_wanted.clear();
        return;
    }

    static std::chrono::steady_clock::time_point s_nextRun{};
    const auto cNow = std::chrono::steady_clock::now();
    if (IsPaused())
        s_lastPaused = cNow;
    if (s_wanted.empty() || cNow < s_nextRun)
        return;
    s_nextRun = cNow + std::chrono::milliseconds(500);

    // A paused game refuses the draw as it refused the replay: the wait starts again once it runs.
    if (IsPaused())
    {
        for (auto it = s_wanted.begin(); it != s_wanted.end(); ++it)
        {
            it.value().MismatchSince = {};
            it.value().RunningSince = {};
            it.value().InSheathSince = {};
        }
        return;
    }

    auto& characterService = aWorld.GetCharacterService();
    auto remoteView = aWorld.view<RemoteComponent>();
    auto view = aWorld.view<RemoteComponent, FormIdComponent>();
    for (auto it = s_wanted.begin(); it != s_wanted.end();)
    {
        const uint32_t cServerId = it->first;
        const auto cEntity = Utils::FindById<RemoteComponent>(view, cServerId);
        // No copy here (out of range): one made later takes its owner's state from the server.
        if (!cEntity && !Utils::FindById<RemoteComponent>(remoteView, cServerId))
        {
            it = s_wanted.erase(it);
            continue;
        }
        // A copy just made gets its actor with its 3D, a moment after its spawn: what is kept for it waits until then.
        if (!cEntity)
        {
            ++it;
            continue;
        }

        Wanted& wanted = it.value();
        const uint32_t cFormId = view.get<FormIdComponent>(*cEntity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        const auto cState = pActor ? pActor->actorState.GetWeaponState() : ActorState::WeaponState::Sheathed;
        // A forced sheathe starts no animation on a copy, so a copy waiting to sheathe can wait for good.
        // While it does, what its owner equips is hung in its sheath; when the owner draws again, the wait has to be ended here.
        const bool cWaitingForSheathe = cState == ActorState::WeaponState::WantToSheathe && wanted.Drawn;
        // Otherwise only a settled copy is judged: a draw or sheathe under way, or one queued, finishes first.
        const bool cSettled = cState == ActorState::WeaponState::Sheathed || cState == ActorState::WeaponState::Drawn || cWaitingForSheathe;
        // A copy down or dying does not draw; its weapon comes with getting up, or not at all.
        const bool cDown = pActor && (pActor->actorState.IsDeadOrDying() || pActor->actorState.IsBleedingOut() || pActor->actorState.IsKnockedDown());

#ifdef SKYRIMVR
        // A queued draw may move the weapon to the hand itself: moved from here as well, it would be drawn twice.
        if (characterService.IsWeaponDrawQueued(cFormId))
            wanted.InSheathSince = {};
        else
            MoveWeaponOutOfSheath(pActor, wanted, cState, cDown, cNow);
#endif

        // A copy down, or one with a draw already queued (it arrived, or changed hands), gets its weapon that way.
        if (wanted.DrewWhilePaused && (cDown || characterService.IsWeaponDrawQueued(cFormId)))
            wanted.DrewWhilePaused = false;

        // A draw made while this game was paused: drawn a second after it runs again.
        if (wanted.DrewWhilePaused && pActor && pActor->GetNiNode() && pActor->GetExtension()->IsRemotePlayer() && !cDown && wanted.Tries < 2 &&
            !characterService.IsWeaponDrawQueued(cFormId))
        {
            if (wanted.RunningSince == std::chrono::steady_clock::time_point{})
                wanted.RunningSince = cNow;
            if (cNow - wanted.RunningSince >= std::chrono::seconds(1))
            {
                ++wanted.Tries;
                wanted.DrewWhilePaused = false;
                spdlog::info("PlayerCopyWeapon: copy {:X}'s owner drew while this game was paused, its state here {}; drawing it (try {} of 2)", cFormId,
                             ActorState::WeaponStateName(cState), wanted.Tries);
                characterService.QueueWeaponDraw(cFormId, true, true);
            }
            ++it;
            continue;
        }

        if (!pActor || !pActor->GetNiNode() || !pActor->GetExtension()->IsRemotePlayer() || !cSettled || cDown || wanted.Tries >= 2 ||
            characterService.IsWeaponDrawQueued(cFormId) || (cState == ActorState::WeaponState::Drawn) == wanted.Drawn)
        {
            wanted.MismatchSince = {};
            ++it;
            continue;
        }

        if (wanted.MismatchSince == std::chrono::steady_clock::time_point{})
        {
            wanted.MismatchSince = cNow;
            ++it;
            continue;
        }
        if (cNow - wanted.MismatchSince < std::chrono::milliseconds(1500))
        {
            ++it;
            continue;
        }

        ++wanted.Tries;
        spdlog::info("PlayerCopyWeapon: copy {:X} showed its weapon {} for {} ms while this game ran, and its owner has it {}; {} it (try {} of 2)", cFormId,
                     wanted.Drawn ? "sheathed" : "drawn", std::chrono::duration_cast<std::chrono::milliseconds>(cNow - wanted.MismatchSince).count(), wanted.Drawn ? "drawn" : "sheathed",
                     wanted.Drawn ? "drawing" : "sheathing", wanted.Tries);
        characterService.QueueWeaponDraw(cFormId, wanted.Drawn);
        wanted.MismatchSince = {};
        ++it;
    }
}
} // namespace PlayerCopyWeapon
