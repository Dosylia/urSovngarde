#include "TradeBook.h"

#include "ServerClock.h"

#include <iterator>
#include <utility>

namespace
{
/**
 * Give the index of the other side of a trade.
 *
 * @param aSideIndex One side: 0 or 1.
 * @return The other side.
 */
constexpr std::size_t OtherSide(const std::size_t aSideIndex) noexcept
{
    return 1 - aSideIndex;
}
} // namespace

/**
 * Make an empty record.
 *
 * @param aNewToken Gives a new random exchange token on each call; tokens the record holds already, and 0, are asked again.
 */
TradeBook::TradeBook(std::function<uint64_t()> aNewToken) noexcept
    : m_newToken(std::move(aNewToken))
{
}

/**
 * A player asks another to trade; a new invitation replaces the player's earlier one, whose invited player is told it was cancelled.
 *
 * @param aInviterId The server id of the player who asks.
 * @param aInviteeId The server id of the player asked.
 * @param aInRange Whether the two players are in each other's range.
 * @param aEitherInCombat Whether either player is in combat.
 * @param aNowMs Server time now, in milliseconds.
 * @return The invitation for the player asked, or the reason it was refused for the player who asks; nothing for an invitation to oneself or a repeat.
 */
TradeBook::Notices TradeBook::Invite(const uint32_t aInviterId, const uint32_t aInviteeId, const bool aInRange, const bool aEitherInCombat, const uint64_t aNowMs)
{
    if (aInviterId == aInviteeId)
        return {};

    Notices notices;
    const auto cEarlier = m_invitations.find(aInviterId);
    if (cEarlier != m_invitations.end())
    {
        if (cEarlier->second.InviteeId == aInviteeId)
            return {};
        notices.push_back(MakeEnd(cEarlier->second.InviteeId, 0, aInviterId, TradeEnd::kCancelled));
        m_invitations.erase(cEarlier);
    }

    if (const auto cRefusal = FindInviteRefusal(aInviterId, aInviteeId, aInRange, aEitherInCombat))
    {
        notices.push_back(MakeEnd(aInviterId, 0, aInviteeId, *cRefusal));
        return notices;
    }

    m_invitations[aInviterId] = Invitation{aInviteeId, aNowMs};

    Notice invite{};
    invite.What = Notice::Kind::kInvite;
    invite.PlayerId = aInviteeId;
    invite.PartnerId = aInviterId;
    invite.ExpiryMs = aNowMs + kInviteMs;
    notices.push_back(invite);
    return notices;
}

/**
 * The invited player accepts or declines; an accepted invitation opens the trade window for both.
 *
 * @param aInviteeId The server id of the player who answers.
 * @param aInviterId The server id of the player who asked.
 * @param aAccept True to open the trade, false to decline.
 * @param aInRange Whether the two players are in each other's range.
 * @param aEitherInCombat Whether either player is in combat.
 * @param aNowMs Server time now, in milliseconds.
 * @return The opened trade's state for both, or the reason it did not open; nothing when there was no such invitation.
 */
TradeBook::Notices TradeBook::Answer(const uint32_t aInviteeId, const uint32_t aInviterId, const bool aAccept, const bool aInRange, const bool aEitherInCombat, const uint64_t aNowMs)
{
    const auto cIt = m_invitations.find(aInviterId);
    if (cIt == m_invitations.end() || cIt->second.InviteeId != aInviteeId)
        return {};
    const bool cExpired = ServerClock::HasPassed(cIt->second.SentMs, kInviteMs, aNowMs);
    m_invitations.erase(cIt);

    if (cExpired)
        return {MakeEnd(aInviterId, 0, aInviteeId, TradeEnd::kExpired), MakeEnd(aInviteeId, 0, aInviterId, TradeEnd::kExpired)};
    if (!aAccept)
        return {MakeEnd(aInviterId, 0, aInviteeId, TradeEnd::kDeclined)};

    // The answer may come after either player started another trade, walked away or drew a weapon.
    if (const auto cRefusal = FindInviteRefusal(aInviterId, aInviteeId, aInRange, aEitherInCombat))
        return {MakeEnd(aInviterId, 0, aInviteeId, *cRefusal), MakeEnd(aInviteeId, 0, aInviterId, *cRefusal)};

    return OpenTrade(aInviterId, aInviteeId, aNowMs);
}

