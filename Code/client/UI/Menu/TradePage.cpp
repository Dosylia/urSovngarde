#include <UI/Menu/TradePage.h>

#include <Messages/NotifyTradeState.h>
#include <Services/JsonText.h>
#include <Services/OverlayService.h>

#include <Components/TESValueForm.h>
#include <Components/TESWeightForm.h>
#include <Forms/AlchemyItem.h>
#include <Forms/TESForm.h>
#include <Games/Skyrim/TESObjectREFR.h>
#include <World.h>

#include <OverlayApp.hpp>
#include <include/cef_values.h>

#include <algorithm>

namespace
{
//! Gold's form id in Skyrim.esm, listed first.
constexpr uint32_t kGoldFormId = 0xF;

/**
 * Find this game's form of an item that is no brew.
 *
 * @param acId The item's id as the server numbers it.
 * @return The form, or null when this game has no such item.
 */
const TESForm* LocalForm(const GameId& acId) noexcept
{
    const Inventory::PotionData cNoBrew{};
    const BrewedItem cNone(cNoBrew);
    return TESObjectREFR::GetGameItem(acId, cNone);
}

/**
 * Give the trade window's category of an item's form, or nothing for a kind it does not show.
 *
 * @param aType The form's kind.
 * @return weapons, apparel, potions, ingredients, books or misc; empty for a kind a trade does not offer.
 */
std::string CategoryOf(const FormType aType) noexcept
{
    switch (aType)
    {
    case FormType::Weapon:
    case FormType::Ammo: return "weapons";
    case FormType::Armor: return "apparel";
    case FormType::Alchemy: return "potions";
    case FormType::Ingredient: return "ingredients";
    case FormType::Book:
    case FormType::Scroll: return "books";
    case FormType::Misc:
    case FormType::Key:
    case FormType::SoulGem:
    case FormType::Light: return "misc";
    default: return {};
    }
}

/**
 * Give the name an entry shows: the item's name in this game, or the kind of brew for a brew, whose form this game may not have yet.
 *
 * @param acEntry The entry.
 * @return The name; "an unknown item" when this game has no such item.
 */
std::string NameOf(const Inventory::Entry& acEntry) noexcept
{
    if (!acEntry.BrewedPotion.IsEmpty())
        return acEntry.BrewedPotion.IsPoison ? "Brewed poison" : "Brewed potion";
    const TESForm* pForm = LocalForm(acEntry.BaseId);
    const char* pName = pForm ? pForm->GetName() : nullptr;
    return pName && *pName ? pName : "an unknown item";
}

/**
 * Write an entry's marks for the page: what its extra data makes it, which a trade keeps.
 *
 * @param acEntry The entry.
 * @return A JSON array of words, such as ["tempered","enchanted"].
 */
std::string MarksJson(const Inventory::Entry& acEntry)
{
    std::vector<const char*> marks;
    if (acEntry.ExtraHealth > 0.f)
        marks.push_back("tempered");
    if (acEntry.ExtraEnchantId)
        marks.push_back("enchanted");
    if (acEntry.ExtraPoisonId)
        marks.push_back("poisoned");
    if (!acEntry.BrewedPotion.IsEmpty())
        marks.push_back("brewed");

    std::string json = "[";
    for (size_t i = 0; i < marks.size(); ++i)
        json += (i ? ",\"" : "\"") + std::string(marks[i]) + "\"";
    return json + "]";
}

/**
 * Tell whether an entry is gold, which the list puts first and the page marks with a coin.
 *
 * @param acEntry The entry.
 * @return True for the game's own gold.
 */
bool IsGold(const Inventory::Entry& acEntry) noexcept
{
    return acEntry.BaseId.BaseId == kGoldFormId && acEntry.BaseId.ModId == 0;
}

/**
 * Find the gold value of one of an entry's items, from its base form here.
 * Potions and ingredients work theirs out from their effects, so they have none to read.
 *
 * @param acEntry The entry.
 * @return The value of one; -1 when it cannot be read.
 */
int32_t ValueOf(const Inventory::Entry& acEntry) noexcept
{
    TESForm* pForm = acEntry.BrewedPotion.IsEmpty() ? const_cast<TESForm*>(LocalForm(acEntry.BaseId)) : nullptr;
    const TESValueForm* pValue = pForm ? Cast<TESValueForm>(pForm) : nullptr;
    return pValue ? pValue->value : -1;
}

/**
 * Find the weight of one of an entry's items, from its base form here.
 *
 * @param acEntry The entry.
 * @return The weight of one; 0 when it cannot be read.
 */
float WeightOf(const Inventory::Entry& acEntry) noexcept
{
    TESForm* pForm = acEntry.BrewedPotion.IsEmpty() ? const_cast<TESForm*>(LocalForm(acEntry.BaseId)) : nullptr;
    const TESWeightForm* pWeight = pForm ? Cast<TESWeightForm>(pForm) : nullptr;
    return pWeight ? pWeight->weight : 0.f;
}

/**
 * Write what every stack the page lists carries: its name, value and weight of one, whether it is gold, and marks.
 *
 * @param acEntry The stack.
 * @return The JSON fields, without braces.
 */
std::string StackFields(const Inventory::Entry& acEntry)
{
    return fmt::format("\"name\":{},\"value\":{},\"weight\":{},\"gold\":{},\"marks\":{}", JsonQuoted(NameOf(acEntry)), ValueOf(acEntry), WeightOf(acEntry),
                       IsGold(acEntry) ? "true" : "false", MarksJson(acEntry));
}

/**
 * Write the entries of an offer for the page.
 *
 * @param acOffer The offer.
 * @return A JSON array of {name, count, value, weight, marks}.
 */
std::string OfferJson(const TradeOffer& acOffer)
{
    std::string json = "[";
    for (size_t i = 0; i < acOffer.Entries.size(); ++i)
    {
        const Inventory::Entry& cEntry = acOffer.Entries[i];
        json += fmt::format("{}{{\"count\":{},{}}}", i ? "," : "", cEntry.Count, StackFields(cEntry));
    }
    return json + "]";
}

/**
 * Count how much of each tradable stack the player's offer already holds.
 * Each offered entry counts towards the first stack it matches.
 *
 * @param acTradable The stacks.
 * @param acOwnOffer The player's offer.
 * @return The offered count per stack, in the stacks' order.
 */
std::vector<int32_t> OfferedCounts(const std::vector<TradePage::TradableItem>& acTradable, const TradeOffer& acOwnOffer)
{
    std::vector<int32_t> counts(acTradable.size(), 0);
    for (const Inventory::Entry& cOffered : acOwnOffer.Entries)
    {
        for (size_t i = 0; i < acTradable.size(); ++i)
        {
            if (!acTradable[i].Entry.CanBeMerged(cOffered))
                continue;
            counts[i] += cOffered.Count;
            break;
        }
    }
    return counts;
}

/**
 * Write the player's tradable stacks for the page.
 * Each stack carries how much of it is offered, so the page's picks follow the list when it changes.
 *
 * @param acTradable The stacks.
 * @param acOwnOffer The player's offer.
 * @return A JSON array of {index, count, offered, category, name, value, weight, marks}.
 */
std::string TradableJson(const std::vector<TradePage::TradableItem>& acTradable, const TradeOffer& acOwnOffer)
{
    const std::vector<int32_t> cOffered = OfferedCounts(acTradable, acOwnOffer);
    std::string json = "[";
    for (size_t i = 0; i < acTradable.size(); ++i)
    {
        const TradePage::TradableItem& cItem = acTradable[i];
        json += fmt::format("{}{{\"index\":{},\"count\":{},\"offered\":{},\"category\":{},{}}}", i ? "," : "", i, cItem.Entry.Count, cOffered[i], JsonQuoted(cItem.Category),
                            StackFields(cItem.Entry));
    }
    return json + "]";
}

/**
 * Send an event to the menu page.
 *
 * @param acpName The event's name, as the page listens for it.
 * @param apArguments Its arguments.
 */
void Send(const char* acpName, CefRefPtr<CefListValue> apArguments) noexcept
{
    OverlayApp* pOverlay = World::Get().GetOverlayService().GetOverlayApp();
    if (pOverlay)
        pOverlay->ExecuteAsync(acpName, apArguments);
}

/**
 * Name an end reason as the page's texts do (COMPONENT.TRADE.END.<key>), apart from the log's words.
 *
 * @param aReason Why the trade ended.
 * @return The text key.
 */
const char* PageKeyOf(const TradeEnd aReason) noexcept
{
    switch (aReason)
    {
    case TradeEnd::kCompleted: return "COMPLETED";
    case TradeEnd::kCancelled: return "CANCELLED";
    case TradeEnd::kDeclined: return "DECLINED";
    case TradeEnd::kBusy: return "BUSY";
    case TradeEnd::kExpired: return "EXPIRED";
    case TradeEnd::kTooFar: return "TOO_FAR";
    case TradeEnd::kLeft: return "PARTNER_LEFT";
    case TradeEnd::kIdle: return "IDLE";
    case TradeEnd::kFailed: return "FAILED";
    case TradeEnd::kInCombat: return "IN_COMBAT";
    default: return "UNKNOWN";
    }
}

/**
 * Send the page the end of a trade or invitation.
 *
 * @param acpReasonKey Why it ended, as the page's text key.
 * @param aPartnerId The other player's server id; 0 when unknown.
 * @param aTradeId The trade that ended; 0 for an invitation.
 */
void SendEndedWithKey(const char* acpReasonKey, const uint32_t aPartnerId, const uint32_t aTradeId) noexcept
{
    auto pArguments = CefListValue::Create();
    pArguments->SetString(0, acpReasonKey);
    pArguments->SetInt(1, static_cast<int>(aPartnerId));
    pArguments->SetInt(2, static_cast<int>(aTradeId));
    Send("tradeEnded", pArguments);
}

} // namespace

