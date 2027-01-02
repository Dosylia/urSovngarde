// When a copy is told to stop its walk, as it walks on the spot while its owner's game reports it standing (client/Copies/CopyStrideRule.h).

#include <catch2/catch.hpp>

#include <Copies/CopyStrideRule.h>

using CopyStrideRule::Watch;
using CopyStrideRule::Window;

namespace
{
constexpr Window cGlides{2.f, 90.f};
constexpr Window cOnTheSpot{45.f, 0.f};
constexpr Window cWalks{45.f, 90.f};
constexpr Window cStands{2.f, 0.f};
} // namespace

TEST_CASE("only a copy whose feet walk while its owner's stands walks on the spot", "[copies]")
{
    REQUIRE(CopyStrideRule::WalksOnTheSpot(cOnTheSpot));
    REQUIRE(!CopyStrideRule::WalksOnTheSpot(cWalks));
    REQUIRE(!CopyStrideRule::WalksOnTheSpot(cStands));
    REQUIRE(!CopyStrideRule::WalksOnTheSpot(cGlides));
    // A walk whose owner stands has slowed down: the rig read 22 to 26 units over four windows.
    REQUIRE(CopyStrideRule::WalksOnTheSpot(Window{9.f, 0.f}));
    // Feet that step the body round are no walk.
    REQUIRE(!CopyStrideRule::WalksOnTheSpot(Window{20.f, 0.f, 0.5f}));
}

TEST_CASE("a copy is stopped in the second wrong window, so its owner's own end comes first", "[copies]")
{
    Watch watch;
    REQUIRE(!watch.Take(cOnTheSpot));
    REQUIRE(!watch.Take(cWalks));
    REQUIRE(!watch.Take(cOnTheSpot));
    REQUIRE(watch.Take(cOnTheSpot));
}

TEST_CASE("a copy that does not stop is told three times, and again once its legs were right", "[copies]")
{
    Watch watch;
    uint32_t stops = 0;
    for (int i = 0; i < 40; ++i)
        stops += watch.Take(cOnTheSpot);
    REQUIRE(stops == CopyStrideRule::kMostStops);
    REQUIRE(!watch.Take(cStands));
    REQUIRE(!watch.Take(cOnTheSpot));
    REQUIRE(watch.Take(cOnTheSpot));
}