/**
 * A player sets their whole offer in an open trade; the offer is cleaned, and a change clears both acceptances.
 *
 * @param aPlayerId The server id of the player.
 * @param aTradeId The open trade.
 * @param acOffer Everything the player now offers, as sent.
 * @param aNowMs Server time now, in milliseconds.
 * @return The new state for both; nothing when the trade is not open, not the player's, or the cleaned offer did not change.
 */
TradeBook::Notices TradeBook::SetOffer(const uint32_t aPlayerId, const uint32_t aTradeId, const TradeOffer& acOffer, const uint64_t aNowMs)
{
    const auto cIt = m_trades.find(aTradeId);
    if (cIt == m_trades.end() || cIt->second.Exchanging)
        return {};

    Trade& trade = cIt->second;
    const std::size_t cSide = SideOf(trade, aPlayerId);
    if (cSide == kNoSide)
        return {};

    TradeOffer cleaned = acOffer.Sanitized();
    if (cleaned == trade.Sides[cSide].Offer)
        return {};

    trade.Sides[cSide].Offer = std::move(cleaned);
    trade.Sides[0].Confirmed = false;
    trade.Sides[1].Confirmed = false;
    ++trade.Revision;
    trade.SinceMs = aNowMs;
    return MakeStateForBoth(aTradeId, trade);
}

/**
 * A player accepts, or takes back their acceptance of, both offers at one revision; when both accepted the same revision, the exchange starts.
 *
 * @param aPlayerId The server id of the player.
 * @param aTradeId The open trade.
 * @param aRevision The revision the player saw.
 * @param aConfirmed True to accept, false to take it back.
 * @param aInRange Whether the two players are in each other's range.
 * @param aEitherInCombat Whether either player is in combat; an acceptance is then ignored, the trade stays open.
 * @param aNowMs Server time now, in milliseconds.
 * @return The new state, the first exchange step, or the end for being too far; nothing for an old revision, two empty offers or an acceptance in combat.
 */
TradeBook::Notices TradeBook::Confirm(const uint32_t aPlayerId, const uint32_t aTradeId, const uint32_t aRevision, const bool aConfirmed, const bool aInRange,
                                      const bool aEitherInCombat, const uint64_t aNowMs)
{
    const auto cIt = m_trades.find(aTradeId);
    if (cIt == m_trades.end() || cIt->second.Exchanging)
        return {};

    Trade& trade = cIt->second;
    const std::size_t cSide = SideOf(trade, aPlayerId);
    if (cSide == kNoSide || aRevision != trade.Revision)
        return {};

    if (aConfirmed && !aInRange)
    {
        Notices notices = MakeEndForBoth(aTradeId, trade, TradeEnd::kTooFar);
        m_trades.erase(cIt);
        return notices;
    }

    const bool cBothEmpty = trade.Sides[0].Offer.IsEmpty() && trade.Sides[1].Offer.IsEmpty();
    if (aConfirmed && (aEitherInCombat || cBothEmpty))
        return {};

    trade.Sides[cSide].Confirmed = aConfirmed;
    trade.SinceMs = aNowMs;
    if (trade.Sides[0].Confirmed && trade.Sides[1].Confirmed)
        return StartExchange(aTradeId, trade, aNowMs);
    return MakeStateForBoth(aTradeId, trade);
}

/**
 * A player cancels an open trade, or withdraws their own invitation; an exchange already started cannot be cancelled.
 *
 * @param aPlayerId The server id of the player.
 * @param aTradeId The open trade; 0 withdraws the player's invitation.
 * @return The end for the players concerned; nothing when there was nothing to cancel.
 */
