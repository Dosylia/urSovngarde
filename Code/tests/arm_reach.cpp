// Where a copy's arm goes to put its hand where the owner's is (client/Copies/ArmReach.h), on arms made up by the thousand.

#include <catch2/catch.hpp>

#include <Copies/ArmReach.h>

#include <limits>
#include <random>

namespace
{
//! The rig's and the players' arms are within this, in units.
constexpr float kShortestBone = 15.f;
constexpr float kLongestBone = 45.f;

/**
 * A direction picked evenly over the sphere.
 *
 * @param aRandom The random numbers, seeded by the test.
 * @return A vector of length 1.
 */
glm::vec3 AnyDirection(std::mt19937& aRandom)
{
    std::normal_distribution<float> spread(0.f, 1.f);
    glm::vec3 direction(0.f);
    while (glm::length(direction) < 0.1f)
        direction = {spread(aRandom), spread(aRandom), spread(aRandom)};
    return glm::normalize(direction);
}
} // namespace

TEST_CASE("A bent arm keeps its bones, lands on what it can reach and keeps its elbow on its side", "[arm-reach]")
{
    std::mt19937 random(1);
    std::uniform_real_distribution<float> bone(kShortestBone, kLongestBone);
    std::uniform_real_distribution<float> share(0.05f, 1.6f);
    const glm::vec3 cDown(0.f, 0.f, -1.f);

    for (int arm = 0; arm < 20000; ++arm)
    {
        CAPTURE(arm);
        const float cUpper = bone(random), cFore = bone(random);
        const glm::vec3 cShoulder = AnyDirection(random) * 100.f;
        const glm::vec3 cElbow = cShoulder + AnyDirection(random) * cUpper;
        const glm::vec3 cWrist = cElbow + AnyDirection(random) * cFore;
        const float cAsked = share(random) * (cUpper + cFore);
        const glm::vec3 cTarget = cShoulder + AnyDirection(random) * cAsked;

        const auto cBend = ArmReach::Solve(cShoulder, cElbow, cWrist, cTarget, cDown);
        if (cAsked < 1.f)
            continue;
        REQUIRE(cBend);
        REQUIRE(glm::distance(cShoulder, cBend->Elbow) == Approx(cUpper).margin(0.01));
        REQUIRE(glm::distance(cBend->Elbow, cBend->Wrist) == Approx(cFore).margin(0.05));
        if (cAsked >= std::fabs(cUpper - cFore) + 0.5f && cAsked <= cUpper + cFore - 0.5f)
            REQUIRE(glm::distance(cBend->Wrist, cTarget) == Approx(0.f).margin(0.01));
        // The elbow stays on the side of the shoulder-to-target line it was on: it does not flip through the arm.
        const glm::vec3 cAlong = glm::normalize(cTarget - cShoulder);
        const auto offLine = [&](const glm::vec3& acPoint) { return (acPoint - cShoulder) - cAlong * glm::dot(acPoint - cShoulder, cAlong); };
        const glm::vec3 cBefore = offLine(cElbow), cAfter = offLine(cBend->Elbow);
        const glm::vec3 cPlane = glm::cross(cElbow - cShoulder, cWrist - cShoulder);
        if (glm::length(cAfter) > 1.f && glm::length(cPlane) > 10.f)
        {
            const glm::vec3 cAcross = glm::cross(glm::normalize(cPlane), cAlong);
            if (std::fabs(glm::dot(cBefore, cAcross)) > 1.f)
                REQUIRE(glm::dot(cBefore, cAcross) * glm::dot(cAfter, cAcross) >= 0.f);
        }
    }
}

TEST_CASE("A straight arm bends downwards, and a bad read bends nothing", "[arm-reach]")
{
    const glm::vec3 cShoulder(0.f), cElbow(0.f, 30.f, 0.f), cWrist(0.f, 60.f, 0.f), cDown(0.f, 0.f, -1.f);
    const auto cBend = ArmReach::Solve(cShoulder, cElbow, cWrist, glm::vec3(0.f, 40.f, 0.f), cDown);
    REQUIRE(cBend);
    REQUIRE(cBend->Elbow.z < -10.f);

    const float cNotANumber = std::numeric_limits<float>::quiet_NaN();
    REQUIRE_FALSE(ArmReach::Solve(cShoulder, cElbow, cWrist, glm::vec3(cNotANumber), cDown));
    REQUIRE_FALSE(ArmReach::Solve(cShoulder, glm::vec3(cNotANumber), cWrist, glm::vec3(0.f, 40.f, 0.f), cDown));
    // A target millions of units off, and an arm with no upper bone.
    REQUIRE_FALSE(ArmReach::Solve(cShoulder, cElbow, cWrist, glm::vec3(5'000'000.f, 0.f, 0.f), cDown));
    REQUIRE_FALSE(ArmReach::Solve(cShoulder, cShoulder, cWrist, glm::vec3(0.f, 40.f, 0.f), cDown));
}
