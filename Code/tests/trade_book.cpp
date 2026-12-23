#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <TradeBook.h>

#include <memory>

namespace
{
constexpr uint32_t kPlayer1 = 1;
constexpr uint32_t kPlayer2 = 2;
constexpr uint32_t kPlayer3 = 3;
constexpr uint32_t kPlayer2AfterReconnect = 12;
constexpr uint64_t kStartMs = 1000;
constexpr bool kInRange = true;
constexpr bool kTooFar = false;
constexpr bool kNoCombat = false;
constexpr bool kCombat = true;
constexpr uint32_t kGold = 0xF;
constexpr uint32_t kIronSword = 0x12EB7;
constexpr int32_t kHundredGold = 100;

using Kind = TradeBook::Notice::Kind;
using Notices = TradeBook::Notices;
using Notice = TradeBook::Notice;

/**
 * Make a record whose tokens are 101, 102, 103... in order.
 *
 * @return The record.
 */
TradeBook CountingBook()
{
    auto next = std::make_shared<uint64_t>(100);
    return TradeBook([next] { return ++*next; });
}

/**
 * Make an offer of one plain item from Skyrim.esm.
 *
 * @param aBaseId The form id.
 * @param aCount How many.
 * @return The offer.
 */
TradeOffer OfferOf(const uint32_t aBaseId, const int32_t aCount)
{
    Inventory::Entry entry{};
    entry.BaseId = GameId(0, aBaseId);
    entry.Count = aCount;
    TradeOffer offer{};
    offer.Entries.push_back(entry);
    return offer;
}

/**
 * Find the notice of one kind a player is told.
 *
 * @param acNotices The notices.
 * @param aKind The kind looked for.
 * @param aPlayerId The player told.
 * @return The notice, or null when there is none.
 */
const Notice* Find(const Notices& acNotices, const Kind aKind, const uint32_t aPlayerId)
{
    for (const Notice& cNotice : acNotices)
    {
        if (cNotice.What == aKind && cNotice.PlayerId == aPlayerId)
            return &cNotice;
    }
    return nullptr;
}

/**
 * Get the notice of one kind a player is told, failing the test case when there is none.
 *
 * @param acNotices The notices.
 * @param aKind The kind looked for.
 * @param aPlayerId The player told.
 * @return The notice.
 */
const Notice& Require(const Notices& acNotices, const Kind aKind, const uint32_t aPlayerId)
{
    const Notice* pNotice = Find(acNotices, aKind, aPlayerId);
    REQUIRE(pNotice);
    return *pNotice;
}

/**
 * Open a trade between player 1 and player 2.
 *
 * @param aBook The record.
 * @return The trade id.
 */
uint32_t OpenTrade(TradeBook& aBook)
{
    aBook.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs);
    const Notices cOpened = aBook.Answer(kPlayer2, kPlayer1, true, kInRange, kNoCombat, kStartMs);
    return Require(cOpened, Kind::kState, kPlayer1).TradeId;
}

/**
 * Open a trade, set both offers, and have both accept, which starts the exchange.
 *
 * @param aBook The record.
 * @param acOffer1 What player 1 offers.
 * @param acOffer2 What player 2 offers.
 * @return The take-out steps.
 */
Notices StartExchange(TradeBook& aBook, const TradeOffer& acOffer1, const TradeOffer& acOffer2)
{
    const uint32_t cTradeId = OpenTrade(aBook);
    aBook.SetOffer(kPlayer1, cTradeId, acOffer1, kStartMs);
    aBook.SetOffer(kPlayer2, cTradeId, acOffer2, kStartMs);
    // Each offer change raises the revision once, from 1.
    uint32_t revision = 1;
    if (!acOffer1.IsEmpty())
        ++revision;
    if (!acOffer2.IsEmpty())
        ++revision;
    aBook.Confirm(kPlayer1, cTradeId, revision, true, kInRange, kNoCombat, kStartMs);
    return aBook.Confirm(kPlayer2, cTradeId, revision, true, kInRange, kNoCombat, kStartMs);
}

/**
 * Start the usual exchange: player 1 offers a hundred gold, player 2 an iron sword.
 *
 * @param aBook The record.
 * @return The take-out steps.
 */
