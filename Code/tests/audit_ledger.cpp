// The sync audit's book (server/AuditLedger.h): a watch per kind, subject and game, and what each minute and session came to.

#include <catch2/catch.hpp>

#include <AuditLedger.h>

namespace
{
using AuditLedger::Change;
using AuditLedger::Verdict;

constexpr uint64_t kNpc = 0x1A;
constexpr uint32_t kGame = 3;
} // namespace

TEST_CASE("a difference opens after two differing comparisons and closes after two agreeing ones", "[audit]")
{
    AuditLedger::Book book;
    REQUIRE(book.Note(AuditKinds::kNpcPlace, kNpc, kGame, Verdict::kDiffers, 1000) == Change::kNone);
    REQUIRE(book.Note(AuditKinds::kNpcPlace, kNpc, kGame, Verdict::kDiffers, 3000) == Change::kOpened);
    REQUIRE(book.OpenForMs(AuditKinds::kNpcPlace, kNpc, kGame, 4000) == 1000);
    REQUIRE(book.Note(AuditKinds::kNpcPlace, kNpc, kGame, Verdict::kAgrees, 5000) == Change::kNone);
    REQUIRE(book.Note(AuditKinds::kNpcPlace, kNpc, kGame, Verdict::kAgrees, 7000) == Change::kClosed);
    REQUIRE(book.Session(AuditKinds::kNpcPlace).LongestOpenMs == 4000);
    REQUIRE(book.Session(AuditKinds::kNpcPlace).Opened == 1);
    REQUIRE(book.Session(AuditKinds::kNpcPlace).Closed == 1);
}

TEST_CASE("one kind's open difference does not hide another kind's", "[audit]")
{
    AuditLedger::Book book;
    book.Note(AuditKinds::kNpcPlace, kNpc, kGame, Verdict::kDiffers, 1000);
    book.Note(AuditKinds::kNpcPlace, kNpc, kGame, Verdict::kDiffers, 3000);
    REQUIRE(book.Note(AuditKinds::kNpcHealth, kNpc, kGame, Verdict::kDiffers, 3000) == Change::kNone);
    REQUIRE(book.Note(AuditKinds::kNpcHealth, kNpc, kGame, Verdict::kDiffers, 5000) == Change::kOpened);
    REQUIRE(book.OpenNow(AuditKinds::kNpcPlace) == 1);
    REQUIRE(book.OpenNow(AuditKinds::kNpcHealth) == 1);
}

TEST_CASE("the weather waits for five differing reports", "[audit]")
{
    AuditLedger::Book book;
    for (uint64_t i = 0; i < 4; ++i)
        REQUIRE(book.Note(AuditKinds::kWeather, 0, kGame, Verdict::kDiffers, i * 2000) == Change::kNone);
    REQUIRE(book.Note(AuditKinds::kWeather, 0, kGame, Verdict::kDiffers, 8000) == Change::kOpened);
}

TEST_CASE("a difference on purpose is counted and leaves the watch as it was", "[audit]")
{
    AuditLedger::Book book;
    for (uint64_t i = 0; i < 5; ++i)
        REQUIRE(book.Note(AuditKinds::kGameTime, 0, kGame, Verdict::kOnPurpose, 1000 + i * 2000) == Change::kNone);
    REQUIRE(book.OpenNow(AuditKinds::kGameTime) == 0);
    REQUIRE(book.Minute(AuditKinds::kGameTime).OnPurpose == 5);

    // Open, then on purpose twice (a shared skip starts): still open, no false "agrees again".
    book.Note(AuditKinds::kGameTime, 0, kGame, Verdict::kDiffers, 20000);
    REQUIRE(book.Note(AuditKinds::kGameTime, 0, kGame, Verdict::kDiffers, 22000) == Change::kOpened);
    REQUIRE(book.Note(AuditKinds::kGameTime, 0, kGame, Verdict::kOnPurpose, 24000) == Change::kNone);
    REQUIRE(book.Note(AuditKinds::kGameTime, 0, kGame, Verdict::kOnPurpose, 26000) == Change::kNone);
    REQUIRE(book.OpenNow(AuditKinds::kGameTime) == 1);
    REQUIRE(book.Minute(AuditKinds::kGameTime).Closed == 0);
}

