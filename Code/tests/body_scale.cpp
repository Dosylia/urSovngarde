// The size of another player's copy (client/Games/Skyrim/VR/BodyScale.h).
// The game works a node's world scale out on its own update, which skips a body it does not draw;
// the scale written each frame must not drift while it waits.

#include <catch2/catch.hpp>

#include <Games/Skyrim/VR/BodyScale.h>

TEST_CASE("A copy's size stays put while the game does not update its world scale", "[body_scale]")
{
    // The copy's actor root scales its body by 1.08 (its race or height); the sender's body is 1.0.
    const float cParentWorld = 1.08f;
    float local = 1.f;

    // Frame after frame, the mod writes the root's local scale while the game does not draw the body.
    for (int frame = 0; frame < 30; ++frame)
        local = BodyScale::RootLocalScale(1.f, cParentWorld, local);

    // The body's real size, once the game updates it, is the parent's scale times the local one.
    CHECK(cParentWorld * local == Approx(1.f).epsilon(0.01));
}

TEST_CASE("A copy's size matches the sender's once written", "[body_scale]")
{
    const float cParentWorld = 1.08f;
    const float cLocal = BodyScale::RootLocalScale(1.f, cParentWorld, 1.f);
    CHECK(cParentWorld * cLocal == Approx(1.f).epsilon(0.01));
}