Notices StartGoldForSword(TradeBook& aBook)
{
    return StartExchange(aBook, OfferOf(kGold, kHundredGold), OfferOf(kIronSword, 1));
}
} // namespace

TEST_CASE("an accepted invitation opens the trade for both players", "[trade]")
{
    TradeBook book = CountingBook();

    const Notices cInvite = book.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs);
    const Notice& cInvitation = Require(cInvite, Kind::kInvite, kPlayer2);
    REQUIRE(cInvitation.PartnerId == kPlayer1);
    REQUIRE(cInvitation.ExpiryMs == kStartMs + TradeBook::kInviteMs);

    const Notices cOpened = book.Answer(kPlayer2, kPlayer1, true, kInRange, kNoCombat, kStartMs);
    Require(cOpened, Kind::kState, kPlayer1);
    Require(cOpened, Kind::kState, kPlayer2);
    REQUIRE(book.IsBusy(kPlayer1));
    REQUIRE(book.IsBusy(kPlayer2));
}

TEST_CASE("a declined invitation tells the player who asked", "[trade]")
{
    TradeBook book = CountingBook();
    book.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs);

    const Notices cDeclined = book.Answer(kPlayer2, kPlayer1, false, kInRange, kNoCombat, kStartMs);

    REQUIRE(Require(cDeclined, Kind::kEnd, kPlayer1).Reason == TradeEnd::kDeclined);
    REQUIRE_FALSE(book.IsBusy(kPlayer1));
}

TEST_CASE("an invitation is refused when a player is busy, too far or in combat", "[trade]")
{
    TradeBook book = CountingBook();
    OpenTrade(book);

    const Notices cBusy = book.Invite(kPlayer3, kPlayer1, kInRange, kNoCombat, kStartMs);
    REQUIRE(Require(cBusy, Kind::kEnd, kPlayer3).Reason == TradeEnd::kBusy);

    TradeBook freeBook = CountingBook();
    const Notices cFar = freeBook.Invite(kPlayer1, kPlayer2, kTooFar, kNoCombat, kStartMs);
    REQUIRE(Require(cFar, Kind::kEnd, kPlayer1).Reason == TradeEnd::kTooFar);

    const Notices cCombat = freeBook.Invite(kPlayer1, kPlayer2, kInRange, kCombat, kStartMs);
    REQUIRE(Require(cCombat, Kind::kEnd, kPlayer1).Reason == TradeEnd::kInCombat);
}

TEST_CASE("an answer is refused when the invited player started another trade meanwhile", "[trade]")
{
    TradeBook book = CountingBook();
    book.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs);
    book.Invite(kPlayer3, kPlayer2, kInRange, kNoCombat, kStartMs);
    book.Answer(kPlayer2, kPlayer3, true, kInRange, kNoCombat, kStartMs);

    const Notices cLate = book.Answer(kPlayer2, kPlayer1, true, kInRange, kNoCombat, kStartMs);

    REQUIRE(Require(cLate, Kind::kEnd, kPlayer1).Reason == TradeEnd::kBusy);
}

TEST_CASE("an unanswered invitation runs out for both players", "[trade]")
{
    TradeBook book = CountingBook();
    book.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs);

    REQUIRE(book.Tick(kStartMs + TradeBook::kInviteMs - 1).empty());

    const Notices cExpired = book.Tick(kStartMs + TradeBook::kInviteMs);
    REQUIRE(Require(cExpired, Kind::kEnd, kPlayer1).Reason == TradeEnd::kExpired);
    REQUIRE(Require(cExpired, Kind::kEnd, kPlayer2).Reason == TradeEnd::kExpired);
    REQUIRE(book.Answer(kPlayer2, kPlayer1, true, kInRange, kNoCombat, kStartMs + TradeBook::kInviteMs).empty());
}

TEST_CASE("an answer that comes after the invitation ran out, before any tick, does not open the trade", "[trade]")
{
    TradeBook book = CountingBook();
    book.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs);

    const Notices cLate = book.Answer(kPlayer2, kPlayer1, true, kInRange, kNoCombat, kStartMs + TradeBook::kInviteMs);

    REQUIRE(Require(cLate, Kind::kEnd, kPlayer2).Reason == TradeEnd::kExpired);
    REQUIRE_FALSE(Find(cLate, Kind::kState, kPlayer1));
}

