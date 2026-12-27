// What another player's drawn copy must keep (client/Copies/CopyRules.h).
// The broken values are sizes a player sees as wrong: copies 16 times and 0.09 times their size, spells 30 to 67 units off the hands, a hand millions of units away.

#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Stl.hpp>

#include <catch2/catch.hpp>

#include <Copies/CopyRules.h>

#include <limits>

using namespace std::chrono_literals;
using CopyRules::Change;
using CopyRules::Rule;

namespace
{
CopyRules::Segments Lengths(const float aEach)
{
    CopyRules::Segments lengths{};
    lengths.fill(aEach);
    return lengths;
}

bool IsBroken(const Rule aRule, const CopyRules::Measures& acMeasures, const CopyRules::Segments& acRest)
{
    const auto cValue = CopyRules::ValueOf(aRule, acMeasures, acRest);
    return cValue && !(*cValue <= CopyRules::LimitOf(aRule));
}
} // namespace

TEST_CASE("A healthy copy breaks no rule and a broken one breaks the rule it shows", "[copy-rules]")
{
    const CopyRules::Segments cRest = Lengths(20.f);
    CopyRules::Measures healthy;
    healthy.Farthest = 130.f;
    healthy.Lengths = cRest;
    healthy.SizeRatio = 1.02f;
    healthy.HandError = 3.f;
    healthy.SpellFromHand = 9.f;
    healthy.WeaponFromHand = 30.f;
    healthy.Missing = false;
    healthy.NotDrawn = false;

    for (size_t i = 0; i < CopyRules::kRuleCount; ++i)
        REQUIRE_FALSE(IsBroken(static_cast<Rule>(i), healthy, cRest));

    SECTION("a copy far bigger or smaller than its owner")
    {
        CopyRules::Measures measures = healthy;
        measures.SizeRatio = 16.f;
        REQUIRE(IsBroken(Rule::Size, measures, cRest));
        measures.SizeRatio = 0.09f;
        REQUIRE(IsBroken(Rule::Size, measures, cRest));
    }
    SECTION("a spell off its hand, a hand off its owner's")
    {
        CopyRules::Measures measures = healthy;
        measures.SpellFromHand = 31.f;
        measures.HandError = 60.f;
        REQUIRE(IsBroken(Rule::SpellInHand, measures, cRest));
        REQUIRE(IsBroken(Rule::Hands, measures, cRest));
    }
    SECTION("a bone at no number or far away")
    {
        CopyRules::Measures measures = healthy;
        measures.Farthest = std::numeric_limits<float>::infinity();
        REQUIRE(IsBroken(Rule::Intact, measures, cRest));
        measures.Farthest = std::numeric_limits<float>::quiet_NaN();
        REQUIRE(IsBroken(Rule::Intact, measures, cRest));
    }
    SECTION("a sword its owner holds that is not in the copy's hand")
    {
        CopyRules::Measures measures = healthy;
        measures.Missing = true;
        REQUIRE(IsBroken(Rule::WeaponMissing, measures, cRest));
    }
    SECTION("a sword its owner holds that the copy's game does not have drawn")
    {
        CopyRules::Measures measures = healthy;
        measures.NotDrawn = true;
        REQUIRE(IsBroken(Rule::WeaponState, measures, cRest));
    }
    SECTION("what was not measured is not judged")
    {
        const CopyRules::Measures cNothing;
        REQUIRE_FALSE(CopyRules::ValueOf(Rule::Size, cNothing, cRest));
        REQUIRE_FALSE(CopyRules::ValueOf(Rule::Hands, cNothing, cRest));
        REQUIRE_FALSE(CopyRules::ValueOf(Rule::WeaponMissing, cNothing, cRest));
        REQUIRE_FALSE(CopyRules::ValueOf(Rule::WeaponState, cNothing, cRest));
    }
}

