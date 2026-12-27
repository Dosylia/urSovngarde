#include <TiltedOnlinePCH.h>

#include <Services/Generic/ServerInventory.h>

#include <World.h>
#include <Services/TransportService.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/RequestSetOwnInventory.h>
#include <Structs/Inventory.h>
#include <Actor.h>
#include <PlayerCharacter.h>

namespace
{
/**
 * How many of one kind of item an inventory holds, over all the entries that can be merged with it.
 *
 * @param acInventory The inventory.
 * @param acKind The kind of item.
 * @return The count.
 */
int32_t CountOf(const Inventory& acInventory, const Inventory::Entry& acKind) noexcept
{
    int32_t count = 0;
    for (const auto& entry : acInventory.Entries)
        if (entry.CanBeMerged(acKind))
            count += entry.Count;
    return count;
}
} // namespace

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
void SendDifference(const TransportService& aTransport, Actor* apActor, const uint32_t aServerId, const uint32_t aOwnershipEpoch, const Inventory& acServerInventory) noexcept
{
    if (!apActor || !aTransport.IsConnected())
        return;

    const Inventory mine = apActor->GetActorInventory();
    TiltedPhoques::Vector<Inventory::Entry> done;
    const auto alreadyDone = [&done](const Inventory::Entry& acKind)
    { return std::any_of(done.begin(), done.end(), [&acKind](const Inventory::Entry& acDone) { return acDone.CanBeMerged(acKind); }); };

    int32_t added = 0, removed = 0;
    for (const Inventory* pSide : {&mine, &acServerInventory})
    {
        for (const auto& kind : pSide->Entries)
        {
            if (alreadyDone(kind))
                continue;
            done.push_back(kind);
            const int32_t difference = CountOf(mine, kind) - CountOf(acServerInventory, kind);
            if (difference == 0)
                continue;

            RequestInventoryChanges request;
            request.ServerId = aServerId;
            request.OwnershipEpoch = aOwnershipEpoch;
            request.Item = kind;
            request.Item.Count = difference;
            request.Drop = false;
            request.UpdateClients = true;
            aTransport.Send(request);
            if (difference > 0)
                ++added;
            else
                ++removed;
        }
    }

    spdlog::info("Inventory of {:X}: the server's list put right ({} kinds of item added there, {} taken away)", apActor->formID, added, removed);
}

/**
 * Send the server everything this game's player carries, to replace its list.
 * Called when a save has loaded; does nothing while not connected.
 *
 * @param aTransport The connection to the server.
 */
void SendOwn(const TransportService& aTransport) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !aTransport.IsConnected())
        return;

    RequestSetOwnInventory request;
    request.Content = pPlayer->GetActorInventory();
    aTransport.Send(request);
    spdlog::info("Loaded a save: sent the server the {} entries the player carries", request.Content.Entries.size());
}
} // namespace ServerInventory
