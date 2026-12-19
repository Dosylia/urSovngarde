#include <catch2/catch.hpp>

#include <Copies/BladeLength.h>

TEST_CASE("A blade reaches from its grip to the far end of its form's box", "[blade-length]")
{
    // A one-handed sword: a short hilt behind the grip, the blade ahead.
    CHECK(BladeLength::Of({-6, -14, -1}, {6, 60, 1}) == 60.f);
    // The corners in either order.
    CHECK(BladeLength::Of({6, 60, 1}, {-6, -14, -1}) == 60.f);
}

TEST_CASE("A shield, a bow and an empty box are no blade", "[blade-length]")
{
    CHECK_FALSE(BladeLength::Of({-20, -20, -4}, {20, 20, 4}));
    CHECK_FALSE(BladeLength::Of({-2, -40, -8}, {2, 40, 8}));
    CHECK_FALSE(BladeLength::Of({-30, -2, -1}, {30, 12, 1}));
    CHECK_FALSE(BladeLength::HasBox({}, {}));
}
