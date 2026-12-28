// The pieces of a puzzle, its pillars, gate, and a claw door's rings and lock (client/Services/TurningPieceRules.h), whose game counts (server/TurningPieceRecord.h), and the messages that carry them.

#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <Messages/NotifyTurningPiece.h>
#include <Messages/RequestTurningPiece.h>
#include <Services/TurningPieceRules.h>
#include <TurningPieceRecord.h>

#include "MessageRoundTrip.h"

using namespace TurningPieceRules;
using namespace std::chrono_literals;

TEST_CASE("A puzzle's pieces are told by their scripts", "[turning-pieces]")
{
    REQUIRE(KindOf("defaultPuzzlePillarScript") == Kind::Pillar);
    REQUIRE(KindOf("DLC2dunKolbjornPuzzlePillarScript") == Kind::Pillar);
    // A pillar puzzle's lever: it stands in no position, but its use moves the puzzle's gate.
    REQUIRE(KindOf("defaultPillarPuzzleLever") == Kind::Pillar);
    // The pillars and levers without that word in their name.
    REQUIRE(KindOf("dunShroudHearthSpinner") == Kind::Pillar);
    REQUIRE(KindOf("dunShroudHearthSpinnerPuzzleController") == Kind::Pillar);
    REQUIRE(KindOf("dunSkuldafnPuzzleControlSCRIPT") == Kind::Pillar);
    REQUIRE(KindOf("HallofStoriesDiskScript") == Kind::Ring);
    REQUIRE(KindOf("HallofStoriesKeyholeScript") == Kind::ClawLock);
    REQUIRE(KindOf("default2StateActivator") == Kind::Gate);

    // The oculory's domes count to eight, so a use too many would never come round again.
    REQUIRE(KindOf("MG06Dome01Script") == Kind::None);
    REQUIRE(KindOf("") == Kind::None);
}

TEST_CASE("A script's state says where a piece stands", "[turning-pieces]")
{
    REQUIRE(Read(Kind::Pillar, "position01") == 1);
    REQUIRE(Read(Kind::Pillar, "Position02") == 2);
    REQUIRE(Read(Kind::Pillar, "position03") == 3);
    REQUIRE(Read(Kind::Pillar, "busy") == kMoving);
    for (const char* cpOther : {"", "waiting", "done", "position", "position00", "position04", "position011", "position01b"})
    {
        INFO(cpOther);
        REQUIRE(Read(Kind::Pillar, cpOther) == kNoPiece);
    }

    REQUIRE(Read(Kind::ClawLock, "mainState") == kShut);
    REQUIRE(Read(Kind::ClawLock, "busy") == kMoving);
    REQUIRE(Read(Kind::ClawLock, "Done") == kOpened);

    REQUIRE(Read(Kind::Gate, "busy") == kMoving);
    REQUIRE(Read(Kind::Gate, "waiting") == kNoPiece);
    REQUIRE(Read(Kind::None, "position01") == kNoPiece);
}

TEST_CASE("The game a pillar was used in decides where it stands", "[turning-pieces]")
{
    // Used at 1: nothing until it rests somewhere else, then the others are told.
    REQUIRE(Decide({Kind::Pillar, 1, 1, 600ms}) == Step::Nothing);
    REQUIRE(Decide({Kind::Pillar, kMoving, 1, 600ms, true}) == Step::Nothing);
    REQUIRE(Decide({Kind::Pillar, 2, 1, 1200ms, true}) == Step::Tell);

    // Used again the moment it rested: it is about to turn once more, so 2 is neither told nor turned back.
    REQUIRE(Decide({Kind::Pillar, 2, 1, 100ms, true, true, true}) == Step::Nothing);

    // It is passed on from another pillar, half a second a link: not yet its turn, then on its way, then told.
    REQUIRE(Decide({Kind::Pillar, 2, 1, -1000ms, false, true, true}) == Step::Nothing);
    REQUIRE(Decide({Kind::Pillar, 2, 1, 200ms, false, true, true}) == Step::Nothing);
    REQUIRE(Decide({Kind::Pillar, 3, 1, 1200ms, true}) == Step::Tell);

    // It turned, and was seen at 2, before the use was heard of: told once it is sure not to move any more, and not turned back.
    REQUIRE(Decide({Kind::Pillar, 2, 1, 1s, false, false, true}) == Step::Nothing);
    REQUIRE(Decide({Kind::Pillar, 2, 1, 1500ms, false, false, true}) == Step::Tell);

    // A use its script did not take decides nothing when another game said something newer, and neither does one long over: the pillar follows the other games.
    REQUIRE(Decide({Kind::Pillar, 2, 1, 2s, false, true, true}) == Step::Follow);
    REQUIRE(Decide({Kind::Pillar, 2, 1, 20s, true, true, true}) == Step::Follow);
}

