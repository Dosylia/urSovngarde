// How the sync audit judges the first step's kinds (server/AuditRules.h).

#include <catch2/catch.hpp>

#include <AuditRules.h>

using AuditLedger::Verdict;

TEST_CASE("a game's hour agrees within six game minutes, across midnight too, and a shared skip is on purpose", "[audit]")
{
    REQUIRE(AuditRules::JudgeGameTime(13050, false, 13.f) == Verdict::kAgrees);
    REQUIRE(AuditRules::JudgeGameTime(13300, false, 13.f) == Verdict::kDiffers);
    REQUIRE(AuditRules::JudgeGameTime(23980, false, 0.02f) == Verdict::kAgrees);
    REQUIRE(AuditRules::JudgeGameTime(6000, true, 13.f) == Verdict::kOnPurpose);
}

TEST_CASE("weather is compared under one sky only, and the map's weather is on purpose", "[audit]")
{
    const AuditRules::WeatherSeen cRain{0x10A241, false, 0x3C, false};
    AuditRules::WeatherSeen clear = cRain;
    clear.Weather = 0x12F89;
    REQUIRE(AuditRules::JudgeWeather(cRain, cRain) == Verdict::kAgrees);
    REQUIRE(AuditRules::JudgeWeather(cRain, clear) == Verdict::kDiffers);

    AuditRules::WeatherSeen indoors = clear;
    indoors.Indoors = true;
    REQUIRE_FALSE(AuditRules::JudgeWeather(cRain, indoors).has_value());

    AuditRules::WeatherSeen otherWorld = clear;
    otherWorld.World = 0x16BB4;
    REQUIRE_FALSE(AuditRules::JudgeWeather(cRain, otherWorld).has_value());

    AuditRules::WeatherSeen map = clear;
    map.MapWeather = true;
    REQUIRE(AuditRules::JudgeWeather(cRain, map) == Verdict::kOnPurpose);
}

TEST_CASE("outdoors an NPC's world counts, indoors its cell", "[audit]")
{
    REQUIRE(AuditRules::JudgeCell(0x9B71, 0x3C, 0x9B72, 0x3C) == Verdict::kAgrees);
    REQUIRE(AuditRules::JudgeCell(0x9B71, 0x3C, 0x133C6, 0) == Verdict::kDiffers);
    REQUIRE(AuditRules::JudgeCell(0x133C6, 0, 0x133C6, 0) == Verdict::kAgrees);
    REQUIRE(AuditRules::JudgeCell(0x133C6, 0, 0x16200, 0) == Verdict::kDiffers);
}

TEST_CASE("an NPC a game should show is judged once things settle; one left behind outdoors is meant", "[audit]")
{
    AuditRules::ExistenceFacts facts{true, false, true, true};
    REQUIRE(AuditRules::JudgeExistence(facts) == Verdict::kDiffers);
    facts.Shown = true;
    REQUIRE(AuditRules::JudgeExistence(facts) == Verdict::kAgrees);

    facts.Settled = false;
    REQUIRE_FALSE(AuditRules::JudgeExistence(facts).has_value());

    AuditRules::ExistenceFacts leftBehind{false, true, true, true};
    REQUIRE(AuditRules::JudgeExistence(leftBehind) == Verdict::kOnPurpose);
    leftBehind.Outdoors = false;
    REQUIRE(AuditRules::JudgeExistence(leftBehind) == Verdict::kDiffers);

    const AuditRules::ExistenceFacts cNeither{false, false, true, true};
    REQUIRE_FALSE(AuditRules::JudgeExistence(cNeither).has_value());
}

TEST_CASE("one NPC made by two games at one spot is a double; one game's, far apart, or elsewhere is not", "[audit]")
{
    const std::vector<AuditRules::Body> cBodies{
        {10, 0xBAD, 0x3C, 1, 0.f, 0.f, 0.f},
        {11, 0xBAD, 0x3C, 2, 60.f, 40.f, 0.f},
        {12, 0xBAD, 0x3C, 1, 50.f, 0.f, 0.f},
        {13, 0xBAD, 0x3C, 2, 5000.f, 0.f, 0.f},
        {14, 0xBAD, 0x133C6, 2, 0.f, 0.f, 0.f},
        {15, 0xF00D, 0x3C, 2, 0.f, 10.f, 0.f},
    };
    const auto cPairs = AuditRules::FindDoubles(cBodies);
    REQUIRE(cPairs.size() == 2);
    REQUIRE(cPairs[0] == std::pair<uint32_t, uint32_t>{10, 11});
    REQUIRE(cPairs[1] == std::pair<uint32_t, uint32_t>{11, 12});
}

TEST_CASE("a game's report delays come out as least, median and most", "[audit]")
{
    std::vector<int64_t> delays{40, -3, 25, 30, 900};
    const auto cStats = AuditRules::StatsOf(delays);
    REQUIRE(cStats.Count == 5);
    REQUIRE(cStats.LeastMs == -3);
    REQUIRE(cStats.MedianMs == 30);
    REQUIRE(cStats.MostMs == 900);
    std::vector<int64_t> none;
    REQUIRE(AuditRules::StatsOf(none).Count == 0);
}
