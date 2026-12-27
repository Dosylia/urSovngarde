// A kept transform carried along with its root (client/Games/Skyrim/VR/Rebase.h): the pose of a copy written again after
// the game moved its body keeps its place on the body, not its old place in the world.

#include <catch2/catch.hpp>

#include <Games/Skyrim/VR/Rebase.h>

#include <glm/gtc/matrix_transform.hpp>

namespace
{
/**
 * A rotation about the vertical axis, as a body turns.
 *
 * @param aDegrees How far it turns.
 * @return The rotation.
 */
glm::mat3 Turn(const float aDegrees)
{
    return glm::mat3(glm::rotate(glm::mat4(1.f), glm::radians(aDegrees), glm::vec3(0.f, 0.f, 1.f)));
}
} // namespace

TEST_CASE("A hand kept above a root that walks on stays above it", "[rebase]")
{
    Rebase::Transform root;
    root.Translate = {100.f, 0.f, 0.f};
    Rebase::Transform hand;
    hand.Translate = {120.f, 0.f, 90.f};

    Rebase::Transform walked = root;
    walked.Translate = {170.f, 0.f, 5.f};
    const Rebase::Transform cMoved = Rebase::Onto(hand, root, walked);

    CHECK(cMoved.Translate.x == Approx(190.f));
    CHECK(cMoved.Translate.y == Approx(0.f).margin(0.001));
    CHECK(cMoved.Translate.z == Approx(95.f));
}

TEST_CASE("A root that did not move leaves a kept transform as it was", "[rebase]")
{
    Rebase::Transform root;
    root.Rotate = Turn(30.f);
    root.Translate = {5.f, 6.f, 7.f};
    root.Scale = 1.08f;
    Rebase::Transform bone;
    bone.Rotate = Turn(75.f);
    bone.Translate = {40.f, -3.f, 60.f};
    bone.Scale = 0.9f;

    const Rebase::Transform cSame = Rebase::Onto(bone, root, root);
    CHECK(cSame.Translate.x == Approx(40.f));
    CHECK(cSame.Translate.y == Approx(-3.f));
    CHECK(cSame.Translate.z == Approx(60.f));
    CHECK(cSame.Scale == Approx(0.9f));
    CHECK(cSame.Rotate[0][0] == Approx(bone.Rotate[0][0]));
}

TEST_CASE("A root that turns carries the kept transform around it", "[rebase]")
{
    Rebase::Transform root;
    Rebase::Transform hand;
    hand.Translate = {30.f, 0.f, 0.f};

    Rebase::Transform turned;
    turned.Rotate = Turn(90.f);
    const Rebase::Transform cMoved = Rebase::Onto(hand, root, turned);

    CHECK(cMoved.Translate.x == Approx(0.f).margin(0.001));
    CHECK(cMoved.Translate.y == Approx(30.f));
}

TEST_CASE("A rotation read halfway through a write is not usable", "[rebase]")
{
    Rebase::Transform clean;
    clean.Rotate = Turn(40.f);
    CHECK(Rebase::IsUsable(clean));

    // Half of one turn and half of another: the rotation a reader sees when it reads while the writer is halfway.
    Rebase::Transform torn = clean;
    torn.Rotate = 0.5f * Turn(0.f) + 0.5f * Turn(80.f);
    CHECK_FALSE(Rebase::IsUsable(torn));

    Rebase::Transform noScale = clean;
    noScale.Scale = 0.f;
    CHECK_FALSE(Rebase::IsUsable(noScale));
}

TEST_CASE("The kept root itself lands where the root is now", "[rebase]")
{
    Rebase::Transform root;
    root.Translate = {1.f, 2.f, 3.f};
    root.Scale = 1.08f;
    Rebase::Transform now;
    now.Translate = {50.f, 60.f, 70.f};
    now.Rotate = Turn(45.f);
    now.Scale = 1.08f;

    const Rebase::Transform cMoved = Rebase::Onto(root, root, now);
    CHECK(cMoved.Translate.x == Approx(50.f));
    CHECK(cMoved.Translate.y == Approx(60.f));
    CHECK(cMoved.Translate.z == Approx(70.f));
    CHECK(cMoved.Scale == Approx(1.08f));
}

TEST_CASE("A rotation turned a little every frame stays one the renderer takes", "[rebase]")
{
    // Each step's own rounding, made large enough to see: without Straighten the axes grow past what IsUsable takes.
    const glm::mat3 cStep = Turn(1.f) * 1.0001f;
    Rebase::Transform left;
    Rebase::Transform straightened;
    for (int frame = 0; frame < 720; ++frame)
    {
        left.Rotate = cStep * left.Rotate;
        straightened.Rotate = Rebase::Straighten(cStep * straightened.Rotate);
    }

    CHECK_FALSE(Rebase::IsUsable(left));
    CHECK(Rebase::IsUsable(straightened));
    CHECK(straightened.Rotate[0][0] == Approx(1.f).margin(0.001));
}

TEST_CASE("Straightening keeps a mirrored matrix mirrored, and one without three axes as it is", "[rebase]")
{
    glm::mat3 mirrored = Turn(40.f);
    mirrored[2] = -mirrored[2];
    CHECK(glm::determinant(Rebase::Straighten(mirrored * 1.01f)) == Approx(-1.f));

    glm::mat3 flat = Turn(40.f);
    flat[2] = glm::vec3(0.f);
    CHECK(Rebase::Straighten(flat) == flat);
}
