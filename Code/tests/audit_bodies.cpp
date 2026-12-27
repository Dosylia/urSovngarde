// The sync audit's bodies: a body's joints at an exact mark from the two frames around it (client/Audit/BodyMark.h), and how far apart two games drew one joint (server/AuditRules.h).

#include <catch2/catch.hpp>

#include <Audit/BodyMark.h>
#include <AuditKinds.h>
#include <AuditLedger.h>
#include <AuditRules.h>

namespace
{
/**
 * Make a frame whose every joint is at one height.
 *
 * @param aTick The moment it shows.
 * @param aHeight The height.
 * @return The frame.
 */
BodyMark::Frame FrameAt(const double aTick, const float aHeight)
{
    BodyMark::Frame frame{aTick, {}, {}};
    frame.Joints.fill(glm::vec3{0.f, 0.f, aHeight});
    return frame;
}
} // namespace

TEST_CASE("a body's joints at a mark lie between the two frames around it, by how close each is", "[audit]")
{
    const auto cAtMark = BodyMark::AtMark(FrameAt(3990.0, 10.f), FrameAt(4030.0, 14.f));
    REQUIRE(cAtMark.has_value());
    REQUIRE(cAtMark->Tick == 4000.0);
    REQUIRE(cAtMark->Joints[0].z == Approx(11.f));
    REQUIRE(cAtMark->Joints[5].z == Approx(11.f));
}

TEST_CASE("a mark is read once: by the frame that reaches it, not by the next one", "[audit]")
{
    REQUIRE(BodyMark::AtMark(FrameAt(3990.0, 0.f), FrameAt(4000.0, 0.f)).has_value());
    REQUIRE_FALSE(BodyMark::AtMark(FrameAt(4000.0, 0.f), FrameAt(4010.0, 0.f)).has_value());
}

TEST_CASE("no body at a mark from frames on one side of it, too far apart, going back, or around a teleport", "[audit]")
{
    REQUIRE_FALSE(BodyMark::AtMark(FrameAt(3960.0, 0.f), FrameAt(3980.0, 0.f)).has_value());
    REQUIRE_FALSE(BodyMark::AtMark(FrameAt(3900.0, 0.f), FrameAt(4050.0, 0.f)).has_value());
    REQUIRE_FALSE(BodyMark::AtMark(FrameAt(4010.0, 0.f), FrameAt(3990.0, 0.f)).has_value());
    REQUIRE_FALSE(BodyMark::AtMark(FrameAt(3990.0, 0.f), FrameAt(4010.0, 500.f)).has_value());
}

TEST_CASE("only frames next to a mark are read, and none before the server's clock runs", "[audit]")
{
    REQUIRE(BodyMark::IsNearMark(4000.0));
    REQUIRE(BodyMark::IsNearMark(3920.0));
    REQUIRE(BodyMark::IsNearMark(4080.0));
    REQUIRE_FALSE(BodyMark::IsNearMark(5000.0));
    REQUIRE_FALSE(BodyMark::IsNearMark(0.0));
    REQUIRE_FALSE(BodyMark::IsNearMark(-1.0));
}

TEST_CASE("a body point's detail keeps its joint, and differs between marks and joints", "[audit]")
{
    REQUIRE(AuditKinds::JointOfBodyPoint(AuditKinds::BodyPointKey(123456, 5)) == 5);
    REQUIRE(AuditKinds::BodyPointKey(1, 0) != AuditKinds::BodyPointKey(2, 0));
    REQUIRE(AuditKinds::BodyPointKey(1, 0) != AuditKinds::BodyPointKey(1, 1));
    REQUIRE(AuditKinds::IsBodyPoint(AuditKinds::kBodyNeck));
    REQUIRE(AuditKinds::IsBodyPoint(AuditKinds::kBodyFeet));
    REQUIRE_FALSE(AuditKinds::IsBodyPoint(AuditKinds::kGroundItems));
}

TEST_CASE("the distance between two games' joints, and none without a whole point", "[audit]")
{
    REQUIRE(AuditRules::UnitsBetween({0, 0, 0}, {3, 4, 0}) == int64_t{5});
    REQUIRE_FALSE(AuditRules::UnitsBetween({0, 0}, {3, 4, 0}).has_value());
    REQUIRE(AuditRules::BodyAgreeUnits(AuditKinds::kBodyFeet) > AuditRules::BodyAgreeUnits(AuditKinds::kBodyHands));
}

TEST_CASE("how a joint moves at a mark is what it covers between the two frames around it", "[audit]")
{
    const auto cAtMark = BodyMark::AtMark(FrameAt(3990.0, 10.f), FrameAt(4010.0, 14.f));
    REQUIRE(cAtMark.has_value());
    REQUIRE(cAtMark->Velocities[0].z == Approx(200.f));
    REQUIRE(cAtMark->Velocities[0].x == Approx(0.f));
}