TEST_CASE("A hand is judged where its owner has it, or on the hips of a copy that does not crouch with its owner", "[copy-rules]")
{
    const glm::vec3 cOwnerHand(10.f, 20.f, 70.f);
    REQUIRE(CopyRules::HandErrorOf(cOwnerHand, cOwnerHand, 0.f) == 0.f);
    // The owner crouches 40 units and the copy stands: its hand 40 higher is right.
    REQUIRE(CopyRules::HandErrorOf(cOwnerHand + glm::vec3(0.f, 0.f, 40.f), cOwnerHand, 40.f) == Approx(0.f));
    // A hand that reached the owner's own place is right too.
    REQUIRE(CopyRules::HandErrorOf(cOwnerHand, cOwnerHand, 40.f) == Approx(0.f));
    REQUIRE(CopyRules::HandErrorOf(cOwnerHand + glm::vec3(60.f, 0.f, 0.f), cOwnerHand, 40.f) == Approx(60.f));
    REQUIRE(CopyRules::HandErrorOf(glm::vec3(std::numeric_limits<float>::quiet_NaN()), cOwnerHand, 0.f) == std::numeric_limits<float>::infinity());
}

TEST_CASE("An arm closes the gap to its owner's hand, up to a most sideways and in height", "[copy-rules]")
{
    REQUIRE(CopyRules::HandCorrection(glm::vec3(0.f)) == glm::vec3(0.f));
    REQUIRE(CopyRules::HandCorrection(glm::vec3(9.f, 9.f, -20.f)) == glm::vec3(9.f, 9.f, -20.f));
    REQUIRE(CopyRules::HandCorrection(glm::vec3(0.f, 0.f, 70.f)) == glm::vec3(0.f, 0.f, 30.f));
    REQUIRE(CopyRules::HandCorrection(glm::vec3(0.f, 0.f, -70.f)) == glm::vec3(0.f, 0.f, -30.f));
    // Across the body only the most is taken up, the height still in full.
    REQUIRE(CopyRules::HandCorrection(glm::vec3(60.f, 0.f, -10.f)) == glm::vec3(15.f, 0.f, -10.f));
    REQUIRE(CopyRules::HandCorrection(glm::vec3(std::numeric_limits<float>::quiet_NaN())) == glm::vec3(0.f));
}

TEST_CASE("A hand pulled toward its owner's never jumps and never moves against it", "[copy-rules]")
{
    glm::vec3 last = CopyRules::HandCorrection(glm::vec3(0.f));
    for (float gap = 0.5f; gap <= 100.f; gap += 0.5f)
    {
        const glm::vec3 cNow = CopyRules::HandCorrection(glm::vec3(gap, 0.f, -gap));
        CHECK(cNow.x >= last.x - 0.001f);
        CHECK(cNow.z <= last.z);
        CHECK(glm::distance(cNow, last) <= 0.75f);
        last = cNow;
    }
}

TEST_CASE("A hand between its owner's place and the hips of a standing copy is right, a sunken one is not", "[copy-rules]")
{
    const glm::vec3 cOwnerHand(10.f, 20.f, 40.f);
    CHECK(CopyRules::HandErrorOf(cOwnerHand + glm::vec3(0.f, 0.f, 20.f), cOwnerHand, 50.f) == Approx(0.f));
    CHECK(CopyRules::HandErrorOf(cOwnerHand - glm::vec3(0.f, 0.f, 20.f), cOwnerHand, 50.f) == Approx(20.f));
    // The copy bent lower than its owner, its hands low with it: that is what the player sees wrong.
    CHECK(CopyRules::HandErrorOf(cOwnerHand - glm::vec3(0.f, 0.f, 20.f), cOwnerHand, -20.f) == Approx(20.f));
}

TEST_CASE("A rule broken every other frame is reported", "[copy-rules]")
{
    CopyRules::Watch watch;
    const auto cStart = std::chrono::steady_clock::time_point{} + 1h;
    bool reported = false;
    for (int frame = 0; frame < 120; ++frame)
        reported = reported || CopyRules::Note(watch, frame % 2 == 0, cStart + frame * 16ms, 500ms) == Change::Broke;
    CHECK(reported);
}

TEST_CASE("A rule broken three tenths of a second in every six is reported", "[copy-rules]")
{
    CopyRules::Watch watch;
    const auto cStart = std::chrono::steady_clock::time_point{} + 1h;
    bool reported = false;
    for (int frame = 0; frame < 200; ++frame)
        reported = reported || CopyRules::Note(watch, frame % 40 < 20, cStart + frame * 15ms, 500ms) == Change::Broke;
    CHECK(reported);
}

