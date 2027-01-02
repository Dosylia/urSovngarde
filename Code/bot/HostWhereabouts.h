#pragma once

#include <EncodingPch.h>

#include <Messages/NotifyPlayerWhereabouts.h>

#include <cstdint>

/**
 * Where the host is, read from the server's whereabouts of every player (sent every two seconds, for map markers).
 * A bot that waits at a guessed position never sees a host inside a town's own worldspace or an interior;
 * the whereabouts say where to look instead.
 */
namespace HostWhereabouts
{
/**
 * The host's entry: the lowest player id other than this bot's, as the host connected first.
 *
 * @param acMessage The whereabouts the server sent.
 * @param aOwnPlayerId This bot's player id, left out.
 * @return The host's entry, or null when the message names no other player.
 */
const NotifyPlayerWhereabouts::Entry* FindHost(const NotifyPlayerWhereabouts& acMessage, uint32_t aOwnPlayerId) noexcept;

/**
 * Check if two entries put a player in the same place, as far as where to look goes.
 *
 * @param acA One entry.
 * @param acB The other.
 * @return True when both have the same worldspace and cell.
 */
bool IsSamePlace(const NotifyPlayerWhereabouts::Entry& acA, const NotifyPlayerWhereabouts::Entry& acB) noexcept;

/**
 * Check if an entry puts its player somewhere other than a cell, so a watcher there no longer gets their moves.
 *
 * @param acEntry The player's entry.
 * @param acCell The cell the watcher is in.
 * @param acWorldSpace The watcher's worldspace, empty indoors.
 * @return True when the entry's cell or worldspace differs.
 */
bool IsElsewhere(const NotifyPlayerWhereabouts::Entry& acEntry, const GameId& acCell, const GameId& acWorldSpace) noexcept;

/**
 * Check if the host only walked over an outdoor cell border, so a bot near them has nowhere to go: no player jumps when another crosses one.
 *
 * @param acHostWorldSpace The worldspace the host is in now, empty indoors.
 * @param acWorldSpace The bot's worldspace, empty indoors.
 * @param aDistance How far apart the two stand.
 * @return True when both are outdoors in the same worldspace and near each other.
 */
bool IsStillBeside(const GameId& acHostWorldSpace, const GameId& acWorldSpace, float aDistance) noexcept;
} // namespace HostWhereabouts