TradeBook::Notices TradeBook::Cancel(const uint32_t aPlayerId, const uint32_t aTradeId)
{
    if (aTradeId == 0)
    {
        const auto cInvitation = m_invitations.find(aPlayerId);
        if (cInvitation == m_invitations.end())
            return {};
        Notices notices{MakeEnd(cInvitation->second.InviteeId, 0, aPlayerId, TradeEnd::kCancelled)};
        m_invitations.erase(cInvitation);
        return notices;
    }

    const auto cIt = m_trades.find(aTradeId);
    if (cIt == m_trades.end() || cIt->second.Exchanging || SideOf(cIt->second, aPlayerId) == kNoSide)
        return {};

    Notices notices = MakeEndForBoth(aTradeId, cIt->second, TradeEnd::kCancelled);
    m_trades.erase(cIt);
    return notices;
}

/**
 * A game reports how it did an exchange step; the report decides the exchange once both games have taken out, or one failed.
 * Only the player the token was given to may report on it, so a token learnt by another player decides nothing.
 *
 * @param aPlayerId The server id of the player who reports.
 * @param aToken The token the server gave that game.
 * @param aReport What the game did.
 * @param aNowMs Server time now, in milliseconds.
 * @return The next steps and the end; nothing for an unknown token or a report that changes nothing.
 */
TradeBook::Notices TradeBook::Report(const uint32_t aPlayerId, const uint64_t aToken, const HandOverReport aReport, const uint64_t aNowMs)
{
    uint32_t tradeId = 0;
    std::size_t sideIndex = 0;
    Trade* pTrade = FindByToken(aToken, tradeId, sideIndex);
    if (!pTrade || pTrade->Sides[sideIndex].PlayerId != aPlayerId)
        return {};

    Side& side = pTrade->Sides[sideIndex];
    if (aReport == HandOverReport::kApplied)
    {
        if (side.Step != SideStep::kAskedToApply)
            return {};
        side.Step = SideStep::kApplied;
        ForgetIfApplied(tradeId);
        return {};
    }

    // A take-out report after the decision is ignored: the decision already gave that game its step.
    if (side.Step != SideStep::kAskedToTakeOut)
        return {};

    side.Step = aReport == HandOverReport::kTakenOut ? SideStep::kTakenOut : SideStep::kFailedToTakeOut;
    Notices notices = DecideIfReady(tradeId, *pTrade, aNowMs);
    ForgetIfApplied(tradeId);
    return notices;
}

/**
 * A game that reconnected asks what became of its exchange; it is given its step again under its new server id.
 *
 * @param aToken The token the server gave that game before it lost the connection.
 * @param aPlayerId The game's server id now.
 * @return The step the game still has to apply and then the end, kUnknown when the record knows no such exchange, or nothing while undecided.
 */
TradeBook::Notices TradeBook::Resume(const uint64_t aToken, const uint32_t aPlayerId)
{
    uint32_t tradeId = 0;
    std::size_t sideIndex = 0;
    Trade* pTrade = FindByToken(aToken, tradeId, sideIndex);
    if (!pTrade)
    {
        Notice unknown{};
        unknown.What = Notice::Kind::kHandOver;
        unknown.PlayerId = aPlayerId;
        unknown.Step = HandOverStep::kUnknown;
        unknown.Token = aToken;
        return {unknown};
    }

    Side& side = pTrade->Sides[sideIndex];
    side.PlayerId = aPlayerId;
    side.Online = true;
    if (pTrade->Outcome == Decision::kNone)
        return {};

    // The game lost the end notice with its connection, so it is told the end again after any step it still has to apply.
    Notices notices;
    if (side.Step == SideStep::kAskedToApply)
        notices.push_back(MakeApplyStep(tradeId, *pTrade, sideIndex));
    const TradeEnd cReason = pTrade->Outcome == Decision::kCommitted ? TradeEnd::kCompleted : TradeEnd::kFailed;
    notices.push_back(MakeEnd(aPlayerId, tradeId, pTrade->Sides[OtherSide(sideIndex)].PlayerId, cReason));
    return notices;
}

