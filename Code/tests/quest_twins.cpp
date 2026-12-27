// Which game keeps a quest's created actor when two games made one each for the same alias (client/Copies/QuestTwinRule.h).
// Only a party member's own gives way, and only to the leader's: two members never hide theirs behind each other.

#include <catch2/catch.hpp>

#include <Copies/QuestTwinRule.h>

#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <Structs/QuestAliasKey.h>

TEST_CASE("A member's own actor gives way to the leader's", "[quest-twins]")
{
    constexpr uint32_t cLeader = 7;
    constexpr uint32_t cOtherMember = 9;

    SECTION("a member, the other actor made by the leader")
    {
        REQUIRE(QuestTwinRule::GivesWay({true, false, cLeader, cLeader}));
    }
    SECTION("the leader never gives way")
    {
        REQUIRE_FALSE(QuestTwinRule::GivesWay({true, true, cLeader, cOtherMember}));
    }
    SECTION("two members keep their own")
    {
        REQUIRE_FALSE(QuestTwinRule::GivesWay({true, false, cLeader, cOtherMember}));
    }
    SECTION("outside a party, quests are not shared, so each keeps its own")
    {
        REQUIRE_FALSE(QuestTwinRule::GivesWay({false, false, 0, cOtherMember}));
        REQUIRE_FALSE(QuestTwinRule::GivesWay({false, false, 0, 0}));
    }
    SECTION("an actor with no known maker")
    {
        REQUIRE_FALSE(QuestTwinRule::GivesWay({true, false, 0, 0}));
    }
}

TEST_CASE("A quest alias key goes over the wire whole", "[quest-twins]")
{
    QuestAliasKey sent{};
    sent.QuestId = GameId(0, 0x3372B);
    sent.AliasId = 47;

    TiltedPhoques::Buffer buffer(64);
    TiltedPhoques::Buffer::Writer writer(&buffer);
    sent.Serialize(writer);
    QuestAliasKey empty{};
    empty.Serialize(writer);

    TiltedPhoques::Buffer::Reader reader(&buffer);
    QuestAliasKey received{};
    received.Deserialize(reader);
    QuestAliasKey receivedEmpty{};
    receivedEmpty.Deserialize(reader);

    REQUIRE(received == sent);
    REQUIRE_FALSE(receivedEmpty.IsSet());
    REQUIRE(receivedEmpty.AliasId == 0);
}
