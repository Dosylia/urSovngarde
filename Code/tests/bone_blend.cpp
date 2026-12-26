// The bones drawn between two received poses (client/Copies/BoneBlend.h).

#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Stl.hpp>

#include <catch2/catch.hpp>

#include <Copies/BoneBlend.h>

#include <glm/gtc/constants.hpp>

namespace
{
/**
 * Build a pose whose bones are all turned by the same angle about z.
 *
 * @param aDegrees The angle.
 * @param aHasLegs Whether the pose carries the legs.
 * @return The pose.
 */
VRPose TurnedPose(const float aDegrees, const bool aHasLegs)
{
    VRPose pose{};
    pose.HasData = true;
    pose.HasLegs = aHasLegs;
    for (auto& bone : pose.Bones)
        bone = glm::angleAxis(glm::radians(aDegrees), glm::vec3{0.f, 0.f, 1.f});
    return pose;
}

/**
 * Read how far a bone is turned about z.
 *
 * @param acPose The pose.
 * @param aBone The bone.
 * @return The angle in degrees.
 */
float DegreesOf(const VRPose& acPose, const size_t aBone)
{
    return glm::degrees(glm::angle(static_cast<glm::quat>(acPose.Bones[aBone])));
}
} // namespace

TEST_CASE("Bones are drawn between the two poses around the moment", "[bone-blend]")
{
    const VRPose cBefore = TurnedPose(10.f, true);
    const VRPose cAfter = TurnedPose(50.f, true);

    SECTION("half way is half the turn, for the legs too")
    {
        VRPose out{};
        BlendBones(cBefore, cAfter, 0.5f, out);
        REQUIRE(out.HasLegs);
        REQUIRE(DegreesOf(out, VRPose::kLeftHand) == Approx(30.f).margin(0.1f));
        REQUIRE(DegreesOf(out, VRPose::kRightFoot) == Approx(30.f).margin(0.1f));
    }
    SECTION("at either end it is that pose")
    {
        VRPose out{};
        BlendBones(cBefore, cAfter, 0.f, out);
        REQUIRE(DegreesOf(out, VRPose::kHead) == Approx(10.f).margin(0.1f));
        BlendBones(cBefore, cAfter, 1.f, out);
        REQUIRE(DegreesOf(out, VRPose::kHead) == Approx(50.f).margin(0.1f));
    }
    SECTION("legs that only one of them carries are left out")
    {
        VRPose out{};
        BlendBones(cBefore, TurnedPose(50.f, false), 0.5f, out);
        REQUIRE_FALSE(out.HasLegs);
        REQUIRE(DegreesOf(out, VRPose::kRightHand) == Approx(30.f).margin(0.1f));
    }
    SECTION("nothing but the bones is touched")
    {
        VRPose out{};
        out.HasWeapons = true;
        BlendBones(cBefore, cAfter, 0.5f, out);
        REQUIRE(out.HasWeapons);
        REQUIRE_FALSE(out.HasData);
    }
}
