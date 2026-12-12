#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <Services/TradeEscrow.h>

namespace
{
constexpr uint64_t kToken = 77;
constexpr uint64_t kOtherToken = 78;
constexpr uint32_t kGold = 0xF;
constexpr uint32_t kIronSword = 0x12EB7;
const std::string kServer = "127.0.0.1:10578";
const std::string kOtherServer = "10.0.0.2:10578";

/**
 * Make a plain entry of a base form from Skyrim.esm.
 *
 * @param aBaseId The form id.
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

/**
 * Make an offer of one plain entry.
 *
 * @param aBaseId The form id.
 * @param aCount How many.
 * @return The offer.
 */
TradeOffer OfferOf(const uint32_t aBaseId, const int32_t aCount)
{
    TradeOffer offer{};
    offer.Entries.push_back(Plain(aBaseId, aCount));
    return offer;
}
} // namespace

TEST_CASE("a receive adds the other player's offer and empties the escrow", "[trade]")
{
    TradeEscrow escrow;
    escrow.Begin(kToken, kServer);
    escrow.NoteTaken(Plain(kGold, 100), 100);

    const auto cAdded = escrow.Settle(kToken, HandOverStep::kReceive, OfferOf(kIronSword, 1), kServer);

    REQUIRE(cAdded.has_value());
    REQUIRE(*cAdded == OfferOf(kIronSword, 1));
    REQUIRE_FALSE(escrow.IsHolding());
}

TEST_CASE("a give-back adds exactly what was taken out, not what the server lists", "[trade]")
{
    TradeEscrow escrow;
    escrow.Begin(kToken, kServer);
    escrow.NoteTaken(Plain(kGold, 100), 40);

    const auto cAdded = escrow.Settle(kToken, HandOverStep::kGiveBack, OfferOf(kGold, 100), kServer);

    REQUIRE(*cAdded == OfferOf(kGold, 40));
    REQUIRE_FALSE(escrow.IsHolding());
}

TEST_CASE("an unknown exchange gives back only on the same server", "[trade]")
{
    TradeEscrow escrow;
    escrow.Begin(kToken, kServer);
    escrow.NoteTaken(Plain(kGold, 100), 100);

    REQUIRE_FALSE(escrow.Settle(kToken, HandOverStep::kUnknown, TradeOffer{}, kOtherServer).has_value());
    REQUIRE(escrow.IsHolding());

    REQUIRE(*escrow.Settle(kToken, HandOverStep::kUnknown, TradeOffer{}, kServer) == OfferOf(kGold, 100));
}

TEST_CASE("a receive with the held token settles from another server address", "[trade]")
{
    TradeEscrow escrow;
    escrow.Begin(kToken, kServer);
    escrow.NoteTaken(Plain(kGold, 100), 100);

    // The same server reached again under another name, after a reconnect.
    const auto cAdded = escrow.Settle(kToken, HandOverStep::kReceive, OfferOf(kIronSword, 1), kOtherServer);

    REQUIRE(*cAdded == OfferOf(kIronSword, 1));
}

TEST_CASE("a step for another token changes nothing, and a second settle finds nothing", "[trade]")
{
    TradeEscrow escrow;
    escrow.Begin(kToken, kServer);
    escrow.NoteTaken(Plain(kGold, 100), 100);

    REQUIRE_FALSE(escrow.Settle(kOtherToken, HandOverStep::kReceive, OfferOf(kIronSword, 1), kServer).has_value());
    REQUIRE(escrow.GetToken() == kToken);

    escrow.Settle(kToken, HandOverStep::kReceive, OfferOf(kIronSword, 1), kServer);
    REQUIRE_FALSE(escrow.Settle(kToken, HandOverStep::kReceive, OfferOf(kIronSword, 1), kServer).has_value());
}

TEST_CASE("a take-out that came up short takes back everything noted", "[trade]")
{
    TradeEscrow escrow;
    escrow.Begin(kToken, kServer);
    escrow.NoteTaken(Plain(kGold, 100), 100);
    escrow.NoteTaken(Plain(kIronSword, 2), 1);

    const TradeOffer cBack = escrow.TakeBackAll();

    REQUIRE(cBack.Entries.size() == 2);
    REQUIRE(cBack.Entries[1] == Plain(kIronSword, 1));
    REQUIRE_FALSE(escrow.IsHolding());
    REQUIRE(escrow.GetToken() == 0);
}
