#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include <Structs/TradeOffer.h>

/**
 * The server's record of player trades: invitations, open trades with both offers, and each trade's two-step exchange.
 * In the exchange each game first takes its own offer out; only once both have, each receives the other's, so nothing is lost or doubled.
 * The server decides once whether an exchange goes through, and keeps that decision for a game that reconnects mid-exchange.
 * Plain values in, notices out, so the unit tests check the rules without a server (TradeService sends the notices).
 */
class TradeBook
{
public:
    /** How long an invitation waits for its answer, in milliseconds of server time. */
    static constexpr uint64_t kInviteMs = 30000;

    /** How long an open trade may go without an offer change or a confirmation, in milliseconds. */
    static constexpr uint64_t kIdleMs = 300000;

    /** How long a game has to take its offer out before it counts as having failed, in milliseconds. */
    static constexpr uint64_t kTakeOutMs = 15000;

    /** How long a decided exchange is kept for a game that has not applied it yet, in milliseconds. */
    static constexpr uint64_t kKeepDecidedMs = 3600000;

    /** Something one player must be told. */
    struct Notice
    {
        /** Which message the notice becomes. */
        enum class Kind : uint8_t
        {
            kInvite,   // NotifyTradeInvite
            kState,    // NotifyTradeState
            kHandOver, // NotifyTradeHandOver
            kEnd,      // NotifyTradeEnd
        };

        Kind What{};
        uint32_t PlayerId{};  // the player told
        uint32_t TradeId{};   // 0 for an invitation that never opened
        uint32_t PartnerId{}; // the other player of the trade or invitation
        uint64_t ExpiryMs{};  // with kInvite: the server time the invitation runs out
        uint32_t Revision{};  // with kState
        TradeOffer OwnOffer{};     // with kState: what the player told offers; with kHandOver: the items of the step
        TradeOffer PartnerOffer{}; // with kState: what the other player offers
        bool OwnConfirmed{};       // with kState
        bool PartnerConfirmed{};   // with kState
        HandOverStep Step{};       // with kHandOver
        uint64_t Token{};          // with kHandOver: the token the player's game names in its reports
        TradeEnd Reason{};         // with kEnd
    };

    using Notices = std::vector<Notice>;

    /**
     * Make an empty record.
     *
     * @param aNewToken Gives a new random exchange token on each call; tokens the record holds already, and 0, are asked again.
     */
    explicit TradeBook(std::function<uint64_t()> aNewToken) noexcept;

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
    Notices Invite(uint32_t aInviterId, uint32_t aInviteeId, bool aInRange, bool aEitherInCombat, uint64_t aNowMs);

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
    Notices Answer(uint32_t aInviteeId, uint32_t aInviterId, bool aAccept, bool aInRange, bool aEitherInCombat, uint64_t aNowMs);

    /**
     * A player sets their whole offer in an open trade; the offer is cleaned, and a change clears both acceptances.
     *
     * @param aPlayerId The server id of the player.
     * @param aTradeId The open trade.
     * @param acOffer Everything the player now offers, as sent.
     * @param aNowMs Server time now, in milliseconds.
     * @return The new state for both; nothing when the trade is not open, not the player's, or the cleaned offer did not change.
     */
    Notices SetOffer(uint32_t aPlayerId, uint32_t aTradeId, const TradeOffer& acOffer, uint64_t aNowMs);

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
    Notices Confirm(uint32_t aPlayerId, uint32_t aTradeId, uint32_t aRevision, bool aConfirmed, bool aInRange, bool aEitherInCombat, uint64_t aNowMs);

    /**
     * A player cancels an open trade, or withdraws their own invitation; an exchange already started cannot be cancelled.
     *
     * @param aPlayerId The server id of the player.
     * @param aTradeId The open trade; 0 withdraws the player's invitation.
     * @return The end for the players concerned; nothing when there was nothing to cancel.
     */
    Notices Cancel(uint32_t aPlayerId, uint32_t aTradeId);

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
    Notices Report(uint32_t aPlayerId, uint64_t aToken, HandOverReport aReport, uint64_t aNowMs);

    /**
     * A game that reconnected asks what became of its exchange; it is given its step again under its new server id.
     *
     * @param aToken The token the server gave that game before it lost the connection.
     * @param aPlayerId The game's server id now.
     * @return The step the game still has to apply and then the end, kUnknown when the record knows no such exchange, or nothing while undecided.
     */
    Notices Resume(uint64_t aToken, uint32_t aPlayerId);

    /**
     * A player disconnected: their invitations and open trades end; an exchange they already took out for waits, so nothing they gave is lost.
     *
     * @param aPlayerId The server id of the player who left.
     * @param aNowMs Server time now, in milliseconds.
     * @return What the other players are told.
     */
    Notices Leave(uint32_t aPlayerId, uint64_t aNowMs);