/**
 * A player disconnected: their invitations and open trades end; an exchange they already took out for waits, so nothing they gave is lost.
 *
 * @param aPlayerId The server id of the player who left.
 * @param aNowMs Server time now, in milliseconds.
 * @return What the other players are told.
 */
TradeBook::Notices TradeBook::Leave(const uint32_t aPlayerId, const uint64_t aNowMs)
{
    Notices notices = EndInvitationsOf(aPlayerId);
    Append(notices, LeaveTrades(aPlayerId, aNowMs));
    return notices;
}

/**
 * Run the timeouts: unanswered invitations, idle trades, games that never reported taking out, and decided exchanges kept long enough.
 * A committed exchange is kept until both games applied it, however long that takes, so a late game still receives and nothing is doubled.
 *
 * @param aNowMs Server time now, in milliseconds.
 * @return What the players are told.
 */
TradeBook::Notices TradeBook::Tick(const uint64_t aNowMs)
{
    Notices notices = ExpireInvitations(aNowMs);
    Append(notices, ExpireTrades(aNowMs));
    return notices;
}

/**
 * Tell whether a player is in a trade, open or exchanging, or has an invitation out.
 *
 * @param aPlayerId The server id of the player.
 * @return True when the player is busy trading.
 */
bool TradeBook::IsBusy(const uint32_t aPlayerId) const noexcept
{
    if (m_invitations.contains(aPlayerId))
        return true;

    for (const auto& [cTradeId, cTrade] : m_trades)
    {
        const std::size_t cSide = SideOf(cTrade, aPlayerId);
        if (cSide != kNoSide && cTrade.Sides[cSide].Online && cTrade.Outcome == Decision::kNone)
            return true;
    }
    return false;
}

/**
 * Find the other player of a trade.
 *
 * @param aPlayerId The server id of one player.
 * @param aTradeId The trade.
 * @return The other player's server id, or 0 when the trade does not exist or the player is not in it.
 */
uint32_t TradeBook::FindPartner(const uint32_t aPlayerId, const uint32_t aTradeId) const noexcept
{
    const auto cIt = m_trades.find(aTradeId);
    if (cIt == m_trades.end())
        return 0;
    const std::size_t cSide = SideOf(cIt->second, aPlayerId);
    return cSide == kNoSide ? 0 : cIt->second.Sides[OtherSide(cSide)].PlayerId;
}

/**
 * Find why an invitation may not be sent, or opened when it is answered.
 *
 * @param aInviterId The server id of the player who asks.
 * @param aInviteeId The server id of the player asked.
 * @param aInRange Whether they are in range.
 * @param aEitherInCombat Whether either is in combat.
 * @return The reason, or nothing when it may go ahead.
 */
std::optional<TradeEnd> TradeBook::FindInviteRefusal(const uint32_t aInviterId, const uint32_t aInviteeId, const bool aInRange, const bool aEitherInCombat) const noexcept
{
    if (IsBusy(aInviterId) || IsBusy(aInviteeId))
        return TradeEnd::kBusy;
    if (!aInRange)
        return TradeEnd::kTooFar;
    if (aEitherInCombat)
        return TradeEnd::kInCombat;
    return std::nullopt;
}

/**
 * End the invitations that ran out.
 *
 * @param aNowMs Server time now, in milliseconds.
 * @return The end for both players of each.
 */
TradeBook::Notices TradeBook::ExpireInvitations(const uint64_t aNowMs)
{
    Notices notices;
    for (auto it = m_invitations.begin(); it != m_invitations.end();)
    {
        if (!ServerClock::HasPassed(it->second.SentMs, kInviteMs, aNowMs))
        {
            ++it;
            continue;
        }
        notices.push_back(MakeEnd(it->first, 0, it->second.InviteeId, TradeEnd::kExpired));
        notices.push_back(MakeEnd(it->second.InviteeId, 0, it->first, TradeEnd::kExpired));
        it = m_invitations.erase(it);
    }
    return notices;
}

