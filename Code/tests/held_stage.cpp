// In which order the quest stages other games reached wait to be applied here (client/Copies/HeldStageRule.h).

#include <catch2/catch.hpp>

#include <Copies/HeldStageRule.h>

#include <vector>

namespace
{
using Stages = std::vector<uint16_t>;

// The waiting stages once aStage is added, with a playing scene holding aHeldByScene (0 for none).
Stages Add(Stages aStages, const uint16_t aStage, const bool aScriptsRun, const uint16_t aHeldByScene = 0)
{
    aStages.insert(HeldStageRule::PlaceFor(aStages, aStage, aScriptsRun, [aHeldByScene](const uint16_t aWaiting) { return aWaiting == aHeldByScene; }), aStage);
    return aStages;
}
} // namespace

TEST_CASE("Quest stages wait in the order their scripts need", "[held-stage]")
{
    SECTION("behind a stage whose scripts run, they keep the order the other game ran them in")
    {
        REQUIRE(Add({220}, 200, true) == Stages{220, 200});
        REQUIRE(Add({220, 200}, 250, true) == Stages{220, 200, 250});
    }
    SECTION("with no scripts running, a lower stage goes first")
    {
        REQUIRE(Add({40}, 30, false) == Stages{30, 40});
        REQUIRE(Add({30, 40}, 50, false) == Stages{30, 40, 50});
    }
    SECTION("a lower stage is not held up behind one a scene holds, whether scripts run or not")
    {
        REQUIRE(Add({40}, 30, true, 40) == Stages{30, 40});
        REQUIRE(Add({40}, 30, false, 40) == Stages{30, 40});
        REQUIRE(Add({220, 250}, 200, true, 250) == Stages{220, 200, 250});
    }
    SECTION("a higher stage still goes behind one a scene holds")
    {
        REQUIRE(Add({40}, 50, true, 40) == Stages{40, 50});
    }
}
