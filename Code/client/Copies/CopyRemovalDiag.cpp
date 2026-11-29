#include <TiltedOnlinePCH.h>

#include <Copies/CopyRemovalDiag.h>

#include <Actor.h>
#include <PlayerCharacter.h>
#include <Forms/TESObjectCELL.h>
#include <Games/TES.h>

namespace
{
// The distance logged when there is no player to measure from.
constexpr float kNoPlayerDistance = -1.f;

/**
 * Check if the game runs an actor in high process, the list of actors it updates fully every frame.
 *
 * @param apActor The actor; never null.
 * @return True when its handle is in the game's high-process list; false when it is not, or when the game has no process lists yet.
 */
bool IsInHighProcess(const Actor* apActor) noexcept
{
    const ProcessLists* pProcessLists = ProcessLists::Get();
    if (!pProcessLists)
        return false;
    const uint32_t cHandle = apActor->GetHandle().handle.iBits;
    for (uint32_t i = 0; i < pProcessLists->highActorHandleArray.length; ++i)
    {
        if (pProcessLists->highActorHandleArray[i] == cHandle)
            return true;
    }
    return false;
}

/**
 * Measure how far an actor stands from the player.
 *
 * @param apActor The actor; never null.
 * @return The distance, in game units; kNoPlayerDistance when there is no player.
 */
float UnitsFromPlayer(const Actor* apActor) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return kNoPlayerDistance;
    return glm::distance(static_cast<glm::vec3>(apActor->position), static_cast<glm::vec3>(pPlayer->position));
}

/**
 * Name a removal in the words of the log.
 *
 * @param aPath The removal that queued a copy.
 * @return "server", "discovery" or "leftover"; "unknown" for a value outside the list.
 */
const char* DescribeRemovalPath(const CopyRemovalDiag::RemovalPath aPath) noexcept
{
    switch (aPath)
    {
    case CopyRemovalDiag::RemovalPath::Server:
        return "server";
    case CopyRemovalDiag::RemovalPath::Discovery:
        return "discovery";
    case CopyRemovalDiag::RemovalPath::Leftover:
        return "leftover";
    }
    return "unknown";
}

/**
 * Say what a waiting copy's handle was found to name, in the words of the log.
 *
 * @param apFound What the handle names now; null when the game has freed the copy.
 * @return "gone from the game", "marked deleted" or "no longer a temporary actor".
 */
const char* DescribeFound(const Actor* apFound) noexcept
{
    if (!apFound)
        return "gone from the game";
    if (apFound->IsDeleted())
        return "marked deleted";
    return "no longer a temporary actor";
}
} // namespace

namespace CopyRemovalDiag
{
/**
 * Describe where a copy stands, for a log line.
 * The text names its cell, whether that cell is attached, whether the game runs the copy in high process, whether it is dead or dying, and its distance to the player.
 *
 * @param apActor The copy; never null.
 * @return "cell <id>, attached <bool>, in high process <bool>, dead or dying <bool>, <n> units from the player"; cell 0 when it has none, -1 units when there is no player.
 */
std::string DescribePlace(const Actor* apActor) noexcept
{
    const TESObjectCELL* pCell = apActor->GetParentCellEx();
    const uint32_t cCellId = pCell ? pCell->formID : 0;
    const bool cAttached = pCell && pCell->IsAttached();
    return fmt::format("cell {:X}, attached {}, in high process {}, dead or dying {}, {:.0f} units from the player", cCellId, cAttached, IsInHighProcess(apActor),
                       apActor->actorState.IsDeadOrDying(), UnitsFromPlayer(apActor));
}

/**
 * Log where a copy of ours stands as it is removed with its 3D still on.
 *
 * @param apActor The copy; never null.
 */
void LogRemovedWith3D(const Actor* apActor) noexcept
{
    spdlog::info("CopyPlace: {:X} removed with its 3D; {}", apActor->formID, DescribePlace(apActor));
}

/**
 * Log a waiting copy found gone before its wait ended: which removal queued it, what it was found as, and how long after it was queued.
 *
 * @param aFormId The form id the copy had when it was queued.
 * @param apFound What its handle names now; null when the game has freed it.
 * @param aQueuedBy The removal that queued it.
 * @param aWaitedMs Milliseconds since it was queued, or since it last came back with its cell; up to 250 ms late, as the list is checked that often.
 */
void LogGoneWhileWaiting(const uint32_t aFormId, const Actor* apFound, const RemovalPath aQueuedBy, const uint32_t aWaitedMs) noexcept
{
    spdlog::info("CopyWait: {:X} (queued by {}) found {} {} ms after it was queued; dropped from the waiting list", aFormId, DescribeRemovalPath(aQueuedBy),
                 DescribeFound(apFound), aWaitedMs);
}
} // namespace CopyRemovalDiag
