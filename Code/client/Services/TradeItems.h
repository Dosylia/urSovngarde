#pragma once

#include <Structs/TradeOffer.h>

struct TESObjectREFR;
class TradeEscrow;

/** Moving a trade's items in and out of the player's inventory, so that nothing is lost or doubled. */
namespace TradeItems
{
/**
 * Count how many of an entry's items an inventory holds, extra data included: a worn stack never counts for an unworn offer.
 *
 * @param acHolder The reference whose inventory is counted.
 * @param acEntry The items looked for; its count is not compared.
 * @return How many it holds.
 */
int64_t CountHeld(const TESObjectREFR& acHolder, const Inventory::Entry& acEntry) noexcept;

/**
 * Take a whole offer out of an inventory, or nothing at all: everything is checked first, and a removal that comes up short stops it.
 * What is taken out is noted in the escrow as it goes, so it can be given back later whatever happens to the connection.
 *
 * @param aHolder The reference whose inventory gives the offer: the player.
 * @param acOffer The offer, as the server kept it.
 * @param aEscrow The escrow of this exchange, already begun.
 * @return True when the whole offer is out; false when something was missing or a removal came up short, and the escrow holds what to give back.
 */
bool TakeOut(TESObjectREFR& aHolder, const TradeOffer& acOffer, TradeEscrow& aEscrow) noexcept;

/**
 * Add items to an inventory, never worn and never as quest items, whatever the sender's game had them as.
 *
 * @param aHolder The reference whose inventory gets them: the player.
 * @param acItems The items.
 */
void Give(TESObjectREFR& aHolder, const TradeOffer& acItems) noexcept;
} // namespace TradeItems