TEST_CASE("a player withdraws their own invitation", "[trade]")
{
    TradeBook book = CountingBook();
    book.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs);

    const Notices cWithdrawn = book.Cancel(kPlayer1, 0);

    REQUIRE(Require(cWithdrawn, Kind::kEnd, kPlayer2).Reason == TradeEnd::kCancelled);
    REQUIRE_FALSE(book.IsBusy(kPlayer1));
}

TEST_CASE("a changed offer raises the revision and clears both acceptances", "[trade]")
{
    TradeBook book = CountingBook();
    const uint32_t cTradeId = OpenTrade(book);
    const Notices cFirst = book.SetOffer(kPlayer1, cTradeId, OfferOf(kGold, kHundredGold), kStartMs);
    const uint32_t cRevision = Require(cFirst, Kind::kState, kPlayer2).Revision;
    book.Confirm(kPlayer2, cTradeId, cRevision, true, kInRange, kNoCombat, kStartMs);

    const Notices cChanged = book.SetOffer(kPlayer1, cTradeId, OfferOf(kGold, 50), kStartMs);

    const Notice& cState = Require(cChanged, Kind::kState, kPlayer2);
    REQUIRE(cState.Revision == cRevision + 1);
    REQUIRE_FALSE(cState.OwnConfirmed);
    REQUIRE_FALSE(cState.PartnerConfirmed);
    REQUIRE(cState.PartnerOffer == OfferOf(kGold, 50));
}

TEST_CASE("an acceptance of an older revision is ignored", "[trade]")
{
    TradeBook book = CountingBook();
    const uint32_t cTradeId = OpenTrade(book);
    const Notices cFirst = book.SetOffer(kPlayer1, cTradeId, OfferOf(kGold, kHundredGold), kStartMs);
    const uint32_t cOldRevision = Require(cFirst, Kind::kState, kPlayer2).Revision;
    book.SetOffer(kPlayer1, cTradeId, OfferOf(kGold, 10), kStartMs);

    REQUIRE(book.Confirm(kPlayer2, cTradeId, cOldRevision, true, kInRange, kNoCombat, kStartMs).empty());
}

TEST_CASE("two empty offers cannot be accepted, nor any offer in combat", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cOpened = [&book] {
        book.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs);
        return book.Answer(kPlayer2, kPlayer1, true, kInRange, kNoCombat, kStartMs);
    }();
    const Notice& cOpenState = Require(cOpened, Kind::kState, kPlayer1);
    REQUIRE(book.Confirm(kPlayer1, cOpenState.TradeId, cOpenState.Revision, true, kInRange, kNoCombat, kStartMs).empty());

    const Notices cState = book.SetOffer(kPlayer1, cOpenState.TradeId, OfferOf(kGold, kHundredGold), kStartMs);
    const uint32_t cRevision = Require(cState, Kind::kState, kPlayer1).Revision;
    REQUIRE(book.Confirm(kPlayer1, cOpenState.TradeId, cRevision, true, kInRange, kCombat, kStartMs).empty());
    REQUIRE(book.IsBusy(kPlayer1));
}

TEST_CASE("accepting while out of range ends the trade for both", "[trade]")
{
    TradeBook book = CountingBook();
    const uint32_t cTradeId = OpenTrade(book);
    const Notices cState = book.SetOffer(kPlayer1, cTradeId, OfferOf(kGold, kHundredGold), kStartMs);
    const uint32_t cRevision = Require(cState, Kind::kState, kPlayer1).Revision;

    const Notices cEnded = book.Confirm(kPlayer1, cTradeId, cRevision, true, kTooFar, kNoCombat, kStartMs);

    REQUIRE(Require(cEnded, Kind::kEnd, kPlayer1).Reason == TradeEnd::kTooFar);
    REQUIRE(Require(cEnded, Kind::kEnd, kPlayer2).Reason == TradeEnd::kTooFar);
    REQUIRE_FALSE(book.IsBusy(kPlayer1));
}