/**
 * End idle trades, decide exchanges a game never reported on, and forget decided exchanges kept long enough.
 *
 * @param aNowMs Server time now, in milliseconds.
 * @return What the players are told.
 */
TradeBook::Notices TradeBook::ExpireTrades(const uint64_t aNowMs)
{
    Notices notices;
    for (auto it = m_trades.begin(); it != m_trades.end();)
    {
        Trade& trade = it->second;
        if (!trade.Exchanging && ServerClock::HasPassed(trade.SinceMs, kIdleMs, aNowMs))
        {
            Append(notices, MakeEndForBoth(it->first, trade, TradeEnd::kIdle));
            it = m_trades.erase(it);
            continue;
        }

        if (trade.Exchanging && trade.Outcome == Decision::kNone && ServerClock::HasPassed(trade.SinceMs, kTakeOutMs, aNowMs))
        {
            for (Side& side : trade.Sides)
            {
                if (side.Step == SideStep::kAskedToTakeOut)
                    side.Step = SideStep::kSilent;
            }
            Append(notices, DecideIfReady(it->first, trade, aNowMs));
        }

        if (trade.Outcome != Decision::kNone && MayForget(trade, aNowMs))
        {
            it = m_trades.erase(it);
            continue;
        }
        ++it;
    }
    return notices;
}

/**
 * End every invitation a player who left sent or was sent.
 *
 * @param aPlayerId The server id of the player who left.
 * @return The end for the other player of each.
 */
TradeBook::Notices TradeBook::EndInvitationsOf(const uint32_t aPlayerId)
{
    Notices notices;
    for (auto it = m_invitations.begin(); it != m_invitations.end();)
    {
        const bool cAsked = it->first == aPlayerId;
        const bool cWasAsked = it->second.InviteeId == aPlayerId;
        if (!cAsked && !cWasAsked)
        {
            ++it;
            continue;
        }
        const uint32_t cOtherId = cAsked ? it->second.InviteeId : it->first;
        notices.push_back(MakeEnd(cOtherId, 0, aPlayerId, TradeEnd::kLeft));
        it = m_invitations.erase(it);
    }
    return notices;
}

/**
 * Take a player who left out of their trades: an open one ends; mid-exchange their step waits for their reconnect.
 *
 * @param aPlayerId The server id of the player who left.
 * @param aNowMs Server time now, in milliseconds.
 * @return What the other players are told.
 */
TradeBook::Notices TradeBook::LeaveTrades(const uint32_t aPlayerId, const uint64_t aNowMs)
{
    Notices notices;
    for (auto it = m_trades.begin(); it != m_trades.end();)
    {
        Trade& trade = it->second;
        const std::size_t cSide = SideOf(trade, aPlayerId);
        if (cSide == kNoSide || !trade.Sides[cSide].Online)
        {
            ++it;
            continue;
        }

        if (!trade.Exchanging)
        {
            notices.push_back(MakeEnd(trade.Sides[OtherSide(cSide)].PlayerId, it->first, aPlayerId, TradeEnd::kLeft));
            it = m_trades.erase(it);
            continue;
        }

        // Mid-exchange the record stays: the leaver's game gets its step again when it reconnects (Resume).
        Side& leaver = trade.Sides[cSide];
        leaver.Online = false;
        if (leaver.Step == SideStep::kAskedToTakeOut)
        {
            leaver.Step = SideStep::kSilent;
            Append(notices, DecideIfReady(it->first, trade, aNowMs));
        }
        ++it;
    }
    return notices;
}

/**
 * Tell whether a decided exchange may be forgotten: a voided one after kKeepDecidedMs, a committed one only once both games applied it.
 *
 * @param acTrade The decided trade.
 * @param aNowMs Server time now, in milliseconds.
 * @return True when it may be forgotten.
 */
