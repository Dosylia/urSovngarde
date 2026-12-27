// What a replayed action does to a copy's place in furniture (client/Copies/ReplayedIdleRule.h).
// The names are those the games sent in a session in which an NPC taken over at a table never moved again.

#include <catch2/catch.hpp>

#include <Copies/ReplayedIdleRule.h>

using ReplayedIdleRule::Change;
using ReplayedIdleRule::Read;

TEST_CASE("A replayed action's name says whether it puts a copy into furniture", "[replayed-idle]")
{
    SECTION("sitting down, leaning and lying down do, at once or not")
    {
        for (const char* cpEvent : {"IdleTableEnterInstant", "IdleChairFrontEnter", "IdleChairEnterInstant", "IdleRailLeanEnterInstant", "idleBedLeftEnterStart"})
        {
            INFO(cpEvent);
            REQUIRE(Read(cpEvent) == Change::kIntoFurniture);
        }
    }
    SECTION("getting up, and what puts a graph back to standing, take it out")
    {
        for (const char* cpEvent : {"IdleChairExitStart", "IdleFurnitureExit", "idleTableBackExit", "IdleForceDefaultState", "IdleStop", "IdleStopInstant", "ReturnToDefault",
                                    "IdleWoodChopStop", "IdleMesmerizeStop"})
        {
            INFO(cpEvent);
            REQUIRE(Read(cpEvent) == Change::kOutOfFurniture);
        }
    }
    SECTION("an idle a script holds an NPC in does not count, as its AI would not put it back")
    {
        REQUIRE(Read("IdleCartPrisonerBEnterInstant") == Change::kNone);
        REQUIRE(Read("IdleBoundKneesEnterInstant") == Change::kNone);
        REQUIRE(Read("IdleExecutionerEnter") == Change::kNone);
    }
    SECTION("walking, fighting and an idle on the spot change nothing")
    {
        for (const char* cpEvent : {"moveStart", "attackStart", "IdleCartPrisonerBSway", "IdleActivateDoor", "TurnLeft", ""})
        {
            INFO(cpEvent);
            REQUIRE(Read(cpEvent) == Change::kNone);
        }
    }
}