/**
 * List the stacks of an inventory a trade may offer: neither worn nor quest items, of the kinds a trade window shows, gold first.
 *
 * @param acInventory The player's inventory.
 * @return The stacks, in the order the page shows them.
 */
std::vector<TradePage::TradableItem> TradePage::ListTradable(const Inventory& acInventory) noexcept
{
    std::vector<TradableItem> items;
    for (const Inventory::Entry& cEntry : acInventory.Entries)
    {
        // The server's own rule: a stack it would drop from the offer is never listed.
        if (!TradeOffer::IsTradable(cEntry))
            continue;
        const TESForm* pForm = cEntry.BrewedPotion.IsEmpty() ? LocalForm(cEntry.BaseId) : nullptr;
        const std::string cCategory = cEntry.BrewedPotion.IsEmpty() ? (pForm ? CategoryOf(pForm->formType) : std::string{}) : "potions";
        if (cCategory.empty())
            continue;
        items.push_back(TradableItem{cEntry, NameOf(cEntry), cCategory});
    }

    // Gold first, the rest by name.
    std::stable_sort(items.begin(), items.end(), [](const TradableItem& acLeft, const TradableItem& acRight) {
        const bool cLeftGold = IsGold(acLeft.Entry);
        if (cLeftGold != IsGold(acRight.Entry))
            return cLeftGold;
        return acLeft.Name < acRight.Name;
    });
    return items;
}

