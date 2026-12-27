// When an NPC copy takes its owner's health (client/Copies/CopyHealthCorrection.h).

#include <catch2/catch.hpp>

#include <Copies/CopyHealthCorrection.h>

namespace
{
//! No blow in this game.
constexpr float kNoHit = 1e9f;
//! The copy health floor ActorValueService uses.
constexpr float kFloor = 1.f;
} // namespace

TEST_CASE("a copy far below its owner's health takes it", "[copy-health]")
{
    REQUIRE(CopyHealthCorrection::Target(20.f, 50.f, kFloor, kNoHit) == 50.f);
    REQUIRE(CopyHealthCorrection::Target(29.f, 17.f, kFloor, kNoHit) == 17.f);
}

TEST_CASE("a small gap is left to the blows on their way", "[copy-health]")
{
    REQUIRE_FALSE(CopyHealthCorrection::Target(42.f, 50.f, kFloor, kNoHit));
    // Within a tenth of a big pool.
    REQUIRE_FALSE(CopyHealthCorrection::Target(380.f, 400.f, kFloor, kNoHit));
}

TEST_CASE("a big creature's copy is still put right past fifty points", "[copy-health]")
{
    REQUIRE(CopyHealthCorrection::Target(2900.f, 3000.f, kFloor, kNoHit) == 3000.f);
    REQUIRE_FALSE(CopyHealthCorrection::Target(2960.f, 3000.f, kFloor, kNoHit));
}

TEST_CASE("a copy hit here just now is not raised, but may be lowered", "[copy-health]")
{
    REQUIRE_FALSE(CopyHealthCorrection::Target(20.f, 50.f, kFloor, 0.5f));
    REQUIRE(CopyHealthCorrection::Target(20.f, 50.f, kFloor, 2.f) == 50.f);
    REQUIRE(CopyHealthCorrection::Target(50.f, 20.f, kFloor, 0.5f) == 20.f);
}

TEST_CASE("an owner at or below the floor sets the copy to the floor, once", "[copy-health]")
{
    REQUIRE(CopyHealthCorrection::Target(40.f, -5.f, kFloor, kNoHit) == kFloor);
    // Already at the floor: nothing to correct.
    REQUIRE_FALSE(CopyHealthCorrection::Target(kFloor, -5.f, kFloor, kNoHit));
}
