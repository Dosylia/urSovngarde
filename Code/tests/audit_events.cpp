// The sync audit's event matching (server/AuditEvents.h): one event seen by the games that should see it, inside a window.

#include <catch2/catch.hpp>

#include <AuditEvents.h>
#include <AuditKinds.h>

namespace
{
const AuditEvents::Key kProbe{AuditKinds::kProbe, 7, 1};
const std::vector<uint32_t> kBoth{1, 2};
} // namespace

TEST_CASE("an event seen by both games is matched with the gap between them", "[audit]")
{
    AuditEvents::Matcher matcher;
    matcher.Add(kProbe, 1, 10000, kBoth);
    matcher.Add(kProbe, 2, 10180, kBoth);
    REQUIRE(matcher.TakeDue(12000).empty());
    const auto cDue = matcher.TakeDue(13001);
    REQUIRE(cDue.size() == 1);
    REQUIRE(cDue[0].SeenBy == std::vector<uint32_t>{1, 2});
    REQUIRE(cDue[0].MissedBy.empty());
    REQUIRE(cDue[0].GapMs == 180);
}

TEST_CASE("an event one game never saw names that game", "[audit]")
{
    AuditEvents::Matcher matcher;
    matcher.Add(kProbe, 1, 10000, kBoth);
    const auto cDue = matcher.TakeDue(14000);
    REQUIRE(cDue.size() == 1);
    REQUIRE(cDue[0].MissedBy == std::vector<uint32_t>{2});
}

TEST_CASE("the same game seeing it again is another event, and so is a sighting past the window", "[audit]")
{
    AuditEvents::Matcher matcher;
    matcher.Add(kProbe, 1, 10000, kBoth);
    matcher.Add(kProbe, 1, 10500, kBoth);
    matcher.Add(kProbe, 2, 20000, kBoth);
    REQUIRE(matcher.Waiting() == 3);
    REQUIRE(matcher.TakeDue(30000).size() == 3);
}

TEST_CASE("past its cap the matcher drops events and says so", "[audit]")
{
    AuditEvents::Matcher matcher;
    for (uint64_t i = 0; i < AuditEvents::Matcher::kMostPending; ++i)
        REQUIRE(matcher.Add(AuditEvents::Key{AuditKinds::kProbe, i, 0}, 1, 10000, kBoth));
    REQUIRE_FALSE(matcher.Add(AuditEvents::Key{AuditKinds::kProbe, 999999, 0}, 1, 10000, kBoth));
    REQUIRE(matcher.Waiting() == AuditEvents::Matcher::kMostPending);
    matcher.Clear();
    REQUIRE(matcher.Waiting() == 0);
}

TEST_CASE("a game that left is no longer expected to see anything", "[audit]")
{
    AuditEvents::Matcher matcher;
    matcher.Add(kProbe, 1, 10000, kBoth);
    matcher.ForgetGame(2);
    const auto cDue = matcher.TakeDue(14000);
    REQUIRE(cDue.size() == 1);
    REQUIRE(cDue[0].MissedBy.empty());
}
