#pragma once

#include <optional>

#include "MagicEquipment.h"

using TiltedPhoques::Buffer;
using TiltedPhoques::String;
using TiltedPhoques::Vector;

struct Inventory
{
    struct EffectItem
    {
        float Magnitude{};
        int32_t Area{};
        int32_t Duration{};
        float RawCost{};
        GameId EffectId{};

        /**
         * Whether two effects are the same in every value: the same brew made in two games has equal effects.
         *
         * @param acRhs The other effect.
         * @return True when the magic effect, magnitude, area, duration and cost all match.
         */
        bool operator==(const EffectItem& acRhs) const noexcept;

        void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
        void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
    };

    struct EnchantmentData
    {
        bool IsWeapon{};
        Vector<EffectItem> Effects{};
    };

    /** A potion or poison brewed in the sender's game, a form only that game has, so it travels as its effects; empty for every other item. */
    struct PotionData
    {
        bool IsPoison{};
        Vector<EffectItem> Effects{};

        /**
         * Whether there is no brew here: the item is not a brewed potion or poison.
         *
         * @return True when no effect is set.
         */
        [[nodiscard]] bool IsEmpty() const noexcept { return Effects.empty(); }

        /**
         * Whether two brews are the same: both potions or both poisons, with equal effects in the same order.
         *
         * @param acRhs The other brew.
         * @return True when they match.
         */
        bool operator==(const PotionData& acRhs) const noexcept;

        /**
         * Write the brew: its effect count, then, when there are effects, whether it is a poison and the effects.
         *
         * @param aWriter Where it is written.
         */
        void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;

        /**
         * Read a brew written by Serialize; a count above any real brew fails the whole message (DecodeGuard).
         *
         * @param aReader Where it is read from.
         */
        void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
    };

    struct Entry
    {
        GameId BaseId{};
        int32_t Count{};

        //! Set when the item is a potion or poison brewed in the sender's game.
        //! BaseId is then FFFFFFFF:0, so every game's copy of the same brew stacks as one item.
        PotionData BrewedPotion{};

        float ExtraCharge{};

        GameId ExtraEnchantId{};
        uint16_t ExtraEnchantCharge{};
        EnchantmentData EnchantData{};

        float ExtraHealth{};

        GameId ExtraPoisonId{};
        uint32_t ExtraPoisonCount{};
        //! Set when the poison on this weapon was brewed in the sender's game; ExtraPoisonId is then FFFFFFFF:0.
        PotionData BrewedPoison{};

        int32_t ExtraSoulLevel{};

        bool ExtraEnchantRemoveUnequip{};
        bool ExtraWorn{};
        bool ExtraWornLeft{};
        bool IsQuestItem{};

        /**
         * Whether two entries are the same item in the same number, brew and extra data included.
         *
         * @param acRhs The other entry.
         * @return True when they match.
         */
        bool operator==(const Entry& acRhs) const noexcept;
        bool operator!=(const Entry& acRhs) const noexcept;

        /**
         * Write the entry, its brewed potion and brewed poison last.
         *
         * @param aWriter Where it is written.
         */
        void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;

        /**
         * Read an entry written by Serialize.
         *
         * @param aReader Where it is read from.
         */
        void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

        /**
         * Read an entry written before brewed potions travelled with it, as a server's dropped-items file of version 2 or older holds it.
         *
         * @param aReader Where the entry is read from.
         */
        void DeserializeWithoutBrewed(TiltedPhoques::Buffer::Reader& aReader) noexcept;

        bool ContainsExtraData() const noexcept { return !IsExtraDataEquals(Entry{}); }

        /**
         * Whether two entries are one stack: the same base, the same brew and the same extra data.
         *
         * @param acRhs The other entry.
         * @return True when their counts can be added together.
         */
        bool CanBeMerged(const Entry& acRhs) const noexcept { return BaseId == acRhs.BaseId && BrewedPotion == acRhs.BrewedPotion && IsExtraDataEquals(acRhs); }

        /**
         * Whether two entries carry the same extra data: charge, enchantment, health, poison (a brewed one by its effects), soul, worn state and quest flag.
         *
         * @param acRhs The other entry.
         * @return True when all of it matches.
         */
        bool IsExtraDataEquals(const Entry& acRhs) const noexcept
        {
            // TODO: the whole server side state thing is very flawed
            // since many of these things can and will change, like poison id or charge
            // or the fact that the enchant id can be temp
            return ExtraCharge == acRhs.ExtraCharge && ExtraEnchantId == acRhs.ExtraEnchantId && ExtraEnchantCharge == acRhs.ExtraEnchantCharge && ExtraEnchantRemoveUnequip == acRhs.ExtraEnchantRemoveUnequip && ExtraHealth == acRhs.ExtraHealth && ExtraPoisonId == acRhs.ExtraPoisonId &&
                   BrewedPoison == acRhs.BrewedPoison && ExtraPoisonCount == acRhs.ExtraPoisonCount && ExtraSoulLevel == acRhs.ExtraSoulLevel && ExtraWorn == acRhs.ExtraWorn && ExtraWornLeft == acRhs.ExtraWornLeft && IsQuestItem == acRhs.IsQuestItem;
        }

        bool IsWorn() const noexcept { return ExtraWorn || ExtraWornLeft; }
    };

    bool operator==(const Inventory& acRhs) const noexcept;
    bool operator!=(const Inventory& acRhs) const noexcept;

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    std::optional<Entry> GetEntryById(GameId& aItemId) const noexcept;
    int32_t GetEntryCountById(GameId& aItemId) const noexcept;

    void RemoveByFilter(std::function<bool(const Entry&)> aFilter) noexcept;
    void AddOrRemoveEntry(const Entry& acEntry) noexcept;
    void UpdateEquipment(const Inventory& acNewInventory) noexcept;
    bool ContainsQuestItems() const noexcept;

    Vector<Entry> Entries{};
    MagicEquipment CurrentMagicEquipment{};
};
