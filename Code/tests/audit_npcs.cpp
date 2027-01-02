// How the sync audit judges what an NPC shows (server/AuditRules.h JudgeCopyState), and the legs measure each game takes (client/Audit/LegSwing.h).

#include <catch2/catch.hpp>

#include <Audit/LegSwing.h>
#include <AuditKinds.h>
#include <AuditRules.h>

using AuditLedger::Verdict;

namespace
{
/**
 * Judge one kind between an owner's numbers and a copy's.
 *
 * @param aKind The kind.
 * @param acOwner The owner's game's numbers.
 * @param acCopy The other game's.
 * @return The verdict.
 */
std::optional<Verdict> Judge(const uint16_t aKind, const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy)
{
    return AuditRules::JudgeCopyState(aKind, acOwner, acCopy);
}
} // namespace

TEST_CASE("a copy walking on the spot while its owner's stands differs in its legs; a slowing walk does not", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kNpcLegs, {3, 8}, {48, 8}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcLegs, {60, 8}, {2, 8}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcLegs, {40, 8}, {55, 8}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kNpcLegs, {3, 8}, {15, 8}) == Verdict::kAgrees);
}

TEST_CASE("standing, sitting and lying are told apart by the pelvis, with a band where nothing is said", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kNpcPosture, {72}, {38}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcPosture, {40}, {8}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcPosture, {72}, {68}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kNpcPosture, {72}, {55}) == Verdict::kAgrees);
}

TEST_CASE("a rider on its horse in one game only, or on another horse, differs", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kNpcMount, {0x10003A}, {0}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcMount, {0x10003A}, {0x20001B}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcMount, {0}, {0}) == Verdict::kAgrees);
}

TEST_CASE("thrown down in one game only differs; how it lies does not", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kNpcKnock, {0}, {3}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcKnock, {2}, {3}) == Verdict::kAgrees);
}

TEST_CASE("other armour, by count or by which pieces, differs", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kNpcWorn, {5, 0x1234}, {0, static_cast<int64_t>(0xCBF29CE484222325ull)}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcWorn, {5, 0x1234}, {5, 0x9999}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcWorn, {5, 0x1234}, {5, 0x1234}) == Verdict::kAgrees);
    // A copy that wears its clothes and shows none of them is naked; so is one that shows another piece in the same slots wrong.
    REQUIRE(Judge(AuditKinds::kNpcDressed, {0x8C, 0x1234}, {0, static_cast<int64_t>(0xCBF29CE484222325ull)}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcDressed, {0x8C, 0x1234}, {0x8C, 0x9999}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcDressed, {0x8C, 0x1234}, {0x8C, 0x1234}) == Verdict::kAgrees);
    REQUIRE_FALSE(Judge(AuditKinds::kNpcDressed, {0x8C}, {0x8C, 0x1234}).has_value());
}

TEST_CASE("the piece only one game's NPC wears is named, and none that the other game had no room to name", "[audit]")
{
    using AuditRules::PiecesOnlyIn;
    const std::vector<int64_t> cTwo{2, 0x1234, 0xA1, 0xB2};
    const std::vector<int64_t> cOne{1, 0x9999, 0xA1};
    REQUIRE(PiecesOnlyIn(cTwo, cOne) == std::vector<uint64_t>{0xB2});
    REQUIRE(PiecesOnlyIn(cOne, cTwo).empty());
    REQUIRE(PiecesOnlyIn(cTwo, {0, 0x5555}) == std::vector<uint64_t>{0xA1, 0xB2});

    // Seven worn, six named; the copy lacks the first, so it names the seventh.
    const std::vector<int64_t> cSeven{7, 0x1234, 1, 2, 3, 4, 5, 6};
    const std::vector<int64_t> cSix{6, 0x9999, 2, 3, 4, 5, 6, 7};
    REQUIRE(PiecesOnlyIn(cSeven, cSix) == std::vector<uint64_t>{1});
    REQUIRE(PiecesOnlyIn(cSix, cSeven).empty());
    REQUIRE(PiecesOnlyIn(cTwo, {}).empty());
}

TEST_CASE("the pieces named change no verdict", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kNpcWorn, {2, 0x1234, 0xA1, 0xB2}, {2, 0x1234}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kNpcWorn, {2, 0x1234, 0xA1, 0xB2}, {1, 0x9999, 0xA1}) == Verdict::kDiffers);
}

TEST_CASE("a dead body settled a little apart agrees; one that fell through the floor, or flew off, differs", "[audit]")
{
    REQUIRE(AuditKinds::IsCopyAgainstOwner(AuditKinds::kNpcBody));
    REQUIRE(Judge(AuditKinds::kNpcBody, {1000, 2000, 300}, {1060, 1950, 290}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kNpcBody, {1000, 2000, 300}, {1010, 2000, -900}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcBody, {1000, 2000, 300}, {3300, 2400, 300}) == Verdict::kDiffers);
    REQUIRE_FALSE(Judge(AuditKinds::kNpcBody, {1000, 2000}, {1000, 2000, 300}).has_value());
}

