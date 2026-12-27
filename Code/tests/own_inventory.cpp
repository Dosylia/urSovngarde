// What a game sends about its player's inventory after it loads a save (encoding/Messages/RequestSetOwnInventory.h).

#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <DecodeGuard.h>
#include <Messages/RequestSetOwnInventory.h>
#include <Structs/Factions.h>

#include "MessageRoundTrip.h"

TEST_CASE("A player's inventory sent after a load arrives as it was sent", "[own-inventory]")
{
    RequestSetOwnInventory message;

    Inventory::Entry gold{};
    gold.BaseId = GameId(0, 0xF);
    gold.Count = 250;
    message.Content.Entries.push_back(gold);

    Inventory::Entry sword{};
    sword.BaseId = GameId(0, 0x12EB7);
    sword.Count = 1;
    sword.ExtraHealth = 1.6f;
    message.Content.Entries.push_back(sword);

    REQUIRE(RoundTrip(message) == message);
}

TEST_CASE("A list said to be longer than any real one fails the message", "[own-inventory]")
{
    TiltedPhoques::Buffer buffer(64);
    TiltedPhoques::Buffer::Writer writer(&buffer);
    TiltedPhoques::Serialization::WriteVarInt(writer, DecodeGuard::kMostListEntries + 1);

    DecodeGuard::t_failed = false;
    TiltedPhoques::Buffer::Reader reader(&buffer);
    Inventory inventory;
    inventory.Deserialize(reader);

    CHECK(DecodeGuard::t_failed);
    CHECK(inventory.Entries.empty());
    DecodeGuard::t_failed = false;
}

TEST_CASE("A faction list said to be longer than any real one fails the message without throwing", "[own-inventory]")
{
    TiltedPhoques::Buffer buffer(64);
    TiltedPhoques::Buffer::Writer writer(&buffer);
    TiltedPhoques::Serialization::WriteVarInt(writer, 0x200);

    DecodeGuard::t_failed = false;
    TiltedPhoques::Buffer::Reader reader(&buffer);
    Factions factions;
    CHECK_NOTHROW(factions.Deserialize(reader));

    CHECK(DecodeGuard::t_failed);
    CHECK(factions.NpcFactions.empty());
    DecodeGuard::t_failed = false;
}
