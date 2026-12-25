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

TEST_CASE("a sword in the hand in one game and in the sheath in the other differs", "[audit]")
{
    REQUIRE(Judge(AuditKinds::kNpcHeld, {0, 0x12EB7, 1, 0, 0}, {0, 0x12EB7, 0, 1, 0}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcHeld, {0, 0x12EB7, 1, 0, 0}, {0, 0x13980, 1, 0, 0}) == Verdict::kDiffers);
    REQUIRE(Judge(AuditKinds::kNpcHeld, {0, 0x12EB7, 1, 0, 1}, {0, 0x12EB7, 1, 0, 1}) == Verdict::kAgrees);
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
