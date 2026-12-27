// Which actions of a scene the party's games know are complete (client/Copies/SceneActionBook.h), the messages that say so, and which sentences a copy says by itself (client/Copies/SceneLines.h).

#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <Copies/SceneActionBook.h>
#include <Copies/SceneLines.h>
#include <Messages/NotifySceneActionDone.h>
#include <Messages/RequestSceneActionDone.h>

#include "MessageRoundTrip.h"

namespace
{
constexpr uint32_t cInnScene = 0x8A2000FA;
constexpr uint32_t cCartScene = 0xBECD4;
constexpr uint32_t cWalkToMarker = 12;
using Telling = SceneActionBook::Telling;

const SceneActionBook::Clock::time_point cStart{};

/**
 * Settle a book's words at a moment, all of them carried out as they come.
 *
 * @param aBook The book.
 * @param aNow The moment.
 * @param aPlaying Whether the scenes play here.
 * @param aStarted Whether their actions have started here.
 * @return How many words were carried out.
 */
int Settle(SceneActionBook& aBook, const SceneActionBook::Clock::time_point aNow, const bool aPlaying, const bool aStarted = true)
{
    int carriedOut = 0;
    const auto cCarryOut = [&](const SceneActionBook::Word&)
    {
        carriedOut += aStarted ? 1 : 0;
        return aStarted;
    };
    aBook.Settle(aNow, cCarryOut, [aPlaying](uint32_t) { return aPlaying; });
    return carriedOut;
}
} // namespace

TEST_CASE("The party is told at once that a scene's package is complete, and again every few seconds", "[scene-sync]")
{
    using namespace std::chrono_literals;
    SceneActionBook book;

    REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker, cStart) == Telling::kFirstTime);
    REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker, cStart + 100ms) == Telling::kNotNow);
    REQUIRE(book.NoteDoneHere(cCartScene, cWalkToMarker, cStart + 100ms) == Telling::kFirstTime);

    SECTION("for a player who came in the middle of the scene")
    {
        REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker, cStart + 4s) == Telling::kNotNow);
        REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker, cStart + 5s) == Telling::kAgain);
        REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker, cStart + 9s) == Telling::kNotNow);
        REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker, cStart + 10s) == Telling::kAgain);
    }
    SECTION("the scene's next run tells it anew")
    {
        book.End(cInnScene);
        REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker, cStart + 1s) == Telling::kFirstTime);
    }
    SECTION("so does a run whose last end was not seen")
    {
        book.Begin(cInnScene);
        REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker, cStart + 1s) == Telling::kFirstTime);
        REQUIRE(book.NoteDoneHere(cCartScene, cWalkToMarker, cStart + 1s) == Telling::kNotNow);
    }
}

TEST_CASE("What another game said is complete is told on by the game that took its NPC over", "[scene-sync]")
{
    using namespace std::chrono_literals;
    SceneActionBook book;
    book.NoteDoneElsewhere(cInnScene, cWalkToMarker, cStart);

    REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker, cStart + 1s) == Telling::kNotNow);
    REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker, cStart + 6s) == Telling::kAgain);
}

TEST_CASE("Another game's word is carried out once, when its action has started here", "[scene-sync]")
{
    using namespace std::chrono_literals;
    SceneActionBook book;
    book.NoteDoneElsewhere(cInnScene, cWalkToMarker, cStart);

    SECTION("at once when the action runs")
    {
        REQUIRE(Settle(book, cStart, true) == 1);
        REQUIRE(Settle(book, cStart, true) == 0);
    }
    SECTION("once, however often the other game says it meanwhile")
    {
        book.NoteDoneElsewhere(cInnScene, cWalkToMarker, cStart + 5s);
        book.NoteDoneElsewhere(cInnScene, cWalkToMarker, cStart + 10s);
        REQUIRE(Settle(book, cStart + 11s, true) == 1);
    }
    SECTION("later, however long this game's scene is behind")
    {
        REQUIRE(Settle(book, cStart + 5min, true, false) == 0);
        REQUIRE(Settle(book, cStart + 6min, true) == 1);
    }
    SECTION("when the scene begins here a moment after the word came")
    {
        REQUIRE(Settle(book, cStart + 3s, false) == 0);
        book.Begin(cInnScene);
        REQUIRE(Settle(book, cStart + 4s, true) == 1);
    }
    SECTION("when the scene begins here late, and the other game still says it")
    {
        book.NoteDoneElsewhere(cInnScene, cWalkToMarker, cStart + 1min);
        REQUIRE(Settle(book, cStart + 1min + 3s, false) == 0);
        book.Begin(cInnScene);
        REQUIRE(Settle(book, cStart + 1min + 4s, true) == 1);
    }
    SECTION("never in a run that begins long after")
    {
        REQUIRE(Settle(book, cStart + SceneActionBook::kWaitsForScene + 1s, false) == 0);
        book.Begin(cInnScene);
        REQUIRE(Settle(book, cStart + 1min, true) == 0);
    }
    SECTION("never in the next run, when this one ended first")
    {
        book.End(cInnScene);
        book.Begin(cInnScene);
        REQUIRE(Settle(book, cStart + 1s, true) == 0);
    }
    SECTION("never after the party or the save is another one")
    {
        book.Clear();
        REQUIRE(Settle(book, cStart + 1s, true) == 0);
    }
}

TEST_CASE("A scene's completed package goes over the connection unchanged", "[scene-sync]")
{
    RequestSceneActionDone request{};
    request.SceneId = GameId(138, 0x2000FA);
    request.ActionIndex = cWalkToMarker;
    REQUIRE(RoundTrip(request) == request);

    NotifySceneActionDone notify{};
    notify.SceneId = GameId(0, cCartScene);
    notify.ActionIndex = 113;
    REQUIRE(RoundTrip(notify) == notify);
}

TEST_CASE("Only a line's first sentence is left to a copy's own scene", "[scene-sync]")
{
    REQUIRE_FALSE(SceneLines::IsLaterSentence("Data\\Sound\\Voice\\Skyrim.esm\\MaleUniqueTullius\\MQ101__000D07EB_1.wav"));
    REQUIRE(SceneLines::IsLaterSentence("Data\\Sound\\Voice\\Skyrim.esm\\MaleUniqueTullius\\MQ101__000D07EB_2.wav"));
    REQUIRE(SceneLines::IsLaterSentence("MQ101__000D07EB_12.fuz"));

    SECTION("and a file not named by topic and sentence counts as the first")
    {
        REQUIRE_FALSE(SceneLines::IsLaterSentence(""));
        REQUIRE_FALSE(SceneLines::IsLaterSentence("shout.wav"));
        REQUIRE_FALSE(SceneLines::IsLaterSentence("MQ101__000D07EB_"));
        REQUIRE_FALSE(SceneLines::IsLaterSentence("MQ101__000D07EB_2"));
        REQUIRE_FALSE(SceneLines::IsLaterSentence("a_3rd_voice.wav"));
    }
}
