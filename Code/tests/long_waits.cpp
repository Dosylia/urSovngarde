// When a wait for a model is told (client/Games/Skyrim/Watches/LongWaits.h).

#include <catch2/catch.hpp>

#include <Games/Skyrim/Watches/LongWaits.h>

using namespace std::chrono_literals;

namespace
{
const LongWaits::TTime cStart{100s};
const std::vector<uint64_t> cSword{0x1359D};
const std::vector<uint64_t> cNone{};
} // namespace

TEST_CASE("a long wait is told once while it lasts, and once when it is over", "[long-waits]")
{
    LongWaits waits;
    REQUIRE(waits.Look(cSword, cStart).empty());
    REQUIRE(waits.Look(cSword, cStart + 4900ms).empty());
    const auto cLong = waits.Look(cSword, cStart + 5s);
    REQUIRE(cLong.size() == 1);
    REQUIRE(cLong[0].Who == 0x1359D);
    REQUIRE(cLong[0].StillWaits);
    REQUIRE(waits.Look(cSword, cStart + 10s).empty());
    const auto cOver = waits.Look(cNone, cStart + 20s);
    REQUIRE(cOver.size() == 1);
    REQUIRE_FALSE(cOver[0].StillWaits);
    REQUIRE(cOver[0].For == 20s);
    REQUIRE(waits.Look(cNone, cStart + 21s).empty());
}

TEST_CASE("a short wait says nothing, and a new one starts from zero", "[long-waits]")
{
    LongWaits waits;
    waits.Look(cSword, cStart);
    REQUIRE(waits.Look(cNone, cStart + 500ms).empty());
    waits.Look(cSword, cStart + 1s);
    REQUIRE(waits.Look(cSword, cStart + 5500ms).empty());
    REQUIRE(waits.Look(cSword, cStart + 6s).size() == 1);
}

TEST_CASE("each thing has its own wait, and a loading screen ends them all without a word", "[long-waits]")
{
    LongWaits waits;
    waits.Look(cSword, cStart);
    const std::vector<uint64_t> cBoth{0x1359D, 0xFE2848A6};
    REQUIRE(waits.Look(cBoth, cStart + 3s).empty());
    REQUIRE(waits.Look(cBoth, cStart + 5s).size() == 1);
    REQUIRE(waits.Look(cBoth, cStart + 8s).size() == 1);
    waits.Forget();
    REQUIRE(waits.Look(cNone, cStart + 9s).empty());
}
