#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <Structs/TradeOffer.h>

#include <limits>

namespace
{
/**
 * Make a plain entry of a base form from Skyrim.esm.
 *
 * @param aBaseId The form id in Skyrim.esm.
 * @param aCount How many.
 * @return The entry.
 */
Inventory::Entry Plain(const uint32_t aBaseId, const int32_t aCount)
{
    Inventory::Entry entry{};
    entry.BaseId = GameId(0, aBaseId);
    entry.Count = aCount;
    return entry;
}
} // namespace

TEST_CASE("a clean offer stays as it is", "[trade]")
{
    TradeOffer offer{};
    offer.Entries.push_back(Plain(0xF, 100));
    offer.Entries.push_back(Plain(0x12EB7, 1));

    REQUIRE(offer.Sanitized() == offer);
}

TEST_CASE("worn, quest and empty entries are dropped from an offer", "[trade]")
{
    Inventory::Entry worn = Plain(0x12EB7, 1);
    worn.ExtraWorn = true;
    Inventory::Entry wornLeft = Plain(0x12EB8, 1);
    wornLeft.ExtraWornLeft = true;
    Inventory::Entry quest = Plain(0x35369, 1);
    quest.IsQuestItem = true;

    TradeOffer offer{};
    offer.Entries.push_back(worn);
    offer.Entries.push_back(wornLeft);
    offer.Entries.push_back(quest);
    offer.Entries.push_back(Plain(0xF, 0));
    offer.Entries.push_back(Plain(0xF, -5));
    offer.Entries.push_back(Plain(0x3EADE, 2));

    const TradeOffer cleaned = offer.Sanitized();

    REQUIRE(cleaned.Entries.size() == 1);
    REQUIRE(cleaned.Entries[0] == Plain(0x3EADE, 2));
}

TEST_CASE("two entries of one stack become one entry with both counts", "[trade]")
{
    TradeOffer offer{};
    offer.Entries.push_back(Plain(0xF, 100));
    offer.Entries.push_back(Plain(0x12EB7, 1));
    offer.Entries.push_back(Plain(0xF, 50));

    const TradeOffer cleaned = offer.Sanitized();

    REQUIRE(cleaned.Entries.size() == 2);
    REQUIRE(cleaned.Entries[0] == Plain(0xF, 150));
    REQUIRE(cleaned.Entries[1] == Plain(0x12EB7, 1));
}

TEST_CASE("a tempered item stays apart from the plain one of the same base", "[trade]")
{
    Inventory::Entry tempered = Plain(0x12E49, 1);
    tempered.ExtraHealth = 1.6f;

    TradeOffer offer{};
    offer.Entries.push_back(Plain(0x12E49, 1));
    offer.Entries.push_back(tempered);

    REQUIRE(offer.Sanitized().Entries.size() == 2);
}

TEST_CASE("a form only the sender's game has is kept only with what rebuilds it", "[trade]")
{
    Inventory::Entry brewWithEffects{};
    brewWithEffects.BaseId = GameId(GameId::kTemporaryModId, 0);
    brewWithEffects.Count = 1;
    brewWithEffects.BrewedPotion.Effects.push_back(Inventory::EffectItem{25.f, 0, 0, 10.f, GameId(0, 0x3EB15)});

    Inventory::Entry brewWithout{};
    brewWithout.BaseId = GameId(GameId::kTemporaryModId, 0);
    brewWithout.Count = 1;

    Inventory::Entry enchantmentWithout = Plain(0x12EB7, 1);
    enchantmentWithout.ExtraEnchantId = GameId(GameId::kTemporaryModId, 0);

    Inventory::Entry poisonWithout = Plain(0x12EB8, 1);
    poisonWithout.ExtraPoisonId = GameId(GameId::kTemporaryModId, 0);
    poisonWithout.ExtraPoisonCount = 2;

    Inventory::Entry emptyBase{};
    emptyBase.Count = 1;

    TradeOffer offer{};
    offer.Entries.push_back(brewWithEffects);
    offer.Entries.push_back(brewWithout);
    offer.Entries.push_back(enchantmentWithout);
    offer.Entries.push_back(poisonWithout);
    offer.Entries.push_back(emptyBase);

    const TradeOffer cleaned = offer.Sanitized();

    REQUIRE(cleaned.Entries.size() == 1);
    REQUIRE(cleaned.Entries[0] == brewWithEffects);
}

TEST_CASE("an offer keeps at most its largest number of entries", "[trade]")
{
    TradeOffer offer{};
    for (uint32_t i = 0; i < TradeOffer::kMaxEntries + 10; ++i)
        offer.Entries.push_back(Plain(0x1000 + i, 1));

    REQUIRE(offer.Sanitized().Entries.size() == TradeOffer::kMaxEntries);
}

TEST_CASE("a merge that would pass the largest count keeps the stack as it was", "[trade]")
{
    constexpr int32_t kLargest = std::numeric_limits<int32_t>::max();

    TradeOffer offer{};
    offer.Entries.push_back(Plain(0xF, kLargest));
    offer.Entries.push_back(Plain(0xF, 1));

    const TradeOffer cleaned = offer.Sanitized();

    REQUIRE(cleaned.Entries.size() == 1);
    REQUIRE(cleaned.Entries[0].Count == kLargest);
}
