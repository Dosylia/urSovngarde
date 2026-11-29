#pragma once

#include <cstdint>
#include <string>

struct Actor;

/**
 * A diagnostic, kept until its question is answered: where a removed copy of ours stands, and how it leaves the waiting list (TEMPORARY, live-copy-grid-edge).
 * The question is whether the game deletes a removed copy itself during its wait, how soon after the switch-off, and in what state the copy was.
 * The crash at SkyrimVR.exe+0x714EB2 read a copy the game had deleted 11 ms after it was switched off.
 */
namespace CopyRemovalDiag
{
/** The removal that put a copy on the waiting list. */
enum class RemovalPath
{
    Server,    // the server removed its character (CharacterService::DeleteTempActor)
    Discovery, // the game stopped running it, or the server asked to spawn it again (CharacterService::CancelServerAssignment)
    Leftover,  // a copy from the last connection, removed on connect (CharacterService::OnConnected)
};

/**
 * Describe where a copy stands, for a log line.
 * The text names its cell, whether that cell is attached, whether the game runs the copy in high process, whether it is dead or dying, and its distance to the player.
 *
 * @param apActor The copy; never null.
 * @return "cell <id>, attached <bool>, in high process <bool>, dead or dying <bool>, <n> units from the player"; cell 0 when it has none, -1 units when there is no player.
 */
std::string DescribePlace(const Actor* apActor) noexcept;

/**
 * Log where a copy of ours stands as it is removed with its 3D still on.
 *
 * @param apActor The copy; never null.
 */
void LogRemovedWith3D(const Actor* apActor) noexcept;

/**
 * Log a waiting copy found gone before its wait ended: which removal queued it, what it was found as, and how long after it was queued.
 *
 * @param aFormId The form id the copy had when it was queued.
 * @param apFound What its handle names now; null when the game has freed it.
 * @param aQueuedBy The removal that queued it.
 * @param aWaitedMs Milliseconds since it was queued, or since it last came back with its cell; up to 250 ms late, as the list is checked that often.
 */
void LogGoneWhileWaiting(uint32_t aFormId, const Actor* apFound, RemovalPath aQueuedBy, uint32_t aWaitedMs) noexcept;
} // namespace CopyRemovalDiag
