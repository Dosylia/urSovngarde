// Which blows of another player's copy this game leaves out (client/Copies/CopyBlowRule.h).

#include <catch2/catch.hpp>

#include <Copies/CopyBlowRule.h>

using CopyBlowRule::Blow;
using CopyBlowRule::IsLeftOut;

TEST_CASE("A player copy's blow on a friendly NPC is left out", "[copy_blow]")
{
    CHECK(IsLeftOut(Blow{.IsByPlayerCopy = true, .IsTargetRunHere = true, .IsOnPlayer = false, .IsOnEnemy = false}));
}

TEST_CASE("A player copy's blow on an enemy is shown", "[copy_blow]")
{
    CHECK_FALSE(IsLeftOut(Blow{.IsByPlayerCopy = true, .IsTargetRunHere = true, .IsOnPlayer = false, .IsOnEnemy = true}));
}

TEST_CASE("A player copy's blow on an NPC another game runs is shown", "[copy_blow]")
{
    CHECK_FALSE(IsLeftOut(Blow{.IsByPlayerCopy = true, .IsTargetRunHere = false, .IsOnPlayer = false, .IsOnEnemy = false}));
}

TEST_CASE("A blow on a player is left to the rules between players", "[copy_blow]")
{
    CHECK_FALSE(IsLeftOut(Blow{.IsByPlayerCopy = true, .IsTargetRunHere = true, .IsOnPlayer = true, .IsOnEnemy = false}));
}

TEST_CASE("This player's and an NPC's blows are the game's own affair", "[copy_blow]")
{
    CHECK_FALSE(IsLeftOut(Blow{.IsByPlayerCopy = false, .IsTargetRunHere = true, .IsOnPlayer = false, .IsOnEnemy = false}));
}
