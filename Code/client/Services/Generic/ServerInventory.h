#pragma once

struct Actor;
struct Inventory;
struct TransportService;

/**
 * Brings the server's list of what an actor carries in line with what it carries in this game.
 * The server otherwise hears only of changes, so a list gone wrong stays wrong.
 */
namespace ServerInventory
{
/**
 * Send the server, per kind of item (same base, same extra data), the count difference as an ordinary inventory change.
 * The server applies each to its list and relays it to the other players.
 *
 * @param aTransport The connection to the server.
 * @param apActor The actor whose inventory is the right one.
 * @param aServerId Its server id.
 * @param aOwnershipEpoch The ownership epoch the server has for it.
 * @param acServerInventory What the server has it carrying.
 */
void SendDifference(const TransportService& aTransport, Actor* apActor, uint32_t aServerId, uint32_t aOwnershipEpoch, const Inventory& acServerInventory) noexcept;

/**
 * Send the server everything this game's player carries, to replace its list.
 * Called when a save has loaded; does nothing while not connected.
 *
 * @param aTransport The connection to the server.
 */
void SendOwn(const TransportService& aTransport) noexcept;
} // namespace ServerInventory
