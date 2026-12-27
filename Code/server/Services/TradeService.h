#pragma once

#include <Events/PacketEvent.h>
#include <Messages/TradeAnswerRequest.h>
#include <Messages/TradeCancelRequest.h>
#include <Messages/TradeConfirmRequest.h>
#include <Messages/TradeHandOverReport.h>
#include <Messages/TradeInviteRequest.h>
#include <Messages/TradeOfferRequest.h>
#include <Messages/TradeResumeRequest.h>
#include <TradeBook.h>

struct World;
struct UpdateEvent;
struct PlayerLeaveEvent;

/**
 * Runs player trades: invitations, open trades with both offers, and the two-step exchange that never loses or doubles an item.
 * The rules live in TradeBook; this service feeds it the players' messages, their range and combat state, and sends its notices.
 */
struct TradeService
{
    /**
     * Listen for the players' trade messages, their departures and the server's ticks.
     *
     * @param aWorld The server's world, for the players, their cells and their combat state.
     * @param aDispatcher Where the server's events come from.
     */
    TradeService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;

    TP_NOCOPYMOVE(TradeService);

private:
    /**
     * A player asks another to trade.
     *
     * @param acMessage The player asked and the player who asks.
     */
    void OnInvite(const PacketEvent<TradeInviteRequest>& acMessage) noexcept;

    /**
     * The invited player accepts or declines.
     *
     * @param acMessage Who asked, the answer, and the player who answers.
     */
    void OnAnswer(const PacketEvent<TradeAnswerRequest>& acMessage) noexcept;

    /**
     * A player sets their whole offer.
     *
     * @param acMessage The trade, the offer and the player.
     */
    void OnOffer(const PacketEvent<TradeOfferRequest>& acMessage) noexcept;

    /**
     * A player accepts, or takes back their acceptance of, both offers.
     *
     * @param acMessage The trade, the revision, the acceptance and the player.
     */
    void OnConfirm(const PacketEvent<TradeConfirmRequest>& acMessage) noexcept;

    /**
     * A player cancels a trade or withdraws an invitation.
     *
     * @param acMessage The trade and the player.
     */
    void OnCancel(const PacketEvent<TradeCancelRequest>& acMessage) noexcept;

    /**
     * A game reports how it did an exchange step.
     *
     * @param acMessage The token, the report and the player.
     */
    void OnHandOverReport(const PacketEvent<TradeHandOverReport>& acMessage) noexcept;

    /**
     * A game that reconnected asks what became of its exchange.
     *
     * @param acMessage The token and the player.
     */
    void OnResume(const PacketEvent<TradeResumeRequest>& acMessage) noexcept;

    /**
     * End a departing player's invitations and open trades; an exchange they took out for waits for them.
     *
     * @param acEvent The player who disconnected.
     */
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;

    /**
     * Run the trade timeouts, at most once a second.
     *
     * @param acEvent The server's tick.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;

    /**
     * Tell whether two players are in each other's range, as other players' actors are synced.
     *
     * @param aPlayerId One player's server id.
     * @param aOtherId The other player's server id.
     * @return False when either is not connected.
     */
    bool AreInRange(uint32_t aPlayerId, uint32_t aOtherId) const noexcept;

    /**
     * Tell whether either of two players' games reports combat.
     *
     * @param aPlayerId One player's server id.
     * @param aOtherId The other player's server id.
     * @return True when either fights.
     */
    bool IsEitherInCombat(uint32_t aPlayerId, uint32_t aOtherId) const noexcept;

    /**
     * Send each notice to its player as its message, and log it; a player no longer connected is skipped.
     *
     * @param acNotices What the trade record decided to tell.
     */
    void Send(const TradeBook::Notices& acNotices) const noexcept;

    /**
     * Give a new random exchange token, from the system's secure random source, so no player can guess another's.
     *
     * @return The token.
     */
    static uint64_t NewToken() noexcept;

    World& m_world;
    TradeBook m_book;
    uint64_t m_lastTickMs = 0; // server time the timeouts last ran

    entt::scoped_connection m_inviteConnection;
    entt::scoped_connection m_answerConnection;
    entt::scoped_connection m_offerConnection;
    entt::scoped_connection m_confirmConnection;
    entt::scoped_connection m_cancelConnection;
    entt::scoped_connection m_reportConnection;
    entt::scoped_connection m_resumeConnection;
    entt::scoped_connection m_leaveConnection;
    entt::scoped_connection m_updateConnection;
};
