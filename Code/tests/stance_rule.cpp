// Which nodes the walk rebuild builds again (client/Copies/StanceRule.h).

#include <catch2/catch.hpp>

#include <Copies/StanceRule.h>

TEST_CASE("Every helper node above a bone is built again, whatever it is called", "[stance_rule]")
{
    // Root bone, two helpers of two skeleton mods, a bone under them.
    const std::vector<bool> cRebuilt = StanceRule::WithEveryNodeAbove({-1, 0, 1, 2}, {true, false, false, true});

    CHECK(cRebuilt == std::vector<bool>{true, true, true, true});
}

TEST_CASE("A physics bone or a worn object with no bone below it is not built again", "[stance_rule]")
{
    // A bone with a skirt's two physics bones below it, a helper with a bone below it, and a worn object.
    const std::vector<bool> cRebuilt = StanceRule::WithEveryNodeAbove({-1, 0, 1, 0, 3, 3}, {true, false, false, false, true, false});

    CHECK(cRebuilt == std::vector<bool>{true, false, false, true, true, false});
}
