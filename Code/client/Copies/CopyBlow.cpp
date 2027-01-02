#include <TiltedOnlinePCH.h>

#include <Copies/CopyBlow.h>

#include <Actor.h>
#include <Copies/CopyBlowRule.h>
#include <Games/ActorExtension.h>
#include <Helpers/Throttle.h>

#include <mutex>

namespace
{
/**
 * Log a blow that was left out, at most once a second: a swing can land several times in a row.
 * Blows arrive on job threads, so the throttle has a lock.
 *
 * @param aHitterId The player copy that struck.
 * @param aTargetId Who it landed on.
 */
void LogLeftOut(const uint32_t aHitterId, const uint32_t aTargetId) noexcept
{
    static std::mutex s_lock;
    static Throttle s_lines(std::chrono::seconds(1));

    std::scoped_lock lock(s_lock);
    if (s_lines.TakeTurn())
        spdlog::info("CopyBlow: player copy {:X} struck {:X}, no enemy of theirs, in this game alone; left out, as their own game decides whom they hit", aHitterId, aTargetId);
}
} // namespace

namespace CopyBlow
{
/**
 * Check whether this game lets a blow go, before any of it happens: no sound, no blood, no crime and no fight.
 *
 * @param apHitter Who strikes it.
 * @param apTarget Who it lands on.
 * @return True when the blow is left out.
 */
bool IsLeftOut(Actor* apHitter, Actor* apTarget) noexcept
{
    const ActorExtension* pHitter = apHitter ? apHitter->GetExtension() : nullptr;
    const ActorExtension* pTarget = apTarget ? apTarget->GetExtension() : nullptr;
    if (!pHitter || !pTarget)
        return false;

    CopyBlowRule::Blow blow{.IsByPlayerCopy = pHitter->IsRemotePlayer(), .IsTargetRunHere = pTarget->IsLocal(), .IsOnPlayer = pTarget->IsPlayer()};
    // The game is asked who is an enemy only for a blow the rest of the rule would leave out.
    if (!CopyBlowRule::IsLeftOut(blow))
        return false;
    blow.IsOnEnemy = apTarget->IsHostileToActor(apHitter);
    if (!CopyBlowRule::IsLeftOut(blow))
        return false;

    LogLeftOut(apHitter->formID, apTarget->formID);
    return true;
}
} // namespace CopyBlow
