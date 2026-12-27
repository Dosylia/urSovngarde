// What a replayed action may do to a copy's life (client/Copies/ReplayedLifeRule.h).

#include <catch2/catch.hpp>

#include <Copies/ReplayedLifeRule.h>

using namespace ReplayedLifeRule;

TEST_CASE("A replayed action never marks a living copy dead", "[replayed-life]")
{
    SECTION("the copy stays alive when its owner did the action dying or dead")
    {
        REQUIRE(KeepsOwnLife(LifeStates::kAlive, LifeStates::kDying, false));
        REQUIRE(KeepsOwnLife(LifeStates::kAlive, LifeStates::kDead, false));
        REQUIRE(KeepsOwnLife(LifeStates::kBleedout, LifeStates::kDead, false));
    }
    SECTION("a dead copy is not stood up by an action from before the death")
    {
        REQUIRE(KeepsOwnLife(LifeStates::kDead, LifeStates::kAlive, false));
        REQUIRE(KeepsOwnLife(LifeStates::kDying, LifeStates::kAlive, false));
    }
    SECTION("a copy the game refused to kill is marked, as nothing else will")
    {
        REQUIRE_FALSE(KeepsOwnLife(LifeStates::kAlive, LifeStates::kDead, true));
        REQUIRE(KeepsOwnLife(LifeStates::kDead, LifeStates::kAlive, true));
    }
    SECTION("every other life state still comes with the action")
    {
        REQUIRE_FALSE(KeepsOwnLife(LifeStates::kAlive, LifeStates::kAlive, false));
        REQUIRE_FALSE(KeepsOwnLife(LifeStates::kAlive, LifeStates::kBleedout, false));
        REQUIRE_FALSE(KeepsOwnLife(LifeStates::kBleedout, LifeStates::kAlive, false));
        REQUIRE_FALSE(KeepsOwnLife(LifeStates::kAlive, LifeStates::kUnconscious, false));
    }
}

TEST_CASE("A dead owner's action waits for the death message", "[replayed-life]")
{
    SECTION("it waits while the copy lives, and plays once the copy has died")
    {
        REQUIRE(WaitsForDeath(LifeStates::kAlive, LifeStates::kDying, 0));
        REQUIRE(WaitsForDeath(LifeStates::kAlive, LifeStates::kDead, 110));
        REQUIRE_FALSE(WaitsForDeath(LifeStates::kDying, LifeStates::kDying, 110));
    }
    SECTION("it holds up the actions behind it for half a second at most")
    {
        REQUIRE(WaitsForDeath(LifeStates::kAlive, LifeStates::kDead, 499));
        REQUIRE_FALSE(WaitsForDeath(LifeStates::kAlive, LifeStates::kDead, 500));
        REQUIRE_FALSE(WaitsForDeath(LifeStates::kAlive, LifeStates::kDead, 60000));
    }
    SECTION("a living owner's action never waits")
    {
        REQUIRE_FALSE(WaitsForDeath(LifeStates::kAlive, LifeStates::kAlive, 0));
        REQUIRE_FALSE(WaitsForDeath(LifeStates::kDead, LifeStates::kAlive, 0));
    }
}
