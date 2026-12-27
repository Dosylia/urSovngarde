#include <Services/TradeItems.h>

#include <Services/TradeEscrow.h>

#include <Games/Skyrim/TESObjectREFR.h>

/**
 * Count how many of an entry's items an inventory holds, extra data included: a worn stack never counts for an unworn offer.
 *
 * @param acHolder The reference whose inventory is counted.
 * @param acEntry The items looked for; its count is not compared.
 * @return How many it holds.
 */
int64_t TradeItems::CountHeld(const TESObjectREFR& acHolder, const Inventory::Entry& acEntry) noexcept
{
    return acHolder.CountMatchingItems(acEntry);
}

/**
 * Take a whole offer out of an inventory, or nothing at all: everything is checked first, and a removal that comes up short stops it.
 * What is taken out is noted in the escrow as it goes, so the caller can give it back, now or after a lost connection.
 *
 * @param aHolder The reference whose inventory gives the offer: the player.
 * @param acOffer The offer, as the server kept it.
 * @param aEscrow The escrow of this exchange, already begun.
 * @return True when the whole offer is out; false when something was missing or a removal came up short, and the escrow holds what to give back.
 */
bool TradeItems::TakeOut(TESObjectREFR& aHolder, const TradeOffer& acOffer, TradeEscrow& aEscrow) noexcept
{
    for (const Inventory::Entry& cEntry : acOffer.Entries)
    {
        const int64_t cHeld = CountHeld(aHolder, cEntry);
        if (cHeld < cEntry.Count)
        {
            spdlog::info("Trade: {:X}:{:X} is offered {} times but held {} times; nothing is taken out", cEntry.BaseId.ModId, cEntry.BaseId.BaseId, cEntry.Count, cHeld);
            return false;
        }
    }

    for (const Inventory::Entry& cEntry : acOffer.Entries)
    {
        const int32_t cTaken = aHolder.RemoveMatchingItems(cEntry);
        aEscrow.NoteTaken(cEntry, cTaken);
        if (cTaken < cEntry.Count)
        {
            spdlog::warn("Trade: took out {} of {} of {:X}:{:X}; everything taken goes back", cTaken, cEntry.Count, cEntry.BaseId.ModId, cEntry.BaseId.BaseId);
            return false;
        }
    }
    return true;
}

/**
 * Add items to an inventory, never worn and never as quest items, whatever the sender's game had them as.
 *
 * @param aHolder The reference whose inventory gets them: the player.
 * @param acItems The items.
 */
void TradeItems::Give(TESObjectREFR& aHolder, const TradeOffer& acItems) noexcept
{
    for (Inventory::Entry entry : acItems.Entries)
    {
        // A worn entry would be equipped as it is added, and a quest item could never be dropped again.
        entry.ExtraWorn = false;
        entry.ExtraWornLeft = false;
        entry.IsQuestItem = false;
        aHolder.AddOrRemoveItem(entry);
    }
}
