// The sync audit's fight events: which actions it follows (client/Audit/CombatActions.h), what counts as a refusal (server/AuditRules.h), and each game's word kept through the matching (server/AuditEvents.h).

#include <catch2/catch.hpp>

#include <Audit/CombatActions.h>
#include <AuditEvents.h>
#include <AuditHits.h>
#include <AuditKinds.h>
#include <AuditRules.h>

TEST_CASE("attacks, blocks, bashes, recoils and staggers are followed; walking and idles are not", "[audit]")
{
    for (const char* cpName : {"attackStart", "AttackPowerStartForward", "blockStart", "bashStart", "recoilStart", "staggerStart"})
        REQUIRE(CombatActions::IsCombatAction(cpName));
    for (const char* cpName : std::initializer_list<const char*>{"moveStart", "turnStop", "IdleForceDefaultState", "", nullptr})
        REQUIRE_FALSE(CombatActions::IsCombatAction(cpName));
}

TEST_CASE("a name's fingerprint is the same whatever the case, and differs between names", "[audit]")
{
    REQUIRE(AuditKinds::FingerprintOf("attackStart") == AuditKinds::FingerprintOf("AttackStart"));
    REQUIRE(AuditKinds::FingerprintOf("attackStart") != AuditKinds::FingerprintOf("blockStart"));
    REQUIRE(AuditKinds::FingerprintOf(nullptr) == 0);
}

TEST_CASE("a copy refusing an attack, or a projectile not launched, is a refusal; a dead copy not playing it is not", "[audit]")
{
    REQUIRE(AuditRules::IsRefusal(AuditKinds::kAction, 0));
    REQUIRE_FALSE(AuditRules::IsRefusal(AuditKinds::kAction, 1));
    REQUIRE_FALSE(AuditRules::IsRefusal(AuditKinds::kAction, 2));
    REQUIRE(AuditRules::IsRefusal(AuditKinds::kProjectile, 0));
    // One another game cannot show, as its projectile exists in the shooter's game only, is told like a refusal; one simply not shown is not.
    REQUIRE(AuditRules::IsRefusal(AuditKinds::kProjectile, AuditKinds::kEventNoSuchFormHere));
    REQUIRE_FALSE(AuditRules::IsRefusal(AuditKinds::kProjectile, AuditKinds::kEventNotShownHere));
    REQUIRE_FALSE(AuditRules::IsRefusal(AuditKinds::kHit, 0));
    REQUIRE(AuditRules::OutcomeIndexOf(AuditKinds::kAction) == size_t{1});
    REQUIRE_FALSE(AuditRules::OutcomeIndexOf(AuditKinds::kDeath).has_value());
}

TEST_CASE("each game's word on an event comes out of the matching beside the game that said it", "[audit]")
{
    AuditEvents::Matcher matcher;
    const AuditEvents::Key cAttack{AuditKinds::kAction, 0x1D, 650000};
    matcher.Add(cAttack, 1, 650000, {1, 2}, 1);
    matcher.Add(cAttack, 2, 650240, {1, 2}, 0);
    const auto cDue = matcher.TakeDue(700000);
    REQUIRE(cDue.size() == 1);
    REQUIRE(cDue[0].SeenBy == std::vector<uint32_t>{1, 2});
    REQUIRE(cDue[0].Outcomes == std::vector<int64_t>{1, 0});
    REQUIRE(cDue[0].GapMs == 240);
}

TEST_CASE("a death is given ten seconds to happen in every game", "[audit]")
{
    REQUIRE(AuditEvents::WindowOf(AuditKinds::kDeath) == 10000);
    AuditEvents::Matcher matcher;
    const AuditEvents::Key cDeath{AuditKinds::kDeath, 0x1D, 0};
    matcher.Add(cDeath, 1, 100000, {1, 2});
    matcher.Add(cDeath, 2, 107000, {1, 2});
    REQUIRE(matcher.TakeDue(109000).empty());
    const auto cDue = matcher.TakeDue(110001);
    REQUIRE(cDue.size() == 1);
    REQUIRE(cDue[0].MissedBy.empty());
    REQUIRE(cDue[0].GapMs == 7000);
}

TEST_CASE("a hit another game saw counts as decided when the deciding game saw the pair close in time", "[audit]")
{
    AuditHits::Witness witness;
    // The NPC's owner's game (1) sees its blow on player 2; player 2's game (2) decides it.
    witness.Add(0x2A, 0x1D, 1, 10000, 2);
    witness.Add(0x2A, 0x1D, 2, 10400, 2);
    // Later the owner's game sees another blow, and player 2's game never does.
    witness.Add(0x2A, 0x1D, 1, 20000, 2);
    REQUIRE(witness.TakeDue(14000).empty());
    const auto cFirst = witness.TakeDue(15000);
    REQUIRE(cFirst.size() == 1);
    REQUIRE(cFirst[0].Decided);
    const auto cSecond = witness.TakeDue(25000);
    REQUIRE(cSecond.size() == 1);
    REQUIRE_FALSE(cSecond[0].Decided);
    REQUIRE(cSecond[0].SeenBy == 1);
    REQUIRE(cSecond[0].DecidedBy == 2);
}

TEST_CASE("the hits of a game that left, and those it was to decide, are forgotten", "[audit]")
{
    AuditHits::Witness witness;
    witness.Add(0x2A, 0x1D, 1, 10000, 2);
    witness.Add(0x2A, 0x1D, 2, 10000, 1);
    witness.Add(0x2A, 0x1D, 1, 10000, 3);
    witness.ForgetGame(2);
    const auto cDue = witness.TakeDue(20000);
    REQUIRE(cDue.size() == 1);
    REQUIRE(cDue[0].DecidedBy == 3);
}

TEST_CASE("hits between players, and the deciding game's own sightings, are not judged", "[audit]")
{
    AuditHits::Witness witness;
    witness.Add(0x2A, 0x2B, 1, 10000, 0);
    witness.Add(0x2A, 0x1D, 2, 10000, 2);
    REQUIRE(witness.TakeDue(30000).empty());
}

TEST_CASE("a hit is not called missed when the sighting that would settle it may have been dropped", "[audit]")
{
    AuditHits::Witness witness;
    REQUIRE(witness.Add(0x1D, 0x2A, 1, 100000, 2));
    while (witness.Add(0x1E, 0x2A, 1, 100000, 0))
        ;
    // The deciding game's own word finds no room.
    REQUIRE_FALSE(witness.Add(0x1D, 0x2A, 2, 100100, 2));
    REQUIRE(witness.TakeDue(100000 + AuditHits::kJudgeAfterMs).empty());

    // A hit seen well after the list was full is judged as ever.
    const uint64_t cLater = 100100 + 10 * AuditHits::kSameHitMs;
    witness.TakeDue(cLater);
    REQUIRE(witness.Add(0x1D, 0x2A, 1, cLater, 2));
    const auto cDue = witness.TakeDue(cLater + AuditHits::kJudgeAfterMs);
    REQUIRE(cDue.size() == 1);
}