TEST_CASE("an idle trade ends after its timeout", "[trade]")
{
    TradeBook book = CountingBook();
    OpenTrade(book);

    const Notices cIdle = book.Tick(kStartMs + TradeBook::kIdleMs);

    REQUIRE(Require(cIdle, Kind::kEnd, kPlayer1).Reason == TradeEnd::kIdle);
    REQUIRE(Require(cIdle, Kind::kEnd, kPlayer2).Reason == TradeEnd::kIdle);
}

TEST_CASE("both games taking out their offer completes the exchange", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);

    const Notice& cTakeOut1 = Require(cTakeOut, Kind::kHandOver, kPlayer1);
    const Notice& cTakeOut2 = Require(cTakeOut, Kind::kHandOver, kPlayer2);
    REQUIRE(cTakeOut1.Step == HandOverStep::kTakeOut);
    REQUIRE(cTakeOut1.OwnOffer == OfferOf(kGold, kHundredGold));
    REQUIRE(cTakeOut2.OwnOffer == OfferOf(kIronSword, 1));
    REQUIRE(cTakeOut1.Token != cTakeOut2.Token);

    REQUIRE(book.Report(kPlayer1, cTakeOut1.Token, HandOverReport::kTakenOut, kStartMs).empty());
    const Notices cDecided = book.Report(kPlayer2, cTakeOut2.Token, HandOverReport::kTakenOut, kStartMs);

    const Notice& cReceive1 = Require(cDecided, Kind::kHandOver, kPlayer1);
    REQUIRE(cReceive1.Step == HandOverStep::kReceive);
    REQUIRE(cReceive1.OwnOffer == OfferOf(kIronSword, 1));
    REQUIRE(Require(cDecided, Kind::kHandOver, kPlayer2).OwnOffer == OfferOf(kGold, kHundredGold));
    REQUIRE(Require(cDecided, Kind::kEnd, kPlayer1).Reason == TradeEnd::kCompleted);
    REQUIRE_FALSE(book.IsBusy(kPlayer1));
}

TEST_CASE("an empty offer counts as taken out at once, and its player still receives", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartExchange(book, OfferOf(kGold, kHundredGold), TradeOffer{});

    const Notices cDecided = book.Report(kPlayer1, Require(cTakeOut, Kind::kHandOver, kPlayer1).Token, HandOverReport::kTakenOut, kStartMs);

    REQUIRE(Require(cDecided, Kind::kHandOver, kPlayer2).Step == HandOverStep::kReceive);
    REQUIRE(Require(cDecided, Kind::kHandOver, kPlayer2).OwnOffer == OfferOf(kGold, kHundredGold));
}

TEST_CASE("an open exchange cannot be cancelled, an open trade can", "[trade]")
{
    TradeBook book = CountingBook();
    const uint32_t cTradeId = Require(StartGoldForSword(book), Kind::kHandOver, kPlayer1).TradeId;
    REQUIRE(book.Cancel(kPlayer1, cTradeId).empty());

    TradeBook other = CountingBook();
    const uint32_t cOpenId = OpenTrade(other);
    const Notices cCancelled = other.Cancel(kPlayer2, cOpenId);
    REQUIRE(Require(cCancelled, Kind::kEnd, kPlayer1).Reason == TradeEnd::kCancelled);
}

TEST_CASE("a game that could not take its offer out voids the exchange, and the other gets its items back", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);
    const uint64_t cToken1 = Require(cTakeOut, Kind::kHandOver, kPlayer1).Token;
    const uint64_t cToken2 = Require(cTakeOut, Kind::kHandOver, kPlayer2).Token;

    book.Report(kPlayer1, cToken1, HandOverReport::kTakenOut, kStartMs);
    const Notices cVoided = book.Report(kPlayer2, cToken2, HandOverReport::kTakeOutFailed, kStartMs);

    const Notice& cGiveBack = Require(cVoided, Kind::kHandOver, kPlayer1);
    REQUIRE(cGiveBack.Step == HandOverStep::kGiveBack);
    REQUIRE(cGiveBack.OwnOffer == OfferOf(kGold, kHundredGold));
    REQUIRE_FALSE(Find(cVoided, Kind::kHandOver, kPlayer2));
    REQUIRE(Require(cVoided, Kind::kEnd, kPlayer2).Reason == TradeEnd::kFailed);
}

