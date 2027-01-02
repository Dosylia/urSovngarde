// What the sync audit still has to ask each game (server/AuditAsks.h): each question once in a while, all in one message.

#include <catch2/catch.hpp>

#include <AuditAsks.h>

using AuditAsks::Question;
using AuditAsks::Questions;

namespace
{
/**
 * Make the question of how many of an item a player holds.
 *
 * @param aItem The item.
 * @return The question.
 */
Question ItemHeld(const uint64_t aItem)
{
    return Question{28, aItem};
}
} // namespace

TEST_CASE("everything wanted of a game is asked at once, each item one time", "[audit]")
{
    Questions questions;
    questions.Want(1, ItemHeld(0xA), 1000);
    questions.Want(1, ItemHeld(0xB), 1000);
    questions.Want(1, ItemHeld(0xA), 1000);
    questions.Want(2, ItemHeld(0xA), 1000);
    const auto cAsks = questions.TakeDue(1000);
    REQUIRE(cAsks.size() == 2);
    for (const auto& acAsk : cAsks)
        REQUIRE(acAsk.Questions == (acAsk.Game == 1 ? std::vector<Question>{ItemHeld(0xA), ItemHeld(0xB)} : std::vector<Question>{ItemHeld(0xA)}));
    REQUIRE(questions.TakeDue(1250).empty());
}

TEST_CASE("an item is asked about again only once its time has passed", "[audit]")
{
    Questions questions;
    questions.Want(1, ItemHeld(0xA), 1000);
    REQUIRE(questions.TakeDue(1000).size() == 1);
    questions.Want(1, ItemHeld(0xA), 5000);
    REQUIRE(questions.TakeDue(1000 + AuditAsks::kAskAgainAfterMs).empty());
    questions.Want(1, ItemHeld(0xA), 11001);
    REQUIRE(questions.TakeDue(11001).size() == 1);
}

TEST_CASE("a question another game now waits for is asked at once, one time", "[audit]")
{
    Questions questions;
    questions.Want(1, ItemHeld(0xA), 1000);
    REQUIRE(questions.TakeDue(1000).size() == 1);
    questions.WantAnew(1, ItemHeld(0xA), 2000);
    questions.WantAnew(1, ItemHeld(0xA), 2000);
    const auto cAsks = questions.TakeDue(2000);
    REQUIRE(cAsks.size() == 1);
    REQUIRE(cAsks[0].Questions.size() == 1);
    REQUIRE(questions.TakeDue(2001).empty());
}

TEST_CASE("a game with too many items is asked about the first ones only, and another game is not held back", "[audit]")
{
    Questions questions;
    for (uint64_t item = 1; item <= Questions::kMostPerGame + 50; ++item)
        questions.Want(1, ItemHeld(item), 1000);
    questions.Want(2, ItemHeld(1), 1000);
    const auto cAsks = questions.TakeDue(1000);
    REQUIRE(cAsks.size() == 2);
    for (const auto& acAsk : cAsks)
        REQUIRE(acAsk.Questions.size() == (acAsk.Game == 1 ? Questions::kMostPerGame : 1));
}

TEST_CASE("a game that left is asked nothing", "[audit]")
{
    Questions questions;
    questions.Want(1, ItemHeld(0xA), 1000);
    questions.ForgetGame(1);
    REQUIRE(questions.TakeDue(1000).empty());
}

TEST_CASE("two kinds of question about one thing are both asked", "[audit]")
{
    Questions questions;
    questions.Want(1, Question{32, 0xA}, 1000);
    questions.Want(1, Question{37, 0xA}, 1000);
    questions.Want(1, Question{37, 0xA}, 1000);
    const auto cAsks = questions.TakeDue(1000);
    REQUIRE(cAsks.size() == 1);
    REQUIRE(cAsks[0].Questions == std::vector<Question>{{32, 0xA}, {37, 0xA}});
}