    /**
     * Run the timeouts: unanswered invitations, idle trades, games that never reported taking out, and decided exchanges kept long enough.
     * A committed exchange is kept until both games applied it, however long that takes, so a late game still receives and nothing is doubled.
     *
     * @param aNowMs Server time now, in milliseconds.
     * @return What the players are told.
     */
    Notices Tick(uint64_t aNowMs);

    /**
     * Tell whether a player is in a trade, open or exchanging, or has an invitation out.
     *
     * @param aPlayerId The server id of the player.
     * @return True when the player is busy trading.
     */
    bool IsBusy(uint32_t aPlayerId) const noexcept;

    /**
     * Find the other player of a trade.
     *
     * @param aPlayerId The server id of one player.
     * @param aTradeId The trade.
     * @return The other player's server id, or 0 when the trade does not exist or the player is not in it.
     */
    uint32_t FindPartner(uint32_t aPlayerId, uint32_t aTradeId) const noexcept;

private:
    //! Players in one trade.
    static constexpr std::size_t kSideCount = 2;

    //! Returned by SideOf for a player who is not in the trade.
    static constexpr std::size_t kNoSide = kSideCount;

    /** Where one side of a trade stands. */
    enum class SideStep : uint8_t
    {
        kChoosing,        // the trade is open; the player picks their offer
        kAskedToTakeOut,  // told to take the offer out; no report yet
        kTakenOut,        // reported the whole offer out
        kFailedToTakeOut, // reported it could not; it took nothing
        kSilent,          // never reported before it left or ran out of time; it may hold some of its offer
        kAskedToApply,    // told to receive or give back; no report yet
        kApplied,         // reported the items in its inventory
    };

    /** What the server decided about an exchange. */
    enum class Decision : uint8_t
    {
        kNone,      // still taking out
        kCommitted, // each game receives the other's offer
        kVoided,    // each game gets its own offer back
    };

    /** One player of a trade. */
    struct Side
    {
        uint32_t PlayerId{};
        TradeOffer Offer{};
        bool Confirmed{};
        bool Online = true;
        uint64_t Token{}; // set when the exchange starts
        SideStep Step = SideStep::kChoosing;
        HandOverStep AskedStep{}; // with kAskedToApply: kReceive or kGiveBack
    };

    /** One trade, open or exchanging. */
    struct Trade
    {
        Side Sides[kSideCount]{};
        uint32_t Revision = 1;
        uint64_t SinceMs{}; // server time of the last offer change, the exchange start or the decision
        Decision Outcome = Decision::kNone;
        bool Exchanging{};
    };

    /** An invitation waiting for its answer. */
    struct Invitation
    {
        uint32_t InviteeId{};
        uint64_t SentMs{};
    };

    /**
     * Find why an invitation may not be sent, or opened when it is answered.
     *
     * @param aInviterId The server id of the player who asks.
     * @param aInviteeId The server id of the player asked.
     * @param aInRange Whether they are in range.
     * @param aEitherInCombat Whether either is in combat.
     * @return The reason, or nothing when it may go ahead.
     */
    std::optional<TradeEnd> FindInviteRefusal(uint32_t aInviterId, uint32_t aInviteeId, bool aInRange, bool aEitherInCombat) const noexcept;

    /**
     * End the invitations that ran out.
     *
     * @param aNowMs Server time now, in milliseconds.
     * @return The end for both players of each.
     */
    Notices ExpireInvitations(uint64_t aNowMs);

    /**
     * End idle trades, decide exchanges a game never reported on, and forget decided exchanges kept long enough.
     *
     * @param aNowMs Server time now, in milliseconds.
     * @return What the players are told.
     */
    Notices ExpireTrades(uint64_t aNowMs);

    /**
     * End every invitation a player who left sent or was sent.
     *
     * @param aPlayerId The server id of the player who left.
     * @return The end for the other player of each.
     */
    Notices EndInvitationsOf(uint32_t aPlayerId);

    /**
     * Take a player who left out of their trades: an open one ends; mid-exchange their step waits for their reconnect.
     *
     * @param aPlayerId The server id of the player who left.
     * @param aNowMs Server time now, in milliseconds.
     * @return What the other players are told.
     */
    Notices LeaveTrades(uint32_t aPlayerId, uint64_t aNowMs);

    /**
     * Tell whether a decided exchange may be forgotten: a voided one after kKeepDecidedMs, a committed one only once both games applied it.
     *
     * @param acTrade The decided trade.
     * @param aNowMs Server time now, in milliseconds.
     * @return True when it may be forgotten.
     */
    static bool MayForget(const Trade& acTrade, uint64_t aNowMs) noexcept;