TEST_CASE("a voided exchange asks a game that offered nothing to give back too, so its game lets go of the exchange", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartExchange(book, OfferOf(kGold, kHundredGold), TradeOffer{});
    const uint64_t cToken2 = Require(cTakeOut, Kind::kHandOver, kPlayer2).Token;

    const Notices cVoided = book.Report(kPlayer1, Require(cTakeOut, Kind::kHandOver, kPlayer1).Token, HandOverReport::kTakeOutFailed, kStartMs);

    const Notice& cGiveBack = Require(cVoided, Kind::kHandOver, kPlayer2);
    REQUIRE(cGiveBack.Step == HandOverStep::kGiveBack);
    REQUIRE(cGiveBack.Token == cToken2);
    REQUIRE(cGiveBack.OwnOffer.IsEmpty());
    REQUIRE_FALSE(Find(cVoided, Kind::kHandOver, kPlayer1));

    // Until that game reports it applied, a reconnect gets the step again.
    REQUIRE(Require(book.Resume(cToken2, kPlayer2AfterReconnect), Kind::kHandOver, kPlayer2AfterReconnect).Step == HandOverStep::kGiveBack);
}

TEST_CASE("a game that never reports taking out counts as failed after the timeout, and a late report changes nothing", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);
    const uint64_t cToken2 = Require(cTakeOut, Kind::kHandOver, kPlayer2).Token;
    book.Report(kPlayer1, Require(cTakeOut, Kind::kHandOver, kPlayer1).Token, HandOverReport::kTakenOut, kStartMs);

    REQUIRE(book.Tick(kStartMs + TradeBook::kTakeOutMs - 1).empty());
    const Notices cVoided = book.Tick(kStartMs + TradeBook::kTakeOutMs);

    REQUIRE(Require(cVoided, Kind::kHandOver, kPlayer1).Step == HandOverStep::kGiveBack);
    // The silent game may still be taking out: it is told to give back whatever it took.
    REQUIRE(Require(cVoided, Kind::kHandOver, kPlayer2).Step == HandOverStep::kGiveBack);
    REQUIRE(book.Report(kPlayer2, cToken2, HandOverReport::kTakenOut, kStartMs + TradeBook::kTakeOutMs).empty());
}

TEST_CASE("a player who leaves before reporting voids the exchange and gives back on reconnect", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);
    const uint64_t cToken2 = Require(cTakeOut, Kind::kHandOver, kPlayer2).Token;
    book.Report(kPlayer1, Require(cTakeOut, Kind::kHandOver, kPlayer1).Token, HandOverReport::kTakenOut, kStartMs);

    const Notices cLeft = book.Leave(kPlayer2, kStartMs);
    REQUIRE(Require(cLeft, Kind::kHandOver, kPlayer1).Step == HandOverStep::kGiveBack);
    REQUIRE_FALSE(Find(cLeft, Kind::kHandOver, kPlayer2));

    // The leaver may have taken some of its offer out before it dropped: it is told to give back whatever it took.
    const Notices cResumed = book.Resume(cToken2, kPlayer2AfterReconnect);
    REQUIRE(Require(cResumed, Kind::kHandOver, kPlayer2AfterReconnect).Step == HandOverStep::kGiveBack);
}

TEST_CASE("a player who leaves after taking out keeps the exchange going, and receives on reconnect", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);
    const uint64_t cToken1 = Require(cTakeOut, Kind::kHandOver, kPlayer1).Token;
    const uint64_t cToken2 = Require(cTakeOut, Kind::kHandOver, kPlayer2).Token;
    book.Report(kPlayer2, cToken2, HandOverReport::kTakenOut, kStartMs);

    REQUIRE(book.Leave(kPlayer2, kStartMs).empty());
    REQUIRE_FALSE(book.IsBusy(kPlayer2));

    const Notices cDecided = book.Report(kPlayer1, cToken1, HandOverReport::kTakenOut, kStartMs);
    REQUIRE(Require(cDecided, Kind::kHandOver, kPlayer1).Step == HandOverStep::kReceive);
    REQUIRE_FALSE(Find(cDecided, Kind::kHandOver, kPlayer2));

    const Notices cResumed = book.Resume(cToken2, kPlayer2AfterReconnect);
    const Notice& cReceive = Require(cResumed, Kind::kHandOver, kPlayer2AfterReconnect);
    REQUIRE(cReceive.Step == HandOverStep::kReceive);
    REQUIRE(cReceive.OwnOffer == OfferOf(kGold, kHundredGold));
    // The end it missed while away comes after the step, so its window closes.
    REQUIRE(Require(cResumed, Kind::kEnd, kPlayer2AfterReconnect).Reason == TradeEnd::kCompleted);
}