bool TradeBook::MayForget(const Trade& acTrade, const uint64_t aNowMs) noexcept
{
    // Forgetting a committed exchange a game has not applied would make that game give its own offer back: a doubled item.
    if (acTrade.Outcome == Decision::kCommitted)
        return acTrade.Sides[0].Step == SideStep::kApplied && acTrade.Sides[1].Step == SideStep::kApplied;
    return ServerClock::HasPassed(acTrade.SinceMs, kKeepDecidedMs, aNowMs);
}

/**
 * Open a trade between two players and tell both its first state.
 *
 * @param aInviterId The server id of the player who asked.
 * @param aInviteeId The server id of the player who accepted.
 * @param aNowMs Server time now, in milliseconds.
 * @return The state for both.
 */
TradeBook::Notices TradeBook::OpenTrade(const uint32_t aInviterId, const uint32_t aInviteeId, const uint64_t aNowMs)
{
    const uint32_t cTradeId = m_nextTradeId++;
    Trade& trade = m_trades[cTradeId];
    trade.Sides[0].PlayerId = aInviterId;
    trade.Sides[1].PlayerId = aInviteeId;
    trade.SinceMs = aNowMs;
    return MakeStateForBoth(cTradeId, trade);
}

/**
 * Start the exchange: give each side a token and tell each game to take its own offer out.
 *
 * @param aTradeId The trade.
 * @param aTrade The trade, both sides having accepted.
 * @param aNowMs Server time now, in milliseconds.
 * @return The take-out step for each game.
 */
TradeBook::Notices TradeBook::StartExchange(const uint32_t aTradeId, Trade& aTrade, const uint64_t aNowMs)
{
    aTrade.Exchanging = true;
    aTrade.SinceMs = aNowMs;

    Notices notices;
    for (std::size_t i = 0; i < kSideCount; ++i)
    {
        Side& side = aTrade.Sides[i];
        side.Token = NewUniqueToken();
        // An empty offer has nothing to take out: it counts as taken out at once, so a quiet game cannot void the trade for nothing.
        side.Step = side.Offer.IsEmpty() ? SideStep::kTakenOut : SideStep::kAskedToTakeOut;

        Notice takeOut{};
        takeOut.What = Notice::Kind::kHandOver;
        takeOut.PlayerId = side.PlayerId;
        takeOut.TradeId = aTradeId;
        takeOut.PartnerId = aTrade.Sides[OtherSide(i)].PlayerId;
        takeOut.Step = HandOverStep::kTakeOut;
        takeOut.Token = side.Token;
        takeOut.OwnOffer = side.Offer;
        notices.push_back(std::move(takeOut));
    }
    return notices;
}

/**
 * Decide the exchange once both games took out, or one failed, and send each game its step and the end.
 *
 * @param aTradeId The trade.
 * @param aTrade The trade being exchanged.
 * @param aNowMs Server time now, in milliseconds.
 * @return The steps and the end; nothing while a game has not reported and none failed.
 */
TradeBook::Notices TradeBook::DecideIfReady(const uint32_t aTradeId, Trade& aTrade, const uint64_t aNowMs)
{
    if (aTrade.Outcome != Decision::kNone)
        return {};

    const auto cHasFailed = [](const Side& acSide) { return acSide.Step == SideStep::kFailedToTakeOut || acSide.Step == SideStep::kSilent; };
    const bool cAnyFailed = cHasFailed(aTrade.Sides[0]) || cHasFailed(aTrade.Sides[1]);
    if (cAnyFailed)
        return Decide(aTradeId, aTrade, Decision::kVoided, aNowMs);

    const bool cBothTakenOut = aTrade.Sides[0].Step == SideStep::kTakenOut && aTrade.Sides[1].Step == SideStep::kTakenOut;
    if (cBothTakenOut)
        return Decide(aTradeId, aTrade, Decision::kCommitted, aNowMs);
    return {};
}

