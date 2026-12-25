// What becomes of a freed node once its hold is over (client/Games/Skyrim/Watches/BoneHoldRules.h).

#include <catch2/catch.hpp>

#include <Games/Skyrim/Watches/BoneHoldRules.h>

#include <cmath>
#include <cstring>

namespace
{
/**
 * Mark a coordinate as BoneHold marks a freed node's.
 *
 * @param aValue The coordinate.
 * @return It once marked.
 */
float MarkedValue(const float aValue)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &aValue, sizeof(bits));
    bits = BoneHoldRules::Marked(bits);
    float marked = 0.f;
    std::memcpy(&marked, &bits, sizeof(marked));
    return marked;
}
} // namespace

TEST_CASE("a freed node nobody writes to goes back to the game", "[bone-hold]")
{
    REQUIRE(BoneHoldRules::MayGoBack("NPC R Clavicle [RClv]", 0, 0));
}

TEST_CASE("a freed node written even once is kept for good", "[bone-hold]")
{
    REQUIRE_FALSE(BoneHoldRules::MayGoBack("NPC R Clavicle [RClv]", 1, 0));
    REQUIRE_FALSE(BoneHoldRules::MayGoBack("NPC R Clavicle [RClv]", 38, BoneHoldRules::cMostKept - 1));
}

TEST_CASE("the loot list's node is kept for good before any write: it comes when the list is next shown", "[bone-hold]")
{
    REQUIRE_FALSE(BoneHoldRules::MayGoBack("LootMenu", 0, 0));
}

TEST_CASE("with too many nodes kept, only the loot list's is still kept", "[bone-hold]")
{
    REQUIRE(BoneHoldRules::MayGoBack("NPC R Clavicle [RClv]", 5, BoneHoldRules::cMostKept));
    REQUIRE_FALSE(BoneHoldRules::MayGoBack("LootMenu", 0, BoneHoldRules::cMostKept));
}

TEST_CASE("a marked coordinate differs from the one a writer puts back, and is where it was to any reader", "[bone-hold]")
{
    for (const float cValue : {0.f, 5.f, -0.073f, -10.f, 107000.f})
    {
        const float cMarked = MarkedValue(cValue);
        REQUIRE(std::memcmp(&cMarked, &cValue, sizeof(float)) != 0);
        REQUIRE(std::isfinite(cMarked));
        REQUIRE(std::abs(cMarked - cValue) < 0.01f);
    }
}
