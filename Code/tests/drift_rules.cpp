// When a copy of a character differs from what its owner's game shows (server/DriftRules.h), and the report that carries both (RequestActorPresence).

#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <Messages/RequestActorPresence.h>

#include <DriftRules.h>

#include "MessageRoundTrip.h"

#include <cstring>

namespace
{
/**
 * Make a living character's sample at a place and a moment.
 *
 * @param aX Where it stands, east.
 * @param aY Where it stands, north.
 * @param aHealth Its health.
 * @param aTick When, on the server's clock.
 * @return The sample.
 */
DriftRules::Sample Alive(const float aX, const float aY, const float aHealth, const uint64_t aTick)
{
    return DriftRules::Sample{false, aX, aY, 0.f, aHealth, aTick};
}
} // namespace

TEST_CASE("a report keeps each character's place and health, and its moment", "[drift]")
{
    RequestActorPresence report{};
    report.SampleTick = 123456789;
    report.Actors = {{0x900121, ActorPresenceKind::Own, false, 0, true, {1500.5f, -2200.f, 64.f}, 87.5f}, {0x1038B1, ActorPresenceKind::Copy, true}};

    const RequestActorPresence cReceived = RoundTrip(report);
    REQUIRE(cReceived == report);
    REQUIRE(cReceived.SampleTick == 123456789);
    REQUIRE(cReceived.Actors[0].Measured);
    REQUIRE(cReceived.Actors[0].Position.y == -2200.f);
    REQUIRE(cReceived.Actors[0].Health == 87.5f);
    REQUIRE_FALSE(cReceived.Actors[1].Measured);
}

TEST_CASE("a copy where its owner has it, at its health, agrees", "[drift]")
{
    const auto cFinding = DriftRules::Compare(Alive(0.f, 0.f, 100.f, 10000), Alive(100.f, 100.f, 95.f, 10010), false);
    REQUIRE(cFinding);
    REQUIRE(cFinding->Kinds == 0);
}

TEST_CASE("a copy far from its owner's place, dead in one game only, or at another health differs", "[drift]")
{
    REQUIRE(DriftRules::Compare(Alive(0.f, 0.f, 100.f, 10000), Alive(300.f, 0.f, 100.f, 10000), false)->Kinds == DriftRules::kPlace);

    DriftRules::Sample dead = Alive(0.f, 0.f, 0.f, 10000);
    dead.Dead = true;
    REQUIRE(DriftRules::Compare(dead, Alive(0.f, 0.f, 100.f, 10000), false)->Kinds == DriftRules::kLife);

    REQUIRE(DriftRules::Compare(Alive(0.f, 0.f, 100.f, 10000), Alive(0.f, 0.f, 50.f, 10000), false)->Kinds == DriftRules::kHealth);
}

TEST_CASE("a fast copy may trail its owner by its playback delay", "[drift]")
{
    // A horse at 700 units a second trails by a quarter second's run.
    DriftRules::Sample rider = Alive(0.f, 0.f, 100.f, 10000);
    rider.Speed = 700.f;
    REQUIRE(DriftRules::Compare(rider, Alive(400.f, 0.f, 100.f, 10000), false)->Kinds == 0);
    REQUIRE(DriftRules::Compare(rider, Alive(600.f, 0.f, 100.f, 10000), false)->Kinds == DriftRules::kPlace);
}

TEST_CASE("an open drift ends only well inside the limit", "[drift]")
{
    // 230 units opens nothing, yet does not end a drift that is open.
    REQUIRE(DriftRules::Compare(Alive(0.f, 0.f, 100.f, 10000), Alive(230.f, 0.f, 100.f, 10000), false)->Kinds == 0);
    REQUIRE(DriftRules::Compare(Alive(0.f, 0.f, 100.f, 10000), Alive(230.f, 0.f, 100.f, 10000), true)->Kinds == DriftRules::kPlace);
    REQUIRE(DriftRules::Compare(Alive(0.f, 0.f, 100.f, 10000), Alive(150.f, 0.f, 100.f, 10000), true)->Kinds == 0);
}

TEST_CASE("a character's speed comes from two reports of its game", "[drift]")
{
    REQUIRE(DriftRules::SpeedBetween(Alive(0.f, 0.f, 100.f, 10000), Alive(300.f, 400.f, 100.f, 12000)) == 250.f);
    REQUIRE(DriftRules::SpeedBetween(Alive(0.f, 0.f, 100.f, 0), Alive(300.f, 400.f, 100.f, 12000)) == 0.f);
    REQUIRE(DriftRules::SpeedBetween(Alive(0.f, 0.f, 100.f, 12000), Alive(300.f, 400.f, 100.f, 12000)) == 0.f);
}

TEST_CASE("height and small health gaps do not count", "[drift]")
{
    DriftRules::Sample high = Alive(0.f, 0.f, 100.f, 10000);
    high.Z = 900.f;
    REQUIRE(DriftRules::Compare(Alive(0.f, 0.f, 100.f, 10000), high, false)->Kinds == 0);
    // Ten points of a big health pool are under its tenth.
    REQUIRE(DriftRules::Compare(Alive(0.f, 0.f, 400.f, 10000), Alive(0.f, 0.f, 380.f, 10000), false)->Kinds == 0);
}

TEST_CASE("two bodies are not compared by health", "[drift]")
{
    DriftRules::Sample owner = Alive(0.f, 0.f, 0.f, 10000);
    owner.Dead = true;
    DriftRules::Sample copy = Alive(0.f, 0.f, 60.f, 10000);
    copy.Dead = true;
    REQUIRE(DriftRules::Compare(owner, copy, false)->Kinds == 0);
}

TEST_CASE("reports of different moments, or without one, are not compared", "[drift]")
{
    REQUIRE_FALSE(DriftRules::Compare(Alive(0.f, 0.f, 100.f, 10000), Alive(0.f, 0.f, 100.f, 12000), false));
    REQUIRE_FALSE(DriftRules::Compare(Alive(0.f, 0.f, 100.f, 0), Alive(0.f, 0.f, 100.f, 0), false));
}

TEST_CASE("a drift opens after two differing reports and closes after two agreeing ones", "[drift]")
{
    DriftRules::Streak streak{};
    REQUIRE(DriftRules::Step(streak, true) == DriftRules::Change::kNone);
    REQUIRE(DriftRules::Step(streak, true) == DriftRules::Change::kOpened);
    REQUIRE(DriftRules::Step(streak, true) == DriftRules::Change::kNone);
    REQUIRE(DriftRules::Step(streak, false) == DriftRules::Change::kNone);
    REQUIRE(DriftRules::Step(streak, false) == DriftRules::Change::kClosed);
    REQUIRE_FALSE(streak.Open);
}

TEST_CASE("one late report neither opens nor closes a drift", "[drift]")
{
    DriftRules::Streak streak{};
    DriftRules::Step(streak, true);
    REQUIRE(DriftRules::Step(streak, false) == DriftRules::Change::kNone);
    REQUIRE(DriftRules::Step(streak, true) == DriftRules::Change::kNone);
    REQUIRE_FALSE(streak.Open);
}

TEST_CASE("the ways a drift differs are named for the log", "[drift]")
{
    REQUIRE(std::strcmp(DriftRules::DescribeKinds(0), "none") == 0);
    REQUIRE(std::strcmp(DriftRules::DescribeKinds(DriftRules::kLife | DriftRules::kHealth), "life, health") == 0);
}