/**
 * Record the decision and tell each online game what to apply, then the end.
 *
 * @param aTradeId The trade.
 * @param aTrade The trade being exchanged.
 * @param aOutcome Committed or voided.
 * @param aNowMs Server time now, in milliseconds.
 * @return The steps and the end.
 */
TradeBook::Notices TradeBook::Decide(const uint32_t aTradeId, Trade& aTrade, const Decision aOutcome, const uint64_t aNowMs)
{
    aTrade.Outcome = aOutcome;
    aTrade.SinceMs = aNowMs;

    Notices notices;
    for (std::size_t i = 0; i < kSideCount; ++i)
    {
        Side& side = aTrade.Sides[i];
        // A game that reported failing gave back what it took itself; a silent one gives back whatever it took.
        // One that offered nothing is asked to give back too: its game holds the exchange from its take-out until a step lets it go.
        if (aOutcome == Decision::kVoided && side.Step == SideStep::kFailedToTakeOut)
        {
            side.Step = SideStep::kApplied;
            continue;
        }

        side.AskedStep = aOutcome == Decision::kCommitted ? HandOverStep::kReceive : HandOverStep::kGiveBack;
        side.Step = SideStep::kAskedToApply;
        if (side.Online)
            notices.push_back(MakeApplyStep(aTradeId, aTrade, i));
    }

    const TradeEnd cReason = aOutcome == Decision::kCommitted ? TradeEnd::kCompleted : TradeEnd::kFailed;
    Append(notices, MakeEndForBoth(aTradeId, aTrade, cReason));
    return notices;
}

/**
 * Drop a decided trade once both games applied their step.
 *
 * @param aTradeId The trade.
 */
void TradeBook::ForgetIfApplied(const uint32_t aTradeId) noexcept
{
    const auto cIt = m_trades.find(aTradeId);
    if (cIt == m_trades.end())
        return;

    const Trade& cTrade = cIt->second;
    if (cTrade.Sides[0].Step == SideStep::kApplied && cTrade.Sides[1].Step == SideStep::kApplied)
        m_trades.erase(cIt);
}

/**
 * Make the state notice one side of a trade is told.
 *
 * @param aTradeId The trade.
 * @param acTrade The trade.
 * @param aSideIndex Which side is told: 0 or 1.
 * @return The notice.
 */
TradeBook::Notice TradeBook::MakeState(const uint32_t aTradeId, const Trade& acTrade, const std::size_t aSideIndex)
{
    const Side& cOwn = acTrade.Sides[aSideIndex];
    const Side& cOther = acTrade.Sides[OtherSide(aSideIndex)];

    Notice state{};
    state.What = Notice::Kind::kState;
    state.PlayerId = cOwn.PlayerId;
    state.TradeId = aTradeId;
    state.PartnerId = cOther.PlayerId;
    state.Revision = acTrade.Revision;
    state.OwnOffer = cOwn.Offer;
    state.PartnerOffer = cOther.Offer;
    state.OwnConfirmed = cOwn.Confirmed;
    state.PartnerConfirmed = cOther.Confirmed;
    return state;
}

/**
 * Make the state notices for both sides of a trade.
 *
 * @param aTradeId The trade.
 * @param acTrade The trade.
 * @return One notice per online side.
 */
TradeBook::Notices TradeBook::MakeStateForBoth(const uint32_t aTradeId, const Trade& acTrade)
{
    Notices notices;
    for (std::size_t i = 0; i < kSideCount; ++i)
    {
        if (acTrade.Sides[i].Online)
            notices.push_back(MakeState(aTradeId, acTrade, i));
    }
    return notices;
}

/**
 * Make the step notice that one side's game applies after the decision.
 *
 * @param aTradeId The trade.
 * @param acTrade The trade.
 * @param aSideIndex Which side: 0 or 1.
 * @return The notice.
 */
