// The lists the sync audit asks two games for when their fingerprints differ (server/AuditLists.h).

#include <catch2/catch.hpp>

#include <AuditLists.h>

using AuditLists::Counts;
using AuditLists::Waiting;

namespace
{
constexpr uint16_t kGround = 37;
constexpr uint16_t kContainer = 32;
constexpr uint64_t kCell = 0x1A26F;
constexpr uint32_t kMember = 2;
constexpr uint32_t kLeader = 1;
} // namespace

TEST_CASE("two lists are compared thing by thing, with how many more", "[audit]")
{
    const auto cDifference = AuditLists::Compare(Counts{{0xA, 1}, {0xB, 5}, {0xC, 2}}, Counts{{0xB, 2}, {0xC, 2}, {0xD, 1}});
    REQUIRE(cDifference.MoreInMember == std::vector<std::pair<uint64_t, int64_t>>{{0xA, 1}, {0xB, 3}});
    REQUIRE(cDifference.MoreInLeader == std::vector<std::pair<uint64_t, int64_t>>{{0xD, 1}});
    REQUIRE(AuditLists::Compare(Counts{{0xA, 1}}, Counts{{0xA, 1}}).MoreInMember.empty());
}

TEST_CASE("an item taken out of a container's own list is more in the other game", "[audit]")
{
    const auto cDifference = AuditLists::Compare(Counts{{0xA, -1}}, Counts{});
    REQUIRE(cDifference.MoreInMember.empty());
    REQUIRE(cDifference.MoreInLeader == std::vector<std::pair<uint64_t, int64_t>>{{0xA, 1}});
    REQUIRE(AuditLists::Compare(Counts{}, Counts{{0xA, -2}}).MoreInMember == std::vector<std::pair<uint64_t, int64_t>>{{0xA, 2}});
}

TEST_CASE("a list one game could not send whole says so", "[audit]")
{
    Waiting lists;
    REQUIRE(lists.Start(kGround, kCell, kMember, kLeader, 1000));
    lists.Answer(kMember, kGround, kCell, Counts{{0xA, 1}}, true);
    lists.Answer(kLeader, kGround, kCell, Counts{{0xA, 1}});
    REQUIRE(lists.TakeAnswered(2000)[0].IsCut);
}

TEST_CASE("a list is given once both games answered, and only once", "[audit]")
{
    Waiting lists;
    REQUIRE(lists.Start(kGround, kCell, kMember, kLeader, 1000));
    lists.Answer(kMember, kGround, kCell, Counts{{0xA, 1}});
    REQUIRE(lists.TakeAnswered(3000).empty());
    lists.Answer(kLeader, kGround, kCell, Counts{});
    const auto cAnswered = lists.TakeAnswered(5000);
    REQUIRE(cAnswered.size() == 1);
    REQUIRE(cAnswered[0].MemberHas == Counts{{0xA, 1}});
    REQUIRE(cAnswered[0].LeaderHas.empty());
    REQUIRE(lists.TakeAnswered(5000).empty());
}

TEST_CASE("an answer about another list, or from another game, is not taken", "[audit]")
{
    Waiting lists;
    REQUIRE(lists.Start(kGround, kCell, kMember, kLeader, 1000));
    lists.Answer(kMember, kContainer, kCell, Counts{{0xA, 1}});
    lists.Answer(kMember, kGround, kCell + 1, Counts{{0xA, 1}});
    lists.Answer(3, kGround, kCell, Counts{{0xA, 1}});
    lists.Answer(kLeader, kGround, kCell, Counts{{0xA, 1}});
    REQUIRE(lists.TakeAnswered(2000).empty());
}

TEST_CASE("a list one game never sent is dropped, and not asked for again until its time has passed", "[audit]")
{
    Waiting lists;
    REQUIRE(lists.Start(kGround, kCell, kMember, kLeader, 1000));
    lists.Answer(kMember, kGround, kCell, Counts{{0xA, 1}});
    REQUIRE(lists.TakeAnswered(1000 + AuditLists::kAnswerWithinMs).empty());
    lists.Answer(kLeader, kGround, kCell, Counts{{0xB, 1}});
    REQUIRE(lists.TakeAnswered(1000 + AuditLists::kAnswerWithinMs + 1).empty());
    REQUIRE(!lists.Start(kGround, kCell, kMember, kLeader, AuditLists::kAskUnansweredAfterMs));
    REQUIRE(lists.Start(kGround, kCell, kMember, kLeader, 1000 + AuditLists::kAskUnansweredAfterMs));
}

TEST_CASE("a list both games sent is asked for again much later", "[audit]")
{
    Waiting lists;
    REQUIRE(lists.Start(kGround, kCell, kMember, kLeader, 1000));
    lists.Answer(kMember, kGround, kCell, Counts{{0xA, 1}});
    lists.Answer(kLeader, kGround, kCell, Counts{});
    REQUIRE(lists.TakeAnswered(2000).size() == 1);
    REQUIRE(!lists.Start(kGround, kCell, kMember, kLeader, AuditLists::kAskAgainAfterMs));
    REQUIRE(lists.Start(kGround, kCell, kMember, kLeader, 1000 + AuditLists::kAskAgainAfterMs));
}

TEST_CASE("only so many lists are waited for, and a game that left frees its own", "[audit]")
{
    Waiting lists;
    for (uint64_t cell = 1; cell <= Waiting::kMostOpen; ++cell)
        REQUIRE(lists.Start(kGround, cell, kMember, kLeader, 1000));
    REQUIRE(!lists.Start(kGround, kCell, 3, kLeader, 1000));
    lists.ForgetGame(kMember);
    REQUIRE(lists.Start(kGround, kCell, 3, kLeader, 1000));
}

TEST_CASE("a list already compared leaves its place to another", "[audit]")
{
    Waiting lists;
    for (uint64_t cell = 1; cell <= Waiting::kMostOpen; ++cell)
        REQUIRE(lists.Start(kGround, cell, kMember, kLeader, 1000));
    lists.Answer(kMember, kGround, 1, Counts{});
    lists.Answer(kLeader, kGround, 1, Counts{});
    REQUIRE(lists.TakeAnswered(2000).size() == 1);
    REQUIRE(lists.Start(kGround, kCell, kMember, kLeader, 2000));
}