TEST_CASE("a sword in the hand in one game and in the sheath in the other differs", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kNpcHeld, {0, 0x12EB7, 1, 0, 0}, {0, 0x12EB7, 0, 1, 0}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcHeld, {0, 0x12EB7, 1, 0, 0}, {0, 0x13980, 1, 0, 0}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcHeld, {0, 0x12EB7, 1, 0, 1}, {0, 0x12EB7, 1, 0, 1}) == Verdict::kAgrees);
}

TEST_CASE("another weapon put away is told by what the body shows, not by what the game has equipped", "[audit]")
{
    // A guard at peace: his copy has no sword equipped, and his sheath is full in both games.
    REQUIRE(Judge(AuditKinds::kNpcHeld, {0, 0x12EB7, 0, 1, 0}, {0, 0, 0, 1, 0}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kNpcHeld, {0, 0x12EB7, 0, 1, 0}, {0, 0, 0, 0, 0}) == Verdict::kDiffers);
    REQUIRE(AuditKinds::IsCopyAgainstOwner(AuditKinds::kNpcWeaponShown));
    REQUIRE(Judge(AuditKinds::kNpcWeaponShown, {0, 0x12EB7}, {0, 0x12EB7}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kNpcWeaponShown, {0, 0x12EB7}, {0, 0x13980}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcWeaponShown, {0, 0x12EB7}, {0, 0}) == Verdict::kDiffers);
}

TEST_CASE("the clothes a copy shows are judged when it wears the same ones, and always when it shows none", "[audit]")
{
    const std::vector<int64_t> cWorn{2, 111, 0xA, 0xB};
    const std::vector<int64_t> cOtherWorn{1, 222, 0xC};
    REQUIRE(AuditRules::IsDressJudged(cWorn, cWorn, {4, 1}));
    REQUIRE(AuditRules::IsDressJudged(cWorn, cWorn, {0, 1}));
    REQUIRE(!AuditRules::IsDressJudged(cWorn, cOtherWorn, {4, 1}));
    REQUIRE(AuditRules::IsDressJudged(cWorn, cOtherWorn, {0, 1}));
    // An animal without the fur of the other game's variant wears nothing, and so is not naked.
    REQUIRE(!AuditRules::IsDressJudged(cOtherWorn, {0, 1}, {0, 1}));
    REQUIRE(!AuditRules::IsDressJudged(cWorn, {}, {}));
}

TEST_CASE("too few numbers, or a kind not judged here, give no verdict", "[audit]")
{
    REQUIRE_FALSE(Judge(AuditKinds::kNpcHeld, {0, 1}, {0, 1, 1, 0, 0}).has_value());
    REQUIRE_FALSE(Judge(AuditKinds::kGameTime, {13000, 0}, {13000, 0}).has_value());
    REQUIRE(Judge(AuditKinds::kNpcCell, {0, 0x9B71, 0, 0x3C}, {0, 0x133C6, 0, 0}) == Verdict::kDiffers);
}

TEST_CASE("legs that walk swing wide, legs that stand barely move", "[audit]")
{
    LegSwing walking;
    LegSwing standing;
    for (int i = 0; i < 8; ++i)
    {
        const float cStep = (i % 2 == 0) ? 30.f : -30.f;
        walking.Add({cStep, -cStep}, {5.f, -5.f});
        standing.Add({10.f + 0.5f * (i % 3), -10.f}, {2.f, 2.f + 0.3f * (i % 2)});
    }
    REQUIRE(walking.Samples() == 8);
    REQUIRE(walking.Span() > AuditRules::kLegsWalking);
    REQUIRE(standing.Span() < AuditRules::kLegsStill);
    REQUIRE(LegSwing{}.Span() == 0.f);
}

TEST_CASE("a player's copy with another item in a hand, or drawn in one game only, differs", "[audit]")
{
    const std::vector<int64_t> cSwordDrawn{1, 0x12EB7, 1, 0x12EB6, 1, 1, 0};
    REQUIRE(Judge(AuditKinds::kPlayerHeld, cSwordDrawn, {1, 0x12EB7, 1, 0x12EB6, 1, 1, 1}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kPlayerHeld, cSwordDrawn, {1, 0x13989, 1, 0x12EB6, 1, 1, 1}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kPlayerHeld, cSwordDrawn, {1, 0x12EB7, 0, 0, 1, 1, 1}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kPlayerHeld, cSwordDrawn, {1, 0x12EB7, 1, 0x12EB6, 0, 1, 0}) == Verdict::kDiffers);
}

TEST_CASE("a player's copy whose drawn weapon is not in its hand differs; a spell needs nothing in it", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kPlayerHeld, {1, 0x12EB7, 0, 0, 1, 1, 0}, {1, 0x12EB7, 0, 0, 1, 1, 0}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kPlayerHeld, {1, 0x12FCD, 0, 0, 1, 0, 0}, {1, 0x12FCD, 0, 0, 1, 0, 0}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kPlayerHeld, {1, 0x12EB7, 0, 0, 0, 1, 0}, {1, 0x12EB7, 0, 0, 0, 1, 0}) == Verdict::kAgrees);
}

