// The sync audit's impacts: where one shot landed in each game, kept through the matching (server/AuditEvents.h), compared (server/AuditRules.h) and counted (server/AuditLedger.h).

#include <catch2/catch.hpp>

#include <AuditEvents.h>
#include <AuditKinds.h>
#include <AuditLedger.h>
#include <AuditRules.h>

TEST_CASE("each game's impact point comes out of the matching beside the game that saw it", "[audit]")
{
    AuditEvents::Matcher matcher;
    const AuditEvents::Key cShot{AuditKinds::kImpact, 0x14, 0xABCDEF};
    REQUIRE(matcher.Add(cShot, 1, 10000, {1, 2}, 1, {100, 200, 300, 0x2A, 8}));
    REQUIRE(matcher.Add(cShot, 2, 10150, {1, 2}, 1, {110, 200, 300, 0x2A, 8}));
    const std::vector<AuditEvents::Outcome> cDue = matcher.TakeDue(10000 + AuditEvents::WindowOf(AuditKinds::kImpact));
    REQUIRE(cDue.size() == 1);
    REQUIRE(cDue[0].SeenBy == std::vector<uint32_t>{1, 2});
    REQUIRE(cDue[0].Values.size() == 2);
    REQUIRE(cDue[0].Values[0] == std::vector<int64_t>{100, 200, 300, 0x2A, 8});
    REQUIRE(cDue[0].Values[1] == std::vector<int64_t>{110, 200, 300, 0x2A, 8});
    REQUIRE(cDue[0].MissedBy.empty());
}

TEST_CASE("a game that could not launch a shot is not said to have missed where it landed, however long it flew", "[audit]")
{
    constexpr uint64_t cWindow = 5000;
    REQUIRE(AuditEvents::WindowOf(AuditKinds::kImpact) == cWindow);
    const AuditEvents::Key cShot{AuditKinds::kImpact, 0x14, 0xABCDEF};
    for (const uint64_t cFlight : {50ull, 4000ull, 9000ull})
    {
        INFO(cFlight);
        AuditEvents::Matcher matcher;
        REQUIRE(matcher.Excuse(cShot, 2, 10000));
        REQUIRE(matcher.TakeDue(10000 + cFlight).empty());
        REQUIRE(matcher.Add(cShot, 1, 10000 + cFlight, {1, 2, 3}, 1, {100, 200, 300, 0x2A, 8}));
        const std::vector<AuditEvents::Outcome> cDue = matcher.TakeDue(10000 + cFlight + cWindow);
        REQUIRE(cDue.size() == 1);
        // The third game said nothing, so it did miss it; the second is not counted as one that saw it, nor does its word stretch the time between the sightings.
        REQUIRE(cDue[0].MissedBy == std::vector<uint32_t>{3});
        REQUIRE(cDue[0].SeenBy == std::vector<uint32_t>{1});
        REQUIRE(cDue[0].GapMs == 0);
    }
}

TEST_CASE("a shot no game launched is no event, and a word long past excuses nothing", "[audit]")
{
    AuditEvents::Matcher matcher;
    const AuditEvents::Key cShot{AuditKinds::kImpact, 0x14, 0xABCDEF};
    REQUIRE(matcher.Excuse(cShot, 2, 10000));
    REQUIRE(matcher.TakeDue(20000).empty());
    const uint64_t cLater = 10000 + AuditEvents::Matcher::kExcusedFor + 1;
    REQUIRE(matcher.Add(cShot, 1, cLater, {1, 2}, 1, {100, 200, 300, 0x2A, 8}));
    const std::vector<AuditEvents::Outcome> cDue = matcher.TakeDue(cLater + AuditEvents::WindowOf(AuditKinds::kImpact));
    REQUIRE(cDue.size() == 1);
    REQUIRE(cDue[0].MissedBy == std::vector<uint32_t>{2});
}

TEST_CASE("impacts close together on the same actor agree; far apart, or on another actor, they differ", "[audit]")
{
    const std::vector<int64_t> cCounting{1000, 2000, 300, 0x2A, 8};

    const auto cClose = AuditRules::JudgeImpacts({cCounting, {1020, 2000, 300, 0x2A, 8}}, 0);
    REQUIRE(cClose.has_value());
    REQUIRE(cClose->FarthestUnits == 20);
    REQUIRE(cClose->Agrees);

    const auto cFar = AuditRules::JudgeImpacts({{1000, 2000 + AuditRules::kImpactAgreeUnits + 1, 300, 0x2A, 8}, cCounting}, 1);
    REQUIRE(cFar.has_value());
    REQUIRE_FALSE(cFar->HitDiffers);
    REQUIRE_FALSE(cFar->Agrees);

    const auto cOtherActor = AuditRules::JudgeImpacts({cCounting, {1000, 2000, 300, 0, 1}}, 0);
    REQUIRE(cOtherActor.has_value());
    REQUIRE(cOtherActor->FarthestUnits == 0);
    REQUIRE(cOtherActor->HitDiffers);
    REQUIRE_FALSE(cOtherActor->Agrees);
}

TEST_CASE("the farthest game's impact is the one measured", "[audit]")
{
    const auto cJudgement = AuditRules::JudgeImpacts({{0, 0, 0, 0, 0}, {3, 4, 0, 0, 0}, {0, 0, 50, 0, 0}}, 0);
    REQUIRE(cJudgement.has_value());
    REQUIRE(cJudgement->FarthestUnits == 50);
}

TEST_CASE("a broken report's far-off point is held, not overflowed", "[audit]")
{
    const auto cJudgement = AuditRules::JudgeImpacts({{INT64_MIN, 0, 0, 0, 0}, {INT64_MAX, 0, 0, 0, 0}}, 0);
    REQUIRE(cJudgement.has_value());
    REQUIRE(cJudgement->FarthestUnits == 2 * AuditRules::kFarthestImpactUnits);
    REQUIRE_FALSE(cJudgement->Agrees);
}

TEST_CASE("impacts are not compared without the counting game's and another's, each with a point and the actor hit", "[audit]")
{
    REQUIRE_FALSE(AuditRules::JudgeImpacts({{0, 0, 0, 0, 0}}, 0).has_value());
    REQUIRE_FALSE(AuditRules::JudgeImpacts({{0, 0, 0, 0, 0}, {1, 1, 1, 0, 0}}, 2).has_value());
    REQUIRE_FALSE(AuditRules::JudgeImpacts({{0, 0, 0}, {1, 1, 1, 0, 0}}, 0).has_value());
    REQUIRE_FALSE(AuditRules::JudgeImpacts({{0, 0, 0, 0, 0}, {1, 1}}, 0).has_value());
}

TEST_CASE("impacts are counted as compared, with their distances, and the totals line carries the distances", "[audit]")
{
    AuditLedger::Book book;
    book.NoteMeasured(AuditKinds::kImpact, true, 10);
    book.NoteMeasured(AuditKinds::kImpact, false, 90);
    const AuditLedger::Totals& acTotals = book.Minute(AuditKinds::kImpact);
    REQUIRE(acTotals.Compared == 2);
    REQUIRE(acTotals.Agreed == 1);
    REQUIRE(acTotals.Differed == 1);
    REQUIRE(acTotals.ApartMostCm == 90);
    REQUIRE(AuditLedger::FormatTotals(AuditKinds::kImpact, acTotals, 0) ==
            "kind=impact compared=2 agreed=1 differed=1 onpurpose=0 opened=0 closed=0 opennow=0 longestms=0 events=0 missed=0 refused=0 gapavgms=0 gapmostms=0 apartavgcm=50 "
            "apartmostcm=90");
}