TEST_CASE("forgetting a game or a stale watch names the differences still open", "[audit]")
{
    AuditLedger::Book book;
    book.Note(AuditKinds::kNpcCell, kNpc, kGame, Verdict::kDiffers, 1000);
    book.Note(AuditKinds::kNpcCell, kNpc, kGame, Verdict::kDiffers, 3000);
    book.Note(AuditKinds::kNpcCell, kNpc + 1, kGame + 1, Verdict::kAgrees, 3000);

    const auto cGone = book.ForgetGame(kGame, 9000);
    REQUIRE(cGone.size() == 1);
    REQUIRE(cGone[0].Subject == kNpc);
    REQUIRE(cGone[0].OpenForMs == 6000);
    REQUIRE(book.OpenNow(AuditKinds::kNpcCell) == 0);

    book.Note(AuditKinds::kNpcHealth, kNpc, kGame + 1, Verdict::kDiffers, 2000);
    book.Note(AuditKinds::kNpcHealth, kNpc, kGame + 1, Verdict::kDiffers, 3500);
    const auto cStale = book.ForgetNotComparedSince(4000, 9000);
    REQUIRE(cStale.size() == 1);
    REQUIRE(cStale[0].Kind == AuditKinds::kNpcHealth);
    REQUIRE(cStale[0].OpenForMs == 5500);
    REQUIRE(book.OpenNow(AuditKinds::kNpcHealth) == 0);
}

TEST_CASE("a clock stepping back makes no huge duration", "[audit]")
{
    AuditLedger::Book book;
    book.Note(AuditKinds::kNpcPlace, kNpc, kGame, Verdict::kDiffers, 10000);
    book.Note(AuditKinds::kNpcPlace, kNpc, kGame, Verdict::kDiffers, 12000);
    REQUIRE(book.OpenForMs(AuditKinds::kNpcPlace, kNpc, kGame, 5000) == 1);
    const auto cGone = book.ForgetGame(kGame, 5000);
    REQUIRE(cGone[0].OpenForMs == 0);
}

TEST_CASE("a minute ends without losing the session, and a session ends clean", "[audit]")
{
    AuditLedger::Book book;
    book.Note(AuditKinds::kNpcLife, kNpc, kGame, Verdict::kAgrees, 1000);
    book.NoteEvent(AuditKinds::kProbe, false, 120, true);
    book.NoteEvent(AuditKinds::kProbe, true, 0, false);
    book.EndMinute();
    REQUIRE(book.Minute(AuditKinds::kNpcLife).Compared == 0);
    REQUIRE(book.Session(AuditKinds::kNpcLife).Compared == 1);
    REQUIRE(book.Session(AuditKinds::kProbe).EventsInAll == 1);
    REQUIRE(book.Session(AuditKinds::kProbe).EventsMissed == 1);
    book.EndSession();
    REQUIRE(book.Session(AuditKinds::kProbe).EventsMissed == 0);
}

TEST_CASE("a kind's totals are written for a tool to read", "[audit]")
{
    AuditLedger::Totals totals{};
    totals.Compared = 12;
    totals.Agreed = 10;
    totals.Differed = 2;
    totals.EventsInAll = 3;
    totals.EventsTimed = 2;
    totals.EventGapSumMs = 300;
    totals.EventGapMostMs = 200;
    REQUIRE(AuditLedger::FormatTotals(AuditKinds::kNpcPlace, totals, 1) ==
            "kind=npc-place compared=12 agreed=10 differed=2 onpurpose=0 opened=0 closed=0 opennow=1 longestms=0 events=3 missed=0 refused=0 gapavgms=150 gapmostms=200");
}

TEST_CASE("a flood of subjects opens no more watches, and those already open go on", "[audit]")
{
    AuditLedger::Book book;
    for (uint64_t subject = 0; subject < AuditLedger::Book::kMostWatches; ++subject)
        book.Note(AuditKinds::kObjectLock, subject, kGame, Verdict::kAgrees, 1000);
    for (const uint64_t cNow : {2000, 4000, 6000, 8000, 10000})
    {
        book.Note(AuditKinds::kObjectLock, AuditLedger::Book::kMostWatches, kGame, Verdict::kDiffers, cNow);
        book.Note(AuditKinds::kObjectLock, 0, kGame, Verdict::kDiffers, cNow);
    }
    REQUIRE(book.Minute(AuditKinds::kObjectLock).Opened == 1);
}
