#include <catch2/catch.hpp>

#include <Services/LockSendRules.h>

using namespace LockSendRules;

namespace
{
constexpr LockState kOpen{false, 0};
constexpr LockState kOpenOtherLevel{false, 50};
constexpr LockState kLocked50{true, 50};
constexpr LockState kLocked75{true, 75};
} // namespace

TEST_CASE("a lock in a cell nobody here has loaded is never sent", "[lock_send_rules]")
{
    REQUIRE_FALSE(ShouldSend(false, std::nullopt, kLocked50));
    REQUIRE_FALSE(ShouldSend(false, kOpen, kLocked50));
}

TEST_CASE("the first change of a lock in a loaded cell is sent", "[lock_send_rules]")
{
    REQUIRE(ShouldSend(true, std::nullopt, kLocked50));
    REQUIRE(ShouldSend(true, std::nullopt, kOpen));
}

TEST_CASE("a lock set to the state last known is not sent again", "[lock_send_rules]")
{
    REQUIRE_FALSE(ShouldSend(true, kLocked50, kLocked50));
    REQUIRE_FALSE(ShouldSend(true, kOpen, kOpen));
    // An open lock's level does not count.
    REQUIRE_FALSE(ShouldSend(true, kOpen, kOpenOtherLevel));
}

TEST_CASE("a real change is sent", "[lock_send_rules]")
{
    REQUIRE(ShouldSend(true, kLocked50, kOpen));
    REQUIRE(ShouldSend(true, kOpen, kLocked50));
    REQUIRE(ShouldSend(true, kLocked50, kLocked75));
}
