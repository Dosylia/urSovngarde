#include <Structs/TradeOffer.h>

#include <DecodeGuard.h>
#include <TiltedCore/Serialization.hpp>

#include <limits>

using TiltedPhoques::Serialization;

namespace
{
/**
 * Find the entry of the same stack already in a list.
 *
 * @param aEntries The list searched.
 * @param acEntry The entry looked for.
 * @return The entry of the same stack, or null when the list holds none.
 */
Inventory::Entry* FindSameStack(Vector<Inventory::Entry>& aEntries, const Inventory::Entry& acEntry) noexcept
{
    for (Inventory::Entry& entry : aEntries)
    {
        if (entry.CanBeMerged(acEntry))
            return &entry;
    }
    return nullptr;
}
} // namespace

/**
 * Whether an entry can go in a trade at all.
 * A form only the sender's game has must travel with what rebuilds it: a brew's effects, an enchantment's effects, a brewed poison's effects.
 *
 * @param acEntry The entry offered.
 * @return True when it may be traded.
 */
bool TradeOffer::IsTradable(const Inventory::Entry& acEntry) noexcept
{
    if (acEntry.Count <= 0 || acEntry.IsWorn() || acEntry.IsQuestItem || !acEntry.BaseId)
        return false;
    if (acEntry.BaseId.ModId == GameId::kTemporaryModId && acEntry.BrewedPotion.IsEmpty())
        return false;
    if (acEntry.ExtraEnchantId.ModId == GameId::kTemporaryModId && acEntry.EnchantData.Effects.empty())
        return false;
    if (acEntry.ExtraPoisonId.ModId == GameId::kTemporaryModId && acEntry.BrewedPoison.IsEmpty())
        return false;
    return true;
}

/**
 * Whether two offers hold the same entries in the same order.
 *
 * @param acRhs The other offer.
 * @return True when every entry matches.
 */
bool TradeOffer::operator==(const TradeOffer& acRhs) const noexcept
{
    return Entries == acRhs.Entries;
}

/**
 * Write the entry count, then each entry with its extra data.
 *
 * @param aWriter Where the offer goes.
 */
void TradeOffer::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Entries.size());
    for (const Inventory::Entry& cEntry : Entries)
        cEntry.Serialize(aWriter);
}

/**
 * Read an offer written by Serialize; a count above kMaxEntries fails the whole message.
 *
 * @param aReader Where the offer comes from.
 */
void TradeOffer::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    const auto cCount = Serialization::ReadVarInt(aReader);
    if (!DecodeGuard::Within(cCount, kMaxEntries))
        return;

    Entries.clear();
    Entries.resize(static_cast<size_t>(cCount));
    for (Inventory::Entry& entry : Entries)
        entry.Deserialize(aReader);
}

/**
 * Make the offer the server keeps: entries that cannot be traded are dropped, stacks of the same item are merged.
 * Dropped: a count of zero or less, a worn or quest item, an empty base, a form only the sender's game has with no effects to rebuild it from.
 *
 * @return The cleaned offer, at most kMaxEntries entries, in the order the entries first appeared.
 */
TradeOffer TradeOffer::Sanitized() const noexcept
{
    TradeOffer cleaned{};
    for (const Inventory::Entry& cEntry : Entries)
    {
        if (!IsTradable(cEntry))
            continue;

        // Counts come from the network: a merge that would pass the largest count keeps the stack as it is.
        if (Inventory::Entry* pSame = FindSameStack(cleaned.Entries, cEntry))
        {
            if (pSame->Count <= std::numeric_limits<int32_t>::max() - cEntry.Count)
                pSame->Count += cEntry.Count;
        }
        else if (cleaned.Entries.size() < kMaxEntries)
            cleaned.Entries.push_back(cEntry);
    }
    return cleaned;
}

/**
 * Say why a trade ended, in words for the logs.
 *
 * @param aReason Why it ended.
 * @return A few words.
 */
const char* DescribeTradeEnd(const TradeEnd aReason) noexcept
{
    switch (aReason)
    {
    case TradeEnd::kCompleted: return "completed";
    case TradeEnd::kCancelled: return "cancelled";
    case TradeEnd::kDeclined: return "declined";
    case TradeEnd::kBusy: return "busy";
    case TradeEnd::kExpired: return "invitation expired";
    case TradeEnd::kTooFar: return "too far";
    case TradeEnd::kLeft: return "partner left";
    case TradeEnd::kIdle: return "idle";
    case TradeEnd::kFailed: return "exchange failed";
    case TradeEnd::kInCombat: return "in combat";
    default: return "unknown";
    }
}
