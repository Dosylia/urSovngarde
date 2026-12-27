// How the sync audit judges a party member's quests against its leader's (server/AuditRules.h JudgeAgainstLeader).

#include <catch2/catch.hpp>

#include <AuditKinds.h>
#include <AuditRules.h>

using AuditLedger::Verdict;

TEST_CASE("a quest at the same stage agrees; another stage, or completed in one game only, differs", "[audit]")
{
    const std::vector<int64_t> cAtTen{10, 0, 0};
    const std::vector<int64_t> cAtTwenty{20, 0, 0};
    const std::vector<int64_t> cDone{10, 1, 0};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kQuestStage, &cAtTen, &cAtTen) == Verdict::kAgrees);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kQuestStage, &cAtTen, &cAtTwenty) == Verdict::kDiffers);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kQuestStage, &cAtTen, &cDone) == Verdict::kDiffers);
}

TEST_CASE("a quest in one game only is on purpose: quests from before the party never travel", "[audit]")
{
    const std::vector<int64_t> cAtTen{10, 0, 0};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kQuestStage, &cAtTen, nullptr) == Verdict::kOnPurpose);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kQuestStage, nullptr, &cAtTen) == Verdict::kOnPurpose);
}

TEST_CASE("a scene playing in one game only, or in another phase, differs", "[audit]")
{
    const std::vector<int64_t> cPhaseTwo{2};
    const std::vector<int64_t> cPhaseThree{3};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kScene, &cPhaseTwo, nullptr) == Verdict::kDiffers);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kScene, nullptr, &cPhaseTwo) == Verdict::kDiffers);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kScene, &cPhaseTwo, &cPhaseThree) == Verdict::kDiffers);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kScene, &cPhaseTwo, &cPhaseTwo) == Verdict::kAgrees);
}

TEST_CASE("a quest item one player holds and the other holds as many of, marked or not, agrees; none differs", "[audit]")
{
    const std::vector<int64_t> cOne{1};
    const std::vector<int64_t> cNone{0};
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kQuestItem, &cOne, &cOne) == Verdict::kAgrees);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kQuestItem, &cOne, &cNone) == Verdict::kDiffers);
    REQUIRE(AuditRules::JudgeAgainstLeader(AuditKinds::kQuestItem, nullptr, &cOne) == Verdict::kDiffers);
}

TEST_CASE("neither game having it, or a kind not judged against the leader, gives no verdict", "[audit]")
{
    const std::vector<int64_t> cOne{1};
    REQUIRE_FALSE(AuditRules::JudgeAgainstLeader(AuditKinds::kScene, nullptr, nullptr).has_value());
    REQUIRE_FALSE(AuditRules::JudgeAgainstLeader(AuditKinds::kNpcLegs, &cOne, &cOne).has_value());
}
