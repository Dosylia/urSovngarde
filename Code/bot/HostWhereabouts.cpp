#include "HostWhereabouts.h"

namespace HostWhereabouts
{
/**
 * The host's entry: the lowest player id other than this bot's, as the host connected first.
 *
 * @param acMessage The whereabouts the server sent.
 * @param aOwnPlayerId This bot's player id, left out.
 * @return The host's entry, or null when the message names no other player.
 */
const NotifyPlayerWhereabouts::Entry* FindHost(const NotifyPlayerWhereabouts& acMessage, const uint32_t aOwnPlayerId) noexcept
{
    const NotifyPlayerWhereabouts::Entry* pHost = nullptr;
    for (const auto& entry : acMessage.Players)
    {
        if (entry.PlayerId == aOwnPlayerId)
            continue;
        if (!pHost || entry.PlayerId < pHost->PlayerId)
            pHost = &entry;
    }
    return pHost;
}

/**
 * Check if two entries put a player in the same place, as far as where to look goes.
 *
 * @param acA One entry.
 * @param acB The other.
 * @return True when both have the same worldspace and cell.
 */
bool IsSamePlace(const NotifyPlayerWhereabouts::Entry& acA, const NotifyPlayerWhereabouts::Entry& acB) noexcept
{
    return acA.WorldSpaceId == acB.WorldSpaceId && acA.CellId == acB.CellId;
}

/**
 * Check if an entry puts its player somewhere other than a cell, so a watcher there no longer gets their moves.
 *
 * @param acEntry The player's entry.
 * @param acCell The cell the watcher is in.
 * @param acWorldSpace The watcher's worldspace, empty indoors.
 * @return True when the entry's cell or worldspace differs.
 */
bool IsElsewhere(const NotifyPlayerWhereabouts::Entry& acEntry, const GameId& acCell, const GameId& acWorldSpace) noexcept
{
    return !(acEntry.CellId == acCell && acEntry.WorldSpaceId == acWorldSpace);
}
} // namespace HostWhereabouts