    /**
     * Open a trade between two players and tell both its first state.
     *
     * @param aInviterId The server id of the player who asked.
     * @param aInviteeId The server id of the player who accepted.
     * @param aNowMs Server time now, in milliseconds.
     * @return The state for both.
     */
    Notices OpenTrade(uint32_t aInviterId, uint32_t aInviteeId, uint64_t aNowMs);

    /**
     * Start the exchange: give each side a token and tell each game to take its own offer out.
     *
     * @param aTradeId The trade.
     * @param aTrade The trade, both sides having accepted.
     * @param aNowMs Server time now, in milliseconds.
     * @return The take-out step for each game.
     */
    Notices StartExchange(uint32_t aTradeId, Trade& aTrade, uint64_t aNowMs);

    /**
     * Decide the exchange once both games took out, or one failed, and send each game its step and the end.
     *
     * @param aTradeId The trade.
     * @param aTrade The trade being exchanged.
     * @param aNowMs Server time now, in milliseconds.
     * @return The steps and the end; nothing while a game has not reported and none failed.
     */
    Notices DecideIfReady(uint32_t aTradeId, Trade& aTrade, uint64_t aNowMs);

    /**
     * Record the decision and tell each online game what to apply, then the end.
     *
     * @param aTradeId The trade.
     * @param aTrade The trade being exchanged.
     * @param aOutcome Committed or voided.
     * @param aNowMs Server time now, in milliseconds.
     * @return The steps and the end.
     */
    Notices Decide(uint32_t aTradeId, Trade& aTrade, Decision aOutcome, uint64_t aNowMs);

    /**
     * Drop a decided trade once both games applied their step.
     *
     * @param aTradeId The trade.
     */
    void ForgetIfApplied(uint32_t aTradeId) noexcept;

    /**
     * Make the state notice one side of a trade is told.
     *
     * @param aTradeId The trade.
     * @param acTrade The trade.
     * @param aSideIndex Which side is told: 0 or 1.
     * @return The notice.
     */
    static Notice MakeState(uint32_t aTradeId, const Trade& acTrade, std::size_t aSideIndex);

    /**
     * Make the state notices for both sides of a trade.
     *
     * @param aTradeId The trade.
     * @param acTrade The trade.
     * @return One notice per online side.
     */
    static Notices MakeStateForBoth(uint32_t aTradeId, const Trade& acTrade);

    /**
     * Make the step notice that one side's game applies after the decision.
     *
     * @param aTradeId The trade.
     * @param acTrade The trade.
     * @param aSideIndex Which side: 0 or 1.
     * @return The notice.
     */
    static Notice MakeApplyStep(uint32_t aTradeId, const Trade& acTrade, std::size_t aSideIndex);

    /**
     * Make an end notice.
     *
     * @param aPlayerId The player told.
     * @param aTradeId The trade, or 0 for an invitation.
     * @param aPartnerId The other player.
     * @param aReason Why it ended.
     * @return The notice.
     */
    static Notice MakeEnd(uint32_t aPlayerId, uint32_t aTradeId, uint32_t aPartnerId, TradeEnd aReason);

    /**
     * Make the end notices for both online sides of a trade.
     *
     * @param aTradeId The trade.
     * @param acTrade The trade.
     * @param aReason Why it ended.
     * @return One notice per online side.
     */
    static Notices MakeEndForBoth(uint32_t aTradeId, const Trade& acTrade, TradeEnd aReason);

    /**
     * Find which side of a trade a player is.
     *
     * @param acTrade The trade.
     * @param aPlayerId The server id of the player.
     * @return 0 or 1, or kNoSide when the player is not in the trade.
     */
    static std::size_t SideOf(const Trade& acTrade, uint32_t aPlayerId) noexcept;

    /**
     * Find the trade and side a token belongs to.
     *
     * @param aToken The token.
     * @param aTradeId Set to the trade.
     * @param aSideIndex Set to the side.
     * @return The trade, or null for an unknown token.
     */
    Trade* FindByToken(uint64_t aToken, uint32_t& aTradeId, std::size_t& aSideIndex) noexcept;

    /**
     * Give a new token no trade holds yet.
     *
     * @return The token, never 0.
     */
    uint64_t NewUniqueToken() noexcept;

    /**
     * Add one list of notices to the end of another.
     *
     * @param aTo The list added to.
     * @param aFrom The notices added.
     */
    static void Append(Notices& aTo, Notices&& aFrom);

    std::function<uint64_t()> m_newToken;
    std::map<uint32_t, Invitation> m_invitations; // by the server id of the player who asks
    std::map<uint32_t, Trade> m_trades;           // by trade id
    uint32_t m_nextTradeId = 1;
};
