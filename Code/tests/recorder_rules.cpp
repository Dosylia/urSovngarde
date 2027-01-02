#include <catch2/catch.hpp>

#include <bot/HostWhereabouts.h>
#include <bot/RecordingChunks.h>
#include <bot/VoteAlong.h>

namespace
{
/**
 * A notice that the vote changed, with its counts and missing names.
 *
 * @param aReady How many players confirmed.
 * @param acMissing Who has not.
 * @param aHours The shortest confirmed length.
 * @return The notice.
 */
NotifyTimeSkip VoteChanged(const uint32_t aReady, std::initializer_list<const char*> acMissing, const float aHours)
{
    NotifyTimeSkip notice{};
    notice.SkipEvent = NotifyTimeSkip::Event::kVoteChanged;
    notice.ReadyCount = aReady;
    notice.RequiredCount = aReady + static_cast<uint32_t>(acMissing.size());
    notice.Hours = aHours;
    for (const char* pName : acMissing)
        notice.MissingPlayerNames.push_back(pName);
    return notice;
}

/**
 * One player's whereabouts entry.
 *
 * @param aPlayerId The player.
 * @param aWorldSpace The worldspace's base id, 0 indoors.
 * @param aCell The cell's base id.
 * @return The entry.
 */
NotifyPlayerWhereabouts::Entry Whereabouts(const uint32_t aPlayerId, const uint32_t aWorldSpace, const uint32_t aCell)
{
    NotifyPlayerWhereabouts::Entry entry{};
    entry.PlayerId = aPlayerId;
    entry.WorldSpaceId = aWorldSpace ? GameId(0, aWorldSpace) : GameId{};
    entry.CellId = GameId(0, aCell);
    return entry;
}
} // namespace

TEST_CASE("the recorder confirms only when it is the last player missing, with the vote's hours", "[recorder]")
{
    const auto answer = VoteAlong::Answer(VoteChanged(2, {"Recorder"}, 4.f), "Recorder");
    REQUIRE(answer.has_value());
    REQUIRE(answer->SkipStep == RequestTimeSkip::Step::kConfirm);
    REQUIRE(answer->Hours == 4.f);
}

TEST_CASE("the recorder never confirms while a player is still missing, nor alone", "[recorder]")
{
    REQUIRE_FALSE(VoteAlong::Answer(VoteChanged(1, {"Seenfront", "Recorder"}, 12.f), "Recorder").has_value());
    REQUIRE_FALSE(VoteAlong::Answer(VoteChanged(0, {"Witch Queen", "Seenfront", "Recorder"}, 0.f), "Recorder").has_value());
    REQUIRE_FALSE(VoteAlong::Answer(VoteChanged(2, {"Seenfront"}, 4.f), "Recorder").has_value());
}

TEST_CASE("the recorder ends its rest at once after an agreed skip, and ignores other events", "[recorder]")
{
    NotifyTimeSkip notice{};
    notice.SkipEvent = NotifyTimeSkip::Event::kAgreed;
    const auto answer = VoteAlong::Answer(notice, "Recorder");
    REQUIRE(answer.has_value());
    REQUIRE(answer->SkipStep == RequestTimeSkip::Step::kAwake);

    notice.SkipEvent = NotifyTimeSkip::Event::kTimedOut;
    notice.MissingPlayerNames.push_back("Recorder");
    notice.ReadyCount = 2;
    REQUIRE_FALSE(VoteAlong::Answer(notice, "Recorder").has_value());
}

TEST_CASE("a confirmation left alone after the others withdrew is dropped, and only then", "[recorder]")
{
    const auto answer = VoteAlong::Answer(VoteChanged(1, {"Witch Queen", "Seenfront"}, 4.f), "Recorder");
    REQUIRE(answer.has_value());
    REQUIRE(answer->SkipStep == RequestTimeSkip::Step::kDropCrossed);

    REQUIRE_FALSE(VoteAlong::Answer(VoteChanged(1, {"Seenfront", "Recorder"}, 4.f), "Recorder").has_value());
    REQUIRE_FALSE(VoteAlong::Answer(VoteChanged(2, {"Seenfront"}, 4.f), "Recorder").has_value());
}

TEST_CASE("the host is the lowest player id other than the bot's own", "[recorder]")
{
    NotifyPlayerWhereabouts message{};
    message.Players.push_back(Whereabouts(7, 0x3C, 0x95FC));
    message.Players.push_back(Whereabouts(3, 0, 0x1A27A));
    message.Players.push_back(Whereabouts(5, 0x1A26F, 0x1A27A));

    REQUIRE(HostWhereabouts::FindHost(message, 9)->PlayerId == 3);
    REQUIRE(HostWhereabouts::FindHost(message, 3)->PlayerId == 5);

    NotifyPlayerWhereabouts alone{};
    alone.Players.push_back(Whereabouts(3, 0x3C, 0x95FC));
    REQUIRE(HostWhereabouts::FindHost(alone, 3) == nullptr);
}

TEST_CASE("two entries are the same place only with the same worldspace and cell", "[recorder]")
{
    REQUIRE(HostWhereabouts::IsSamePlace(Whereabouts(1, 0x3C, 0x95FC), Whereabouts(2, 0x3C, 0x95FC)));
    REQUIRE_FALSE(HostWhereabouts::IsSamePlace(Whereabouts(1, 0x3C, 0x95FC), Whereabouts(1, 0x3C, 0x95FD)));
    REQUIRE_FALSE(HostWhereabouts::IsSamePlace(Whereabouts(1, 0x1A26F, 0x1A27A), Whereabouts(1, 0, 0x1A27A)));
}

TEST_CASE("a player is elsewhere when their cell or worldspace differs from the watcher's", "[recorder]")
{
    const auto entry = Whereabouts(1, 0x3C, 0x95FC);
    REQUIRE_FALSE(HostWhereabouts::IsElsewhere(entry, GameId(0, 0x95FC), GameId(0, 0x3C)));
    REQUIRE(HostWhereabouts::IsElsewhere(entry, GameId(0, 0x95FD), GameId(0, 0x3C)));
    REQUIRE(HostWhereabouts::IsElsewhere(Whereabouts(1, 0, 0x1A27A), GameId(0, 0x1A27A), GameId(0, 0x1A26F)));
}

TEST_CASE("a recording piece is named by its local start time, sortable and unique per second", "[recorder]")
{
    std::tm start{};
    start.tm_year = 2026 - 1900;
    start.tm_mon = 11;
    start.tm_mday = 8;
    start.tm_hour = 9;
    start.tm_min = 5;
    start.tm_sec = 3;
    REQUIRE(RecordingChunks::ChunkName(start) == "session-2026-12-08-090503");
}

TEST_CASE("a bot stays where it stands when the host crosses an outdoor cell border near it, and follows them anywhere else", "[bot]")
{
    const GameId cTamriel(0, 0x3C);
    const GameId cOther(0, 0x1691D);
    REQUIRE(HostWhereabouts::IsStillBeside(cTamriel, cTamriel, 200.f));
    REQUIRE_FALSE(HostWhereabouts::IsStillBeside(cTamriel, cTamriel, 9000.f));
    REQUIRE_FALSE(HostWhereabouts::IsStillBeside(cOther, cTamriel, 200.f));
    REQUIRE_FALSE(HostWhereabouts::IsStillBeside(GameId{}, GameId{}, 200.f));
}
