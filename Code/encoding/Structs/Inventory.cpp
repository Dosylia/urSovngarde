#include <Structs/Inventory.h>
#include <DecodeGuard.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

namespace
{
//! Most effects one brew or enchantment carries in a message; a larger count fails the whole message.
//! A brew of three ingredients, or an enchantment, has a handful at most; the cap is far above any real one.
constexpr uint64_t kMaxEffects = 32;
} // namespace

void Inventory::EffectItem::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteFloat(aWriter, Magnitude);
    Serialization::WriteVarInt(aWriter, Area);
    Serialization::WriteVarInt(aWriter, Duration);
    Serialization::WriteFloat(aWriter, RawCost);
    EffectId.Serialize(aWriter);
}

void Inventory::EffectItem::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Magnitude = Serialization::ReadFloat(aReader);
    Area = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Duration = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    RawCost = Serialization::ReadFloat(aReader);
    EffectId.Deserialize(aReader);
}

/**
 * Whether two effects are the same in every value: the same brew made in two games has equal effects.
 *
 * @param acRhs The other effect.
 * @return True when the magic effect, magnitude, area, duration and cost all match.
 */
bool Inventory::EffectItem::operator==(const EffectItem& acRhs) const noexcept
{
    return Magnitude == acRhs.Magnitude && Area == acRhs.Area && Duration == acRhs.Duration && RawCost == acRhs.RawCost && EffectId == acRhs.EffectId;
}

/**
 * Whether two brews are the same: both potions or both poisons, with equal effects in the same order.
 *
 * @param acRhs The other brew.
 * @return True when they match.
 */
bool Inventory::PotionData::operator==(const PotionData& acRhs) const noexcept
{
    return IsPoison == acRhs.IsPoison && Effects == acRhs.Effects;
}

/**
 * Write the brew: its effect count, then, when there are effects, whether it is a poison and the effects.
 *
 * @param aWriter Where it is written.
 */
void Inventory::PotionData::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    // The count first: an item that is no brew, as nearly every item is, costs one byte.
    Serialization::WriteVarInt(aWriter, Effects.size());
    if (Effects.empty())
        return;

    Serialization::WriteBool(aWriter, IsPoison);
    for (const EffectItem& effect : Effects)
        effect.Serialize(aWriter);
}

/**
 * Read a brew written by Serialize; a count above any real brew fails the whole message (DecodeGuard).
 *
 * @param aReader Where it is read from.
 */
void Inventory::PotionData::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    const uint64_t cCount = Serialization::ReadVarInt(aReader);
    Effects.clear();
    IsPoison = false;
    if (cCount == 0 || !DecodeGuard::Within(cCount, kMaxEffects))
        return;

    IsPoison = Serialization::ReadBool(aReader);
    for (uint64_t i = 0; i < cCount; ++i)
    {
        EffectItem effect;
        effect.Deserialize(aReader);
        Effects.push_back(effect);
    }
}

/**
 * Write the entry, its brewed potion and brewed poison last.
 *
 * @param aWriter Where it is written.
 */
void Inventory::Entry::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    BaseId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Count);

    Serialization::WriteFloat(aWriter, ExtraCharge);

    ExtraEnchantId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, ExtraEnchantCharge);
    Serialization::WriteVarInt(aWriter, EnchantData.Effects.size());
    for (const EffectItem& effect : EnchantData.Effects)
    {
        effect.Serialize(aWriter);
    }

    Serialization::WriteFloat(aWriter, ExtraHealth);

    ExtraPoisonId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, ExtraPoisonCount);

    Serialization::WriteVarInt(aWriter, ExtraSoulLevel);

    Serialization::WriteBool(aWriter, EnchantData.IsWeapon);
    Serialization::WriteBool(aWriter, ExtraEnchantRemoveUnequip);
    Serialization::WriteBool(aWriter, ExtraWorn);
    Serialization::WriteBool(aWriter, ExtraWornLeft);
    Serialization::WriteBool(aWriter, IsQuestItem);

    BrewedPotion.Serialize(aWriter);
    BrewedPoison.Serialize(aWriter);
}

/**
 * Read an entry written by Serialize.
 *
 * @param aReader Where it is read from.
 */
void Inventory::Entry::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    DeserializeWithoutBrewed(aReader);
    BrewedPotion.Deserialize(aReader);
    BrewedPoison.Deserialize(aReader);
}

/**
 * Read an entry written before brewed potions travelled with it, as a server's dropped-items file of version 2 or older holds it.
 *
 * @param aReader Where the entry is read from.
 */