TEST_CASE("a player's copy of another race or sex, or up while its player is down, differs", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kPlayerLook, {1, 0x13746, 1}, {1, 0x13746, 1}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kPlayerLook, {1, 0x13746, 1}, {1, 0x13746, 0}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kPlayerLook, {1, 0x8883C, 1}, {1, 0x13746, 1}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kPlayerDown, {1}, {0}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kPlayerDown, {0}, {0}) == Verdict::kAgrees);
}

TEST_CASE("a player's copy whose health bar shows clearly more or less differs, whatever the points", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kPlayerHealth, {300, 300}, {100, 100}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kPlayerHealth, {100, 300}, {140, 300}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kPlayerHealth, {100, 300}, {300, 300}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kPlayerHealth, {300, 300}, {0, 300}) == Verdict::kDiffers);
    // A killing blow leaves it below nothing, which is an empty bar all the same.
    REQUIRE(Judge(AuditKinds::kPlayerHealth, {-250, 300}, {0, 300}) == Verdict::kAgrees);
    // A copy is kept at 25 points, or at a quarter as it is made, while its player's own game has less.
    REQUIRE(Judge(AuditKinds::kPlayerHealth, {0, 100}, {25, 100}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kPlayerHealth, {3, 400}, {100, 400}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kPlayerHealth, {20, 100}, {100, 100}) == Verdict::kDiffers);
    REQUIRE(!AuditRules::JudgeCopyState(AuditKinds::kPlayerHealth, {300, 0}, {300, 300}));
}

TEST_CASE("a record names the plugins of what it holds, wears or is, and no plugin for a form made at run time", "[audit]")
{
    constexpr int64_t cMadeHere = AuditKinds::kMadeAtRunTime;
    using Plugins = std::vector<uint32_t>;
    const auto cPiece = [](const uint32_t aPlugin) { return static_cast<int64_t>(AuditKinds::PackGameId(aPlugin, 0x12E49)); };
    REQUIRE(AuditRules::PluginsNamed(AuditKinds::kPlayerHeld, {7, 0x800, 9, 0x801, 1, 1, 1}) == Plugins{9, 7});
    REQUIRE(AuditRules::PluginsNamed(AuditKinds::kNpcHeld, {7, 0x800, 1, 0, 0}) == Plugins{7});
    REQUIRE(AuditRules::PluginsNamed(AuditKinds::kNpcHeld, {cMadeHere, cMadeHere, 1, 0, 0}).empty());
    REQUIRE(AuditRules::PluginsNamed(AuditKinds::kPlayerWorn, {2, 0x1234, cPiece(3), cPiece(8)}) == Plugins{3, 8});
    REQUIRE(AuditRules::PluginsNamed(AuditKinds::kNpcPosture, {70}).empty());
}

TEST_CASE("a weapon that sits elsewhere in the copy's hand, is turned in it or of another size differs", "[audit]")
{
    // As the rig read an iron sword: 8 units from the hand, blade up; the turn is a quaternion.
    const std::vector<int64_t> cOwn{22, -33, 73, 707, 707, 0, 0, 1000};
    REQUIRE(Judge(AuditKinds::kPlayerGrip, cOwn, {23, -33, 72, 707, 707, 0, 0, 1000}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kPlayerGrip, cOwn, {22, -33, 173, 707, 707, 0, 0, 1000}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kPlayerGrip, cOwn, {22, -33, 73, 1000, 0, 0, 0, 1000}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kPlayerGrip, cOwn, {22, -33, 73, 707, 707, 0, 0, 850}) == Verdict::kDiffers);
    // The same turn told the other way round, and turns that say nothing.
    REQUIRE(Judge(AuditKinds::kPlayerGrip, cOwn, {22, -33, 73, -707, -707, 0, 0, 1000}) == Verdict::kAgrees);
    REQUIRE(!AuditRules::JudgeCopyState(AuditKinds::kPlayerGrip, cOwn, {22, -33, 73, 0, 0, 0, 0, 1000}));
    REQUIRE(AuditRules::GripDegreesBetween(cOwn, {22, -33, 73, 1000, 0, 0, 0, 1000}) == 90);
}

TEST_CASE("an NPC of another race, or drawn a tenth bigger, differs; a rounding in its size does not", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kNpcLook, {1, 0x13746, 1000}, {1, 0x13746, 1005}) == Verdict::kAgrees);
    REQUIRE(Judge(AuditKinds::kNpcLook, {1, 0x13746, 1000}, {1, 0x13746, 1100}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcLook, {1, 0x13746, 1000}, {1, 0x13745, 1000}) == Verdict::kDiffers);
}

TEST_CASE("a quest's objectives are compared once both games tell them", "[audit]")
{
    const std::vector<int64_t> cLeader{2, 0x1234};
    const std::vector<int64_t> cSame{2, 0x1234};
    const std::vector<int64_t> cOther{1, 0x99};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kQuestObjectives, &cLeader, &cSame) == Verdict::kAgrees);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kQuestObjectives, &cLeader, &cOther) == Verdict::kDiffers);
    REQUIRE(!AuditRules::JudgeAgainstLeader(AuditKinds::kQuestObjectives, &cLeader, nullptr));
}