TEST_CASE("both players leaving after taking out still commit the exchange for their reconnects", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);
    const uint64_t cToken1 = Require(cTakeOut, Kind::kHandOver, kPlayer1).Token;
    const uint64_t cToken2 = Require(cTakeOut, Kind::kHandOver, kPlayer2).Token;
    book.Report(kPlayer1, cToken1, HandOverReport::kTakenOut, kStartMs);
    book.Report(kPlayer2, cToken2, HandOverReport::kTakenOut, kStartMs);
    book.Leave(kPlayer1, kStartMs);
    book.Leave(kPlayer2, kStartMs);

    REQUIRE(Require(book.Resume(cToken1, kPlayer1), Kind::kHandOver, kPlayer1).Step == HandOverStep::kReceive);
    REQUIRE(Require(book.Resume(cToken2, kPlayer2), Kind::kHandOver, kPlayer2).Step == HandOverStep::kReceive);
}

TEST_CASE("a game that applied its step and lost the end notice is told the end again on reconnect", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);
    const uint64_t cToken1 = Require(cTakeOut, Kind::kHandOver, kPlayer1).Token;
    const uint64_t cToken2 = Require(cTakeOut, Kind::kHandOver, kPlayer2).Token;
    book.Report(kPlayer1, cToken1, HandOverReport::kTakenOut, kStartMs);
    book.Report(kPlayer2, cToken2, HandOverReport::kTakeOutFailed, kStartMs);

    // Player 2 failed and has nothing to apply; player 1 has not given back yet, so the record stays.
    const Notices cResumed = book.Resume(cToken2, kPlayer2AfterReconnect);

    REQUIRE(Require(cResumed, Kind::kEnd, kPlayer2AfterReconnect).Reason == TradeEnd::kFailed);
}

TEST_CASE("a step applied twice, or a resume after both applied, changes nothing", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);
    const uint64_t cToken1 = Require(cTakeOut, Kind::kHandOver, kPlayer1).Token;
    const uint64_t cToken2 = Require(cTakeOut, Kind::kHandOver, kPlayer2).Token;
    book.Report(kPlayer1, cToken1, HandOverReport::kTakenOut, kStartMs);
    book.Report(kPlayer2, cToken2, HandOverReport::kTakenOut, kStartMs);

    REQUIRE(book.Report(kPlayer1, cToken1, HandOverReport::kApplied, kStartMs).empty());
    REQUIRE(book.Report(kPlayer1, cToken1, HandOverReport::kApplied, kStartMs).empty());
    book.Report(kPlayer2, cToken2, HandOverReport::kApplied, kStartMs);

    REQUIRE(Require(book.Resume(cToken1, kPlayer1), Kind::kHandOver, kPlayer1).Step == HandOverStep::kUnknown);
}

TEST_CASE("a resume the record knows nothing of is answered unknown", "[trade]")
{
    TradeBook book = CountingBook();
    constexpr uint64_t kUnknownToken = 999;

    const Notice& cUnknown = Require(book.Resume(kUnknownToken, kPlayer1), Kind::kHandOver, kPlayer1);

    REQUIRE(cUnknown.Step == HandOverStep::kUnknown);
    REQUIRE(cUnknown.Token == kUnknownToken);
}