TEST_CASE("A pillar another player used here follows that player's game, but not at once", "[turning-pieces]")
{
    // It turned here first; the word on it is still on its way.
    REQUIRE(Decide({Kind::Pillar, 2, 1, std::nullopt, true, false, false}) == Step::Nothing);
    REQUIRE(Decide({Kind::Pillar, 2, 1, std::nullopt, true, false, true}) == Step::Follow);
    REQUIRE(Decide({Kind::Pillar, 2, 2, std::nullopt, true, false, true}) == Step::Nothing);
    REQUIRE(Decide({Kind::Pillar, kNoPiece, 1, std::nullopt, true, false, true}) == Step::Nothing);
}

TEST_CASE("A pillar or ring a hand left between two positions goes back, once another game says where it stands", "[turning-pieces]")
{
    REQUIRE(IsLeftBetween(Kind::Ring, 2, true, 10s));
    REQUIRE(IsLeftBetween(Kind::Pillar, 1, true, 12s));

    // It may still be turning, or the player here still holds it and no other game wants it elsewhere.
    REQUIRE_FALSE(IsLeftBetween(Kind::Ring, 2, true, 9s));
    REQUIRE_FALSE(IsLeftBetween(Kind::Ring, 2, false, 60s));
    // Nobody knows for which position its script counts.
    REQUIRE_FALSE(IsLeftBetween(Kind::Ring, kNoPiece, true, 60s));
    // A lock waits for its door to open, and a gate for its own 3D.
    REQUIRE_FALSE(IsLeftBetween(Kind::ClawLock, kShut, true, 60s));
    REQUIRE_FALSE(IsLeftBetween(Kind::Gate, kShut, true, 60s));

    // The state it is put back into is read as that position again.
    for (const uint8_t cPosition : {1, 2, 3})
        REQUIRE(Read(Kind::Ring, StateOf(cPosition)) == cPosition);
}

TEST_CASE("A ring's wheel turns to its position by the shorter way, and stops on it", "[turning-pieces]")
{
    const float cSecond = RingAngle(2, true);
    const float cThird = RingAngle(3, false);
    REQUIRE(TurnTowards(0.f, cSecond, 10.f) == 10.f);
    REQUIRE(TurnTowards(cSecond - 5.f, cSecond, 10.f) == cSecond);
    // From the first position to the third it is shorter backwards, past zero.
    REQUIRE(TurnTowards(0.f, cThird, 10.f) == -10.f);
    REQUIRE(TurnTowards(cThird - 365.f, cThird, 10.f) == cThird);
    REQUIRE(TurnTowards(cThird, RingAngle(1, false), 200.f) == 0.f);
}

TEST_CASE("A gate is told by the game whose lever moved it, and moves only on another game's word", "[turning-pieces]")
{
    // The puzzle was used here, and the gate shut.
    REQUIRE(Decide({Kind::Gate, kShut, kOpened, 4s, true, false, true}) == Step::Tell);
    // Another gate of the cell, which the puzzle did not move, now or before.
    REQUIRE(Decide({Kind::Gate, kShut, kNoPiece, 4s, false, false, true}) == Step::Nothing);
    // Another player's use of the lever moved it: that player's game is about to say so.
    REQUIRE(Decide({Kind::Gate, kShut, kOpened, std::nullopt, true, false, false}) == Step::Nothing);
    // No game said so: a trap or a quest moved it, and it is not moved back.
    REQUIRE(Decide({Kind::Gate, kShut, kOpened, std::nullopt, true, false, true}) == Step::Forget);
    REQUIRE(Decide({Kind::Gate, kShut, kOpened, 20s, true, false, true}) == Step::Forget);
    // This game told it shut, as when a trap shut it after a use: it tells on when it opens again, or the others would stay shut in.
    REQUIRE(Decide({Kind::Gate, kOpened, kShut, std::nullopt, true, false, true, true}) == Step::Tell);
    REQUIRE(Decide({Kind::Gate, kOpened, kShut, std::nullopt, true, false, false, true}) == Step::Nothing);
    // After that, or when the puzzle never moved it, there is nothing to forget.
    REQUIRE(Decide({Kind::Gate, kShut, kNoPiece, std::nullopt, true, false, true}) == Step::Nothing);
    // The others said it is open: moved once it is due, and its own move is not told back.
    REQUIRE(Decide({Kind::Gate, kShut, kOpened, std::nullopt, true, true, false}) == Step::Nothing);
    REQUIRE(Decide({Kind::Gate, kShut, kOpened, std::nullopt, true, true, true}) == Step::Follow);
}

