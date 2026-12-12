#pragma once

#include <Structs/TradeOffer.h>

#include <string>
#include <vector>

struct NotifyTradeState;

/** What the menu page's trade window is told: invitations, the trade's state with the player's tradable items, and its end. */
namespace TradePage
{
/** One stack the player could offer, as the trade window lists it; its index in the list is how the page names it back. */
struct TradableItem
{
    Inventory::Entry Entry{}; // the stack, its count the number held
    std::string Name;         // the item's name in this game
    std::string Category;     // weapons, apparel, potions, ingredients, books or misc
};

/**
 * List the stacks of an inventory a trade may offer: neither worn nor quest items, of the kinds a trade window shows, gold first.
 *
 * @param acInventory The player's inventory.
 * @return The stacks, in the order the page shows them.
 */
std::vector<TradableItem> ListTradable(const Inventory& acInventory) noexcept;

/**
 * Tell the page that a player asks to trade.
 *
 * @param aInviterId The other player's server id.
 */
void SendInvited(uint32_t aInviterId) noexcept;

/**
 * Tell the page where the open trade stands, with the player's tradable stacks.
 *
 * @param acState The trade's state from the server.
 * @param acTradable The player's tradable stacks.
 */
void SendState(const NotifyTradeState& acState, const std::vector<TradableItem>& acTradable) noexcept;

/**
 * Tell the page the exchange has started, so the window locks until it ends.
 */
void SendExchanging() noexcept;

/**
 * Tell the page the trade or invitation ended.
 *
 * @param aReason Why it ended.
 * @param aPartnerId The other player's server id.
 * @param aTradeId The trade that ended; 0 for an invitation, so the page leaves an open trade alone.
 */
void SendEnded(TradeEnd aReason, uint32_t aPartnerId, uint32_t aTradeId) noexcept;

/**
 * Tell the page the connection to the server is gone, so it closes the trade window.
 *
 * @param aTradeId The trade that was open; 0 for none.
 */
void SendConnectionLost(uint32_t aTradeId) noexcept;
} // namespace TradePage