void Inventory::Entry::DeserializeWithoutBrewed(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    BaseId.Deserialize(aReader);
    Count = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;

    ExtraCharge = Serialization::ReadFloat(aReader);

    ExtraEnchantId.Deserialize(aReader);
    ExtraEnchantCharge = Serialization::ReadVarInt(aReader) & 0xFFFF;
    const uint64_t cEffectCount = Serialization::ReadVarInt(aReader);
    if (!DecodeGuard::Within(cEffectCount, kMaxEffects))
        return;
    EnchantData.Effects.clear();
    for (uint64_t i = 0; i < cEffectCount; i++)
    {
        EffectItem effect;
        effect.Deserialize(aReader);
        EnchantData.Effects.push_back(effect);
    }

    ExtraHealth = Serialization::ReadFloat(aReader);

    ExtraPoisonId.Deserialize(aReader);
    ExtraPoisonCount = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;

    ExtraSoulLevel = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;

    EnchantData.IsWeapon = Serialization::ReadBool(aReader);
    ExtraEnchantRemoveUnequip = Serialization::ReadBool(aReader);
    ExtraWorn = Serialization::ReadBool(aReader);
    ExtraWornLeft = Serialization::ReadBool(aReader);
    IsQuestItem = Serialization::ReadBool(aReader);
}

bool Inventory::operator==(const Inventory& acRhs) const noexcept
{
    return Entries == acRhs.Entries;
}

bool Inventory::operator!=(const Inventory& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

/**
 * Whether two entries are the same item in the same number, brew and extra data included.
 *
 * @param acRhs The other entry.
 * @return True when they match.
 */
bool Inventory::Entry::operator==(const Inventory::Entry& acRhs) const noexcept
{
    return BaseId == acRhs.BaseId && Count == acRhs.Count && BrewedPotion == acRhs.BrewedPotion && IsExtraDataEquals(acRhs);
}

bool Inventory::Entry::operator!=(const Inventory::Entry& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

void Inventory::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Entries.size());
    for (const Entry& entry : Entries)
    {
        entry.Serialize(aWriter);
    }

    CurrentMagicEquipment.Serialize(aWriter);
}

void Inventory::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    const uint64_t cCount = Serialization::ReadVarInt(aReader);
    if (!DecodeGuard::Within(cCount, DecodeGuard::kMostListEntries))
        return;
    for (uint64_t i = 0; i < cCount; i++)
    {
        Entry entry;
        entry.Deserialize(aReader);
        Entries.push_back(entry);
    }

    CurrentMagicEquipment.Deserialize(aReader);
}

std::optional<Inventory::Entry> Inventory::GetEntryById(GameId& aItemId) const noexcept
{
    auto entry = std::find_if(Entries.begin(), Entries.end(), [aItemId](auto entry) { return entry.BaseId == aItemId; });
    if (entry == Entries.end())
        return std::nullopt;

    return {*entry};
}

int32_t Inventory::GetEntryCountById(GameId& aItemId) const noexcept
{
    auto entry = GetEntryById(aItemId);
    if (!entry)
        return 0;

    return entry->Count;
}

// TODO: unit testing
void Inventory::AddOrRemoveEntry(const Entry& acEntry) noexcept
{
    auto duplicate = std::find_if(Entries.begin(), Entries.end(), [acEntry](Entry& entry) { return entry.CanBeMerged(acEntry); });

    if (duplicate != Entries.end())
    {
        duplicate->Count += acEntry.Count;
        if (duplicate->Count <= 0)
            Entries.erase(duplicate);
    }
    else
    {
        Entries.push_back(acEntry);
    }
}

void Inventory::UpdateEquipment(const Inventory& acNewInventory) noexcept
{
    while (true)
    {
        auto wornEntry = std::find_if(Entries.begin(), Entries.end(), [](auto& aEntry) { return aEntry.IsWorn(); });
        if (wornEntry == Entries.end())
            break;

        wornEntry->ExtraWorn = wornEntry->ExtraWornLeft = false;
    }

    for (const auto& newEntry : acNewInventory.Entries)
    {
        if (!newEntry.IsWorn())
            continue;

        auto entry = std::find_if(Entries.begin(), Entries.end(), [&newEntry](auto& aEntry) { return aEntry.BaseId == newEntry.BaseId; });

        // This shouldn't happen
        if (entry == Entries.end())
            continue;

        entry->ExtraWorn = newEntry.ExtraWorn;
        entry->ExtraWornLeft = newEntry.ExtraWornLeft;
    }

    CurrentMagicEquipment = acNewInventory.CurrentMagicEquipment;
}

void Inventory::RemoveByFilter(std::function<bool(const Entry&)> aFilter) noexcept
{
    Entries.erase(std::remove_if(Entries.begin(), Entries.end(), aFilter), Entries.end());
}

bool Inventory::ContainsQuestItems() const noexcept
{
    for (const auto& entry : Entries)
    {
        if (entry.IsQuestItem)
            return true;
    }
    return false;
}