TEST_CASE("A use that leaves the puzzle's gate as it was is told too, as it may have moved the other games' gate", "[turning-pieces]")
{
    // It opened here, where it stood shut before the word that it is open could move it.
    REQUIRE(Decide({Kind::Gate, kOpened, kOpened, 2s, true, false, false}) == Step::Tell);
    // It did not move at all: told once it is sure not to.
    REQUIRE(Decide({Kind::Gate, kOpened, kOpened, 2s, false, false, false}) == Step::Nothing);
    REQUIRE(Decide({Kind::Gate, kOpened, kOpened, 5s, false, false, false}) == Step::Tell);

    // While its lever's use may still move it, it does not follow; after that another game's newer word counts.
    REQUIRE(Decide({Kind::Gate, kShut, kOpened, 3s, false, true, true}) == Step::Nothing);
    REQUIRE(Decide({Kind::Gate, kShut, kOpened, 5s, false, true, true}) == Step::Follow);
}

TEST_CASE("A claw door opened with the claw opens for everyone, and is never shut", "[turning-pieces]")
{
    REQUIRE(Decide({Kind::ClawLock, kOpened, kShut, 4s, true}) == Step::Tell);
    REQUIRE(Decide({Kind::ClawLock, kShut, kOpened, std::nullopt, false, true, true}) == Step::Follow);
    // The use of another door's claw opened it: nobody used it, and it opens for everyone all the same.
    REQUIRE(Decide({Kind::ClawLock, kOpened, kShut, std::nullopt, true}) == Step::Tell);
    // Opened here on another game's word: they know.
    REQUIRE(Decide({Kind::ClawLock, kOpened, kOpened, std::nullopt, true, true}) == Step::Nothing);
    // Opened here in an earlier game: left as it is in each.
    REQUIRE(Decide({Kind::ClawLock, kOpened, kShut, std::nullopt, false, true, true}) == Step::Nothing);
    // One used with the wrong rings stays shut, and that is no decision.
    REQUIRE(Decide({Kind::ClawLock, kShut, kOpened, 7s, true, false, false}) == Step::Nothing);
    REQUIRE(Decide({Kind::ClawLock, kShut, kOpened, 7s, true, false, true}) == Step::Follow);
}

TEST_CASE("The player who joined first has a puzzle right, until someone uses it", "[turning-pieces]")
{
    constexpr uint32_t cHost = 1;
    constexpr uint32_t cJoiner = 2;
    constexpr bool cAlone = false;
    constexpr bool cWithOthers = true;

    // As found: the host's game counts, whoever came in first, and again after the host loads an older save.
    REQUIRE(TurningPieceRecord{2, cJoiner, false}.GivesWayTo(cHost, cWithOthers));
    REQUIRE_FALSE(TurningPieceRecord{2, cHost, false}.GivesWayTo(cJoiner, cWithOthers));
    REQUIRE_FALSE(TurningPieceRecord{2, cHost, false}.GivesWayTo(cJoiner, cAlone));
    REQUIRE(TurningPieceRecord{2, cHost, false}.GivesWayTo(cHost, cWithOthers));

    // Solved in this session: whoever comes later finds it solved, the host too.
    REQUIRE_FALSE(TurningPieceRecord{2, cJoiner, true}.GivesWayTo(cHost, cAlone));
    REQUIRE_FALSE(TurningPieceRecord{2, cJoiner, true}.GivesWayTo(cJoiner, cWithOthers));
    // The one who solved it is back alone with it unsolved: an older save.
    REQUIRE(TurningPieceRecord{2, cJoiner, true}.GivesWayTo(cJoiner, cAlone));
}

TEST_CASE("A turning piece's messages survive the wire", "[turning-pieces]")
{
    RequestTurningPiece request{};
    request.Id = GameId(3, 0xAA8CB);
    request.CellId = GameId(0, 0x371DE);
    request.Position = 3;
    for (const auto cWhy : {RequestTurningPiece::Reason::Found, RequestTurningPiece::Reason::Forgotten})
    {
        request.Why = cWhy;
        REQUIRE(RoundTrip(request) == request);
    }

    NotifyTurningPiece notify{};
    notify.Id = GameId(3, 0xAA8CB);
    notify.Position = 2;
    REQUIRE(RoundTrip(notify) == notify);
}