TEST_CASE("A weapon away from its hand and a limb stretched past the limit are broken", "[copy-rules]")
{
    const CopyRules::Segments cRest = Lengths(20.f);
    CopyRules::Measures measures;
    measures.WeaponFromHand = 46.f;
    CHECK(IsBroken(Rule::WeaponInHand, measures, cRest));
    measures.WeaponFromHand = 44.f;
    CHECK_FALSE(IsBroken(Rule::WeaponInHand, measures, cRest));

    measures.Lengths = cRest;
    measures.Lengths[5] = 25.f;
    CHECK_FALSE(IsBroken(Rule::Proportions, measures, cRest));
    measures.Lengths[5] = 27.f;
    CHECK(IsBroken(Rule::Proportions, measures, cRest));
}

TEST_CASE("A weapon model left behind by the node that holds it is broken", "[copy-rules]")
{
    const CopyRules::Segments cRest = Lengths(20.f);
    CopyRules::Measures measures;
    measures.WeaponLoose = 0.2f;
    CHECK_FALSE(IsBroken(Rule::WeaponLoose, measures, cRest));
    measures.WeaponLoose = 22.f;
    CHECK(IsBroken(Rule::WeaponLoose, measures, cRest));
}

TEST_CASE("A copy with no bone measured is not judged to be in proportion", "[copy-rules]")
{
    const CopyRules::Segments cRest = Lengths(20.f);
    CopyRules::Measures undrawable;
    undrawable.Farthest = std::numeric_limits<float>::infinity();
    CHECK_FALSE(CopyRules::ValueOf(Rule::Proportions, undrawable, cRest).has_value());
    CHECK(IsBroken(Rule::Intact, undrawable, cRest));
}

TEST_CASE("A bone is stretched by its length against what it was", "[copy-rules]")
{
    CopyRules::Segments rest = Lengths(20.f);
    CopyRules::Segments now = rest;
    REQUIRE(CopyRules::StretchOf(rest, now) == 1.f);

    now[5] = 40.f;
    REQUIRE(CopyRules::StretchOf(rest, now) == Approx(2.f));
    now[5] = 10.f;
    REQUIRE(CopyRules::StretchOf(rest, now) == Approx(2.f));

    // A short bone's few units of difference are not a stretch.
    rest[2] = 5.f;
    now = rest;
    now[2] = 8.5f;
    REQUIRE(CopyRules::StretchOf(rest, now) == 1.f);

    // A bone the skeleton lacks is left out.
    rest[9] = 0.f;
    now[9] = 50.f;
    REQUIRE(CopyRules::StretchOf(rest, now) == 1.f);
}

TEST_CASE("A rule is reported once it stays broken, and mended once it stays kept", "[copy-rules]")
{
    CopyRules::Watch watch;
    const auto cStart = std::chrono::steady_clock::time_point{} + 1h;
    const auto cHold = 2000ms;

    SECTION("one odd reading is not reported")
    {
        REQUIRE(CopyRules::Note(watch, true, cStart, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, false, cStart + 1s, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, true, cStart + 2500ms, cHold) == Change::None);
    }
    SECTION("broken past the hold, reported once, mended after a second of being kept")
    {
        REQUIRE(CopyRules::Note(watch, true, cStart, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, true, cStart + 1900ms, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, true, cStart + 2000ms, cHold) == Change::Broke);
        REQUIRE(CopyRules::Note(watch, true, cStart + 3000ms, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, false, cStart + 3100ms, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, true, cStart + 3200ms, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, false, cStart + 3300ms, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, false, cStart + 4300ms, cHold) == Change::Mended);
    }
    SECTION("time unmeasured, such as out of view, does not count toward breaking")
    {
        REQUIRE(CopyRules::Note(watch, true, cStart, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, true, cStart + 30s, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, true, cStart + 31s, cHold) == Change::None);
        REQUIRE(CopyRules::Note(watch, true, cStart + 32s, cHold) == Change::Broke);
    }
}
