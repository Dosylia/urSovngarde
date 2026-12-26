// The sync audit's world: doors, locks, containers and the civil war compared with the party leader's game only where both games show them (server/AuditRules.h), and activations matched.

#include <catch2/catch.hpp>

#include <AuditKinds.h>
#include <AuditLedger.h>
#include <AuditRules.h>

using AuditLedger::Verdict;

TEST_CASE("a door, lock or container only one game shows is not compared: the other player is elsewhere", "[audit]")
{
    const std::vector<int64_t> cOpen{1};
    for (const uint16_t cKind : {AuditKinds::kDoorOpen, AuditKinds::kObjectLock, AuditKinds::kContainerContents, AuditKinds::kHoldOwner, AuditKinds::kWarObjective,
                                AuditKinds::kSwitchedOff, AuditKinds::kGroundItems, AuditKinds::kPuzzlePiece})
    {
        REQUIRE(AuditRules::IsAgainstLeader(cKind));
        REQUIRE(AuditRules::IsComparedWhereBothShow(cKind));
        REQUIRE_FALSE(AuditRules::JudgeAgainstLeader(cKind, &cOpen, nullptr).has_value());
        REQUIRE_FALSE(AuditRules::JudgeAgainstLeader(cKind, nullptr, &cOpen).has_value());
    }
    REQUIRE_FALSE(AuditRules::IsComparedWhereBothShow(AuditKinds::kQuestStage));
}

TEST_CASE("a door open in one game and shut in the other differs; alike it agrees", "[audit]")
{
    const std::vector<int64_t> cOpen{1};
    const std::vector<int64_t> cShut{0};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kDoorOpen, &cOpen, &cOpen) == Verdict::kAgrees);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kDoorOpen, &cOpen, &cShut) == Verdict::kDiffers);
    const std::vector<int64_t> cLocked{1, 50};
    const std::vector<int64_t> cUnlocked{0, 50};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kObjectLock, &cLocked, &cUnlocked) == Verdict::kDiffers);
}

TEST_CASE("a puzzle's pillar turned another way than in the leader's game differs", "[audit]")
{
    const std::vector<int64_t> cFirst{1};
    const std::vector<int64_t> cThird{3};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kPuzzlePiece, &cFirst, &cThird) == Verdict::kDiffers);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kPuzzlePiece, &cThird, &cThird) == Verdict::kAgrees);
    // Only one game knows yet that the mod keeps it the same: it stands the same.
    const std::vector<int64_t> cShared{3, 1};
    const std::vector<int64_t> cNotShared{3, 0};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kPuzzlePiece, &cShared, &cNotShared) == Verdict::kAgrees);
}

TEST_CASE("a puzzle still being brought in line is no difference; one that stays different is", "[audit]")
{
    // Two pillars turned twice each and their gate take under 15 s, and a report comes every 2 s.
    AuditLedger::Book book;
    constexpr uint64_t cGate = 0x3B9F1;
    for (uint64_t report = 1; report <= 7; ++report)
        REQUIRE(book.Note(AuditKinds::kPuzzlePiece, cGate, 2, Verdict::kDiffers, report * 2000) == AuditLedger::Change::kNone);
    REQUIRE(book.Note(AuditKinds::kPuzzlePiece, cGate, 2, Verdict::kDiffers, 16000) == AuditLedger::Change::kOpened);
}

TEST_CASE("a war objective the member's game finished first is on purpose; one it lacks differs", "[audit]")
{
    REQUIRE(AuditRules::IsAheadInWar(3, 1));
    REQUIRE_FALSE(AuditRules::IsAheadInWar(1, 1));
    REQUIRE_FALSE(AuditRules::IsAheadInWar(1, 3));
    REQUIRE_FALSE(AuditRules::IsAheadInWar(4, 2));
    const std::vector<int64_t> cShown{1};
    const std::vector<int64_t> cShownAndDone{3};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kWarObjective, &cShown, &cShownAndDone) == Verdict::kOnPurpose);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kWarObjective, &cShownAndDone, &cShown) == Verdict::kDiffers);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kWarObjective, &cShown, &cShown) == Verdict::kAgrees);
    // A hold has one owner: any difference differs.
    const std::vector<int64_t> cImperial{1};
    const std::vector<int64_t> cStormcloak{2};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kHoldOwner, &cImperial, &cStormcloak) == Verdict::kDiffers);
}

TEST_CASE("an activation's word is its first number, and a refused one is a refusal", "[audit]")
{
    REQUIRE(AuditRules::OutcomeIndexOf(AuditKinds::kActivation) == size_t{0});
    REQUIRE(AuditRules::IsRefusal(AuditKinds::kActivation, 0));
    REQUIRE_FALSE(AuditRules::IsRefusal(AuditKinds::kActivation, 1));
    REQUIRE_FALSE(AuditRules::IsRefusal(AuditKinds::kActivation, 3));
}

TEST_CASE("a fingerprint changes with each number folded in, and in which order", "[audit]")
{
    // FNV-1a over the eight bytes of 1, low byte first, worked by hand.
    const uint64_t cOne = AuditKinds::FoldInto(AuditKinds::kFingerprintStart, 1);
    REQUIRE(cOne == 0x89CD31291D2AEFA4ull);
    REQUIRE(AuditKinds::FoldInto(cOne, 2) != AuditKinds::FoldInto(AuditKinds::FoldInto(AuditKinds::kFingerprintStart, 2), 1));
    REQUIRE(AuditKinds::FingerprintOfList({1, 2}) == AuditKinds::FoldInto(cOne, 2));
}
