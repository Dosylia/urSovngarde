// Which package actions of a scene the party's games know are complete (client/Copies/SceneActionBook.h), and the messages that say so.

#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <Copies/SceneActionBook.h>
#include <Messages/NotifySceneActionDone.h>
#include <Messages/RequestSceneActionDone.h>

#include "MessageRoundTrip.h"

namespace
{
constexpr uint32_t cInnScene = 0x8A2000FA;
constexpr uint32_t cCartScene = 0xBECD4;
constexpr uint32_t cWalkToMarker = 12;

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

TEST_CASE("The party is told once in a run that a scene's package is complete", "[scene-sync]")
{
    SceneActionBook book;

    REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker));
    REQUIRE_FALSE(book.NoteDoneHere(cInnScene, cWalkToMarker));
    REQUIRE(book.NoteDoneHere(cCartScene, cWalkToMarker));

    SECTION("the scene's next run tells it again")
    {
        book.End(cInnScene);
        REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker));
    }
    SECTION("so does a run whose last end was not seen")
    {
        book.Begin(cInnScene);
        REQUIRE(book.NoteDoneHere(cInnScene, cWalkToMarker));
        REQUIRE_FALSE(book.NoteDoneHere(cCartScene, cWalkToMarker));
    }
}

TEST_CASE("What another game said is complete is not told back to it", "[scene-sync]")
{
    SceneActionBook book;
    book.NoteDoneElsewhere(cInnScene, cWalkToMarker, cStart);
    REQUIRE_FALSE(book.NoteDoneHere(cInnScene, cWalkToMarker));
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