TEST_CASE("a hand on the move is excused a frame along its way; beside it, held still, or far off, it is not", "[audit]")
{
    using AuditLedger::Verdict;
    const auto cJudge = [](const std::vector<int64_t>& acMoves, const std::vector<int64_t>& acCopy)
    {
        std::vector<int64_t> owner{100, 200, 300, 0, 0};
        owner.insert(owner.end(), acMoves.begin(), acMoves.end());
        return *AuditRules::JudgeBodyPoint(AuditKinds::kBodyHands, owner, acCopy);
    };
    // 12 units off, more than a still hand may be, and what one at 400 units a second covers in a frame.
    const std::vector<int64_t> cAhead{112, 200, 300, 0, 0};
    const std::vector<int64_t> cBehind{88, 200, 300, 0, 0};
    const std::vector<int64_t> cBeside{100, 212, 300, 0, 0};
    REQUIRE(cJudge({0, 0, 0}, cAhead).Result == Verdict::kDiffers);
    REQUIRE(cJudge({}, cAhead).Result == Verdict::kDiffers);
    REQUIRE(cJudge({400, 0, 0}, cAhead).Result == Verdict::kAgrees);
    REQUIRE(cJudge({400, 0, 0}, cBehind).Result == Verdict::kAgrees);
    // The distance told stays the whole one.
    REQUIRE(cJudge({400, 0, 0}, cAhead).Units == 12);
    // A hand always held 12 units aside is wrong however fast its player runs.
    REQUIRE(cJudge({400, 0, 0}, cBeside).Result == Verdict::kDiffers);
    REQUIRE(cJudge({400, 0, 0}, {140, 200, 300, 0, 0}).Result == Verdict::kDiffers);
    // A broken report's speed excuses no more than the fastest hand's.
    REQUIRE(cJudge({INT64_MAX, 0, 0}, {170, 200, 300, 0, 0}).Result == Verdict::kDiffers);
    REQUIRE(cJudge({INT64_MIN, INT64_MIN, INT64_MAX}, cAhead).Units == 12);
}

TEST_CASE("without trackers a copy's feet walk on purpose, and its hips and neck are compared sideways only", "[audit]")
{
    const std::vector<int64_t> cOwner{100, 200, 300, 0};
    const std::vector<int64_t> cLower{100, 200, 250, 0};
    const std::vector<int64_t> cAside{140, 200, 300, 0};
    using AuditLedger::Verdict;
    REQUIRE(AuditRules::JudgeBodyPoint(AuditKinds::kBodyFeet, cOwner, cAside)->Result == Verdict::kOnPurpose);
    for (const uint16_t cKind : {AuditKinds::kBodyHips, AuditKinds::kBodyNeck})
    {
        REQUIRE(AuditRules::JudgeBodyPoint(cKind, cOwner, cLower)->Result == Verdict::kAgrees);
        REQUIRE(AuditRules::JudgeBodyPoint(cKind, cOwner, cAside)->Result == Verdict::kDiffers);
        REQUIRE(AuditRules::JudgeBodyPoint(cKind, cOwner, cAside)->Units == 40);
    }
    // Standing while the owner crouches is on purpose; a taller body is not.
    REQUIRE(AuditRules::JudgeBodyPoint(AuditKinds::kBodyNeck, {100, 200, 300, 0, 50}, {100, 200, 330, 0, 50})->Result == Verdict::kAgrees);
    REQUIRE(AuditRules::JudgeBodyPoint(AuditKinds::kBodyNeck, {100, 200, 300, 0, 50}, {100, 200, 330, 0, 65})->Units == 15);
    REQUIRE(AuditRules::JudgeBodyPoint(AuditKinds::kBodyNeck, {100, 200, 300, 0, 50}, {100, 200, 330, 0, 65})->Result == Verdict::kDiffers);
    // The hands are put where the owner's are, whatever the legs do.
    REQUIRE(AuditRules::JudgeBodyPoint(AuditKinds::kBodyHands, cOwner, cLower)->Result == Verdict::kDiffers);
}

TEST_CASE("with trackers the whole body is compared, height and feet too", "[audit]")
{
    const std::vector<int64_t> cOwner{100, 200, 300, 0};
    const std::vector<int64_t> cLowerDriven{100, 200, 250, 1};
    for (const uint16_t cKind : {AuditKinds::kBodyNeck, AuditKinds::kBodyHands, AuditKinds::kBodyHips, AuditKinds::kBodyFeet})
        REQUIRE(AuditRules::JudgeBodyPoint(cKind, cOwner, cLowerDriven)->Result == AuditLedger::Verdict::kDiffers);
    REQUIRE_FALSE(AuditRules::JudgeBodyPoint(AuditKinds::kBodyNeck, {1, 2}, cLowerDriven).has_value());
}

TEST_CASE("a distance is counted beside a comparison without counting it twice", "[audit]")
{
    AuditLedger::Book book;
    book.Note(AuditKinds::kBodyHands, 1, 2, AuditLedger::Verdict::kAgrees, 1000);
    book.NoteApart(AuditKinds::kBodyHands, 4);
    const AuditLedger::Totals& cTotals = book.Minute(AuditKinds::kBodyHands);
    REQUIRE(cTotals.Compared == 1);
    REQUIRE(cTotals.Measured == 1);
    REQUIRE(cTotals.ApartMostCm == 4);
}