TradeBook::Notice TradeBook::MakeApplyStep(const uint32_t aTradeId, const Trade& acTrade, const std::size_t aSideIndex)
{
    const Side& cOwn = acTrade.Sides[aSideIndex];
    const Side& cOther = acTrade.Sides[OtherSide(aSideIndex)];

    Notice step{};
    step.What = Notice::Kind::kHandOver;
    step.PlayerId = cOwn.PlayerId;
    step.TradeId = aTradeId;
    step.PartnerId = cOther.PlayerId;
    step.Step = cOwn.AskedStep;
    step.Token = cOwn.Token;
    step.OwnOffer = cOwn.AskedStep == HandOverStep::kReceive ? cOther.Offer : cOwn.Offer;
    return step;
}

/**
 * Make an end notice.
 *
 * @param aPlayerId The player told.
 * @param aTradeId The trade, or 0 for an invitation.
 * @param aPartnerId The other player.
 * @param aReason Why it ended.
 * @return The notice.
 */
TradeBook::Notice TradeBook::MakeEnd(const uint32_t aPlayerId, const uint32_t aTradeId, const uint32_t aPartnerId, const TradeEnd aReason)
{
    Notice end{};
    end.What = Notice::Kind::kEnd;
    end.PlayerId = aPlayerId;
    end.TradeId = aTradeId;
    end.PartnerId = aPartnerId;
    end.Reason = aReason;
    return end;
}

/**
 * Make the end notices for both online sides of a trade.
 *
 * @param aTradeId The trade.
 * @param acTrade The trade.
 * @param aReason Why it ended.
 * @return One notice per online side.
 */
TradeBook::Notices TradeBook::MakeEndForBoth(const uint32_t aTradeId, const Trade& acTrade, const TradeEnd aReason)
{
    Notices notices;
    for (std::size_t i = 0; i < kSideCount; ++i)
    {
        if (acTrade.Sides[i].Online)
            notices.push_back(MakeEnd(acTrade.Sides[i].PlayerId, aTradeId, acTrade.Sides[OtherSide(i)].PlayerId, aReason));
    }
    return notices;
}

/**
 * Find which side of a trade a player is.
 *
 * @param acTrade The trade.
 * @param aPlayerId The server id of the player.
 * @return 0 or 1, or kNoSide when the player is not in the trade.
 */
std::size_t TradeBook::SideOf(const Trade& acTrade, const uint32_t aPlayerId) noexcept
{
    for (std::size_t i = 0; i < kSideCount; ++i)
    {
        if (acTrade.Sides[i].PlayerId == aPlayerId)
            return i;
    }
    return kNoSide;
}

/**
 * Find the trade and side a token belongs to.
 *
 * @param aToken The token.
 * @param aTradeId Set to the trade.
 * @param aSideIndex Set to the side.
 * @return The trade, or null for an unknown token.
 */
TradeBook::Trade* TradeBook::FindByToken(const uint64_t aToken, uint32_t& aTradeId, std::size_t& aSideIndex) noexcept
{
    if (aToken == 0)
        return nullptr;

    for (auto& [cTradeId, trade] : m_trades)
    {
        for (std::size_t i = 0; i < kSideCount; ++i)
        {
            if (trade.Sides[i].Token != aToken)
                continue;
            aTradeId = cTradeId;
            aSideIndex = i;
            return &trade;
        }
    }
    return nullptr;
}

/**
 * Give a new token no trade holds yet.
 *
 * @return The token, never 0.
 */
uint64_t TradeBook::NewUniqueToken() noexcept
{
    uint32_t tradeId = 0;
    std::size_t sideIndex = 0;
    uint64_t token = 0;
    do
    {
        token = m_newToken();
    } while (token == 0 || FindByToken(token, tradeId, sideIndex));
    return token;
}

/**
 * Add one list of notices to the end of another.
 *
 * @param aTo The list added to.
 * @param aFrom The notices added.
 */
void TradeBook::Append(Notices& aTo, Notices&& aFrom)
{
    aTo.insert(aTo.end(), std::make_move_iterator(aFrom.begin()), std::make_move_iterator(aFrom.end()));
}
