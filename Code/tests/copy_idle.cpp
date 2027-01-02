// When a copy of an NPC is to get up from a chair, a bed or its knees, as its owner's game has it on its feet (client/Copies/CopyIdleRule.h).

#include <catch2/catch.hpp>

#include <Copies/CopyIdleRule.h>

using CopyIdleRule::Watch;

namespace
{
/**
 * Give a watch reports one after the other, each of a copy that is down while its owner has it up.
 *
 * @param aWatch The watch.
 * @param aTick The tick of the last report; moved on.
 * @param aReports How many.
 * @return How many times the copy was told to get up.
 */
uint32_t TellsIn(Watch& aWatch, uint64_t& aTick, const uint32_t aReports)
{
    uint32_t told = 0;
    for (uint32_t i = 0; i < aReports; ++i)
        told += aWatch.Take(true, true, ++aTick) != 0 ? 1 : 0;
    return told;
}
} // namespace

TEST_CASE("a body that sits, kneels or lies is low, one that stands is not, whatever its size", "[copies]")
{
    // The heights the rig measured, on a leg of 72 units: seated 23 to 32, kneeling 35 to 40, standing about 68.
    for (const float cHips : {0.f, 23.f, 32.f, 35.f, 40.f})
        REQUIRE(CopyIdleRule::IsBodyLow(cHips, 72.f));
    for (const float cHips : {58.f, 68.f})
        REQUIRE(!CopyIdleRule::IsBodyLow(cHips, 72.f));
    // A child, two thirds as tall.
    REQUIRE(!CopyIdleRule::IsBodyLow(45.f, 48.f));
    REQUIRE(CopyIdleRule::IsBodyLow(21.f, 48.f));
    REQUIRE(!CopyIdleRule::IsBodyLow(0.f, 0.f));
}

TEST_CASE("a copy gets up once its owner has it up for long enough", "[copies]")
{
    Watch watch;
    uint64_t tick = 100;
    REQUIRE(TellsIn(watch, tick, CopyIdleRule::kReportsWrong - 1) == 0);
    REQUIRE(watch.Take(true, true, ++tick) == 1);
}

TEST_CASE("a copy that sits where its owner has it sitting stays", "[copies]")
{
    Watch watch;
    for (uint64_t tick = 1; tick <= 50; ++tick)
        REQUIRE(watch.Take(true, false, tick) == 0);
}

TEST_CASE("a report read before says nothing new, as an owner that went quiet may have it sitting by now", "[copies]")
{
    Watch watch;
    for (uint32_t i = 0; i < 50; ++i)
        REQUIRE(watch.Take(true, true, 100) == 0);
}

TEST_CASE("a copy whose owner has it down again in between is not told", "[copies]")
{
    Watch watch;
    uint64_t tick = 100;
    REQUIRE(TellsIn(watch, tick, CopyIdleRule::kReportsWrong - 1) == 0);
    REQUIRE(watch.Take(true, false, ++tick) == 0);
    REQUIRE(TellsIn(watch, tick, CopyIdleRule::kReportsWrong - 1) == 0);
}

TEST_CASE("a copy that stays down is told only so many times, each order counted, and again from the first once it was up", "[copies]")
{
    Watch watch;
    uint64_t tick = 100;
    REQUIRE(TellsIn(watch, tick, CopyIdleRule::kReportsWrong) == 1);
    REQUIRE(TellsIn(watch, tick, CopyIdleRule::kReportsWrong - 1) == 0);
    REQUIRE(watch.Take(true, true, ++tick) == 2);
    REQUIRE(TellsIn(watch, tick, 100) == CopyIdleRule::kMostOrders - 2);
    REQUIRE(watch.Take(false, true, ++tick) == 0);
    REQUIRE(TellsIn(watch, tick, CopyIdleRule::kReportsWrong - 1) == 0);
    REQUIRE(watch.Take(true, true, ++tick) == 1);
}
