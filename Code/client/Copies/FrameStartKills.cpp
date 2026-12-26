#include <TiltedOnlinePCH.h>

#include <Copies/FrameStartKills.h>

#include <Actor.h>
#include <Games/ActorExtension.h>
#include <Games/Memory.h>

#include <algorithm>
#include <mutex>
#include <vector>

namespace
{
/** One kill asked for. By handle: the game reuses a freed form id. */
struct Kill
{
    uint32_t Victim = 0;
    uint32_t Killer = 0; // 0 for none
    bool OnOwnersWord = false; // the victim was a copy when the kill was asked for
};

std::mutex s_lock;
std::vector<Kill> s_kills;

/**
 * Find an actor by its handle.
 *
 * @param aHandle The handle, or 0.
 * @return The actor; null when there is none any more.
 */
Actor* ActorOf(const uint32_t aHandle) noexcept
{
    return aHandle ? Cast<Actor>(TESObjectREFR::GetByHandle(aHandle)) : nullptr;
}

/**
 * Carry out one kill.
 *
 * @param acKill The kill; nothing is done when its victim is gone or dead already.
 */
void CarryOutKill(const Kill& acKill) noexcept
{
    Actor* pVictim = ActorOf(acKill.Victim);
    if (!pVictim || pVictim->IsDeleted())
        return;
    if (pVictim->actorState.IsDeadOrDying())
        pVictim->GetExtension()->KillQueued = false;
    else
        pVictim->KillNow(ActorOf(acKill.Killer), acKill.OnOwnersWord);
}
} // namespace

namespace FrameStartKills
{
/**
 * Queue an actor to be killed at the start of the next frame (ActorExtension::KillQueued until then).
 * Whether it is a copy, which dies on its owner's word, is taken now: this game can come to run it before the frame starts.
 *
 * @param apActor The actor.
 * @param apKiller Its killer, or null.
 */
void Queue(Actor* apActor, const Actor* apKiller) noexcept
{
    ActorExtension* pExtension = apActor->GetExtension();
    const Kill cKill{apActor->GetHandle().handle.iBits, apKiller ? apKiller->GetHandle().handle.iBits : 0, pExtension->IsRemote()};
    std::scoped_lock lock(s_lock);
    pExtension->KillQueued = true;
    s_kills.push_back(cKill);
}

/**
 * Call off the kills of a copy that were asked for on its owner's word, as its owner's game has it alive again.
 * A kill of this game's own, such as another player's blow on an NPC it runs, stays.
 *
 * @param apActor The copy.
 */
void CallOff(Actor* apActor) noexcept
{
    if (!apActor->IsAboutToDie())
        return;
    const uint32_t cVictim = apActor->GetHandle().handle.iBits;
    std::scoped_lock lock(s_lock);
    std::erase_if(s_kills, [cVictim](const Kill& acKill) { return acKill.Victim == cVictim && acKill.OnOwnersWord; });
    apActor->GetExtension()->KillQueued = std::any_of(s_kills.begin(), s_kills.end(), [cVictim](const Kill& acKill) { return acKill.Victim == cVictim; });
}

/**
 * Kill the actors queued since the last frame.
 * Called on the main thread at the start of a frame.
 */
void CarryOut() noexcept
{
    std::vector<Kill> kills;
    {
        std::scoped_lock lock(s_lock);
        kills.swap(s_kills);
    }
    if (IsProcessExiting())
        return;

    for (const Kill& acKill : kills)
        CarryOutKill(acKill);
}
} // namespace FrameStartKills