TEST_CASE("a player who leaves an open trade or an invitation ends it for the other", "[trade]")
{
    TradeBook book = CountingBook();
    const uint32_t cTradeId = OpenTrade(book);
    const Notices cLeftTrade = book.Leave(kPlayer1, kStartMs);
    const Notice& cEnd = Require(cLeftTrade, Kind::kEnd, kPlayer2);
    REQUIRE(cEnd.Reason == TradeEnd::kLeft);
    REQUIRE(cEnd.TradeId == cTradeId);

    TradeBook invites = CountingBook();
    invites.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs);
    const Notices cLeftInvite = invites.Leave(kPlayer2, kStartMs);
    REQUIRE(Require(cLeftInvite, Kind::kEnd, kPlayer1).Reason == TradeEnd::kLeft);
}

TEST_CASE("a new invitation replaces the earlier one, whose player is told it was cancelled", "[trade]")
{
    TradeBook book = CountingBook();
    book.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs);
    REQUIRE(book.Invite(kPlayer1, kPlayer2, kInRange, kNoCombat, kStartMs).empty());

    const Notices cReplaced = book.Invite(kPlayer1, kPlayer3, kInRange, kNoCombat, kStartMs);

    REQUIRE(Require(cReplaced, Kind::kEnd, kPlayer2).Reason == TradeEnd::kCancelled);
    Require(cReplaced, Kind::kInvite, kPlayer3);
}

TEST_CASE("a committed exchange a game has not applied is kept however long it takes", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);
    const uint64_t cToken1 = Require(cTakeOut, Kind::kHandOver, kPlayer1).Token;
    const uint64_t cToken2 = Require(cTakeOut, Kind::kHandOver, kPlayer2).Token;
    book.Report(kPlayer1, cToken1, HandOverReport::kTakenOut, kStartMs);
    book.Report(kPlayer2, cToken2, HandOverReport::kTakenOut, kStartMs);
    book.Report(kPlayer1, cToken1, HandOverReport::kApplied, kStartMs);
    book.Leave(kPlayer2, kStartMs);

    book.Tick(kStartMs + TradeBook::kKeepDecidedMs * 2);

    // Answering unknown here would make player 2's game give the sword back while player 1 kept it.
    REQUIRE(Require(book.Resume(cToken2, kPlayer2), Kind::kHandOver, kPlayer2).Step == HandOverStep::kReceive);
}

TEST_CASE("a voided exchange nobody applied is forgotten after it was kept long enough", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);
    const uint64_t cToken1 = Require(cTakeOut, Kind::kHandOver, kPlayer1).Token;
    book.Report(kPlayer1, cToken1, HandOverReport::kTakenOut, kStartMs);
    book.Report(kPlayer2, Require(cTakeOut, Kind::kHandOver, kPlayer2).Token, HandOverReport::kTakeOutFailed, kStartMs);

    book.Tick(kStartMs + TradeBook::kKeepDecidedMs);

    // Unknown and give-back do the same for a voided exchange: each game keeps its own items.
    REQUIRE(Require(book.Resume(cToken1, kPlayer1), Kind::kHandOver, kPlayer1).Step == HandOverStep::kUnknown);
}

TEST_CASE("a report on another player's token decides nothing", "[trade]")
{
    TradeBook book = CountingBook();
    const Notices cTakeOut = StartGoldForSword(book);
    const uint64_t cToken2 = Require(cTakeOut, Kind::kHandOver, kPlayer2).Token;

    REQUIRE(book.Report(kPlayer1, cToken2, HandOverReport::kTakeOutFailed, kStartMs).empty());
    REQUIRE(book.Report(kPlayer3, cToken2, HandOverReport::kTakeOutFailed, kStartMs).empty());
    REQUIRE(book.IsBusy(kPlayer2));
}

TEST_CASE("a token of 0 or one already held is asked again", "[trade]")
{
    // The source repeats: 0, then 5 twice, then 6.
    auto calls = std::make_shared<int>(0);
    TradeBook book([calls] {
        constexpr uint64_t kSequence[] = {0, 5, 5, 6};
        return kSequence[(*calls)++ % 4];
    });

    const Notices cTakeOut = StartGoldForSword(book);

    REQUIRE(Require(cTakeOut, Kind::kHandOver, kPlayer1).Token == 5);
    REQUIRE(Require(cTakeOut, Kind::kHandOver, kPlayer2).Token == 6);
}