/**
 * Tell the page that a player asks to trade.
 *
 * @param aInviterId The other player's server id.
 */
void TradePage::SendInvited(const uint32_t aInviterId) noexcept
{
    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, static_cast<int>(aInviterId));
    Send("tradeInvited", pArguments);
}

/**
 * Tell the page where the open trade stands, with the player's tradable stacks.
 *
 * @param acState The trade's state from the server.
 * @param acTradable The player's tradable stacks.
 */
void TradePage::SendState(const NotifyTradeState& acState, const std::vector<TradableItem>& acTradable) noexcept
{
    const std::string cJson = fmt::format("{{\"tradeId\":{},\"partnerId\":{},\"revision\":{},\"own\":{},\"partner\":{},\"ownConfirmed\":{},\"partnerConfirmed\":{},\"tradable\":{}}}",
                                          acState.TradeId, acState.PartnerId, acState.Revision, OfferJson(acState.OwnOffer), OfferJson(acState.PartnerOffer),
                                          acState.OwnConfirmed ? "true" : "false", acState.PartnerConfirmed ? "true" : "false", TradableJson(acTradable, acState.OwnOffer));
    auto pArguments = CefListValue::Create();
    pArguments->SetString(0, cJson);
    Send("tradeState", pArguments);
}

/**
 * Tell the page the exchange has started, so the window locks until it ends.
 */
void TradePage::SendExchanging() noexcept
{
    Send("tradeExchanging", CefListValue::Create());
}

/**
 * Tell the page the trade or invitation ended.
 *
 * @param aReason Why it ended.
 * @param aPartnerId The other player's server id.
 * @param aTradeId The trade that ended; 0 for an invitation, so the page leaves an open trade alone.
 */
void TradePage::SendEnded(const TradeEnd aReason, const uint32_t aPartnerId, const uint32_t aTradeId) noexcept
{
    SendEndedWithKey(PageKeyOf(aReason), aPartnerId, aTradeId);
}

/**
 * Tell the page the connection to the server is gone, so it closes the trade window.
 *
 * @param aTradeId The trade that was open; 0 for none.
 */
void TradePage::SendConnectionLost(const uint32_t aTradeId) noexcept
{
    SendEndedWithKey("DISCONNECTED", 0, aTradeId);
}
