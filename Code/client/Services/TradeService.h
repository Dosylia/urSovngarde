#pragma once

#include <Messages/NotifyTradeHandOver.h>
#include <Services/TradeEscrow.h>
#include <UI/Menu/TradePage.h>

#include <deque>

struct World;
struct TransportService;
struct UpdateEvent;
struct ConnectedEvent;
struct DisconnectedEvent;
struct NotifyTradeInvite;
struct NotifyTradeState;
struct NotifyTradeEnd;

/**
 * This game's side of player trades: it sends the player's invitations, answers, offers and acceptances,
 * and does the exchange steps the server asks for, taking the offer out and adding what comes back.
 * What it takes out stays in an escrow until the server decides, so a lost connection never loses an item.
 */
struct TradeService
{
    /**
     * Listen for the server's trade messages, the connection and the frames.
     *
     * @param aWorld The client's world.
     * @param aDispatcher Where the client's events come from.
     * @param aTransport Where messages to the server go.
     */
    TradeService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;

    TP_NOCOPYMOVE(TradeService);

    /**
     * Ask a player to trade.
     *
     * @param aPlayerId The other player's server id.
     */
    void Invite(uint32_t aPlayerId) noexcept;

    /**
     * Ask the player behind a character in this game to trade, as activating them does.
     *
     * @param aFormId The form id of the other player's character here.
     */
    void InviteByFormId(uint32_t aFormId) noexcept;

    /**
     * Accept or decline one player's invitation.
     *
     * @param aInviterId The inviting player's server id.
     * @param aAccept True to open the trade.
     */
    void Answer(uint32_t aInviterId, bool aAccept) noexcept;

    /**
     * Tell which player invited last, for callers that answer without naming one.
     *
     * @return The last inviter's server id; 0 when none has invited.
     */
    [[nodiscard]] uint32_t GetLastInviterId() const noexcept { return m_inviterId; }

    /**
     * Set the player's whole offer in the open trade, cleaned as the server keeps it.
     *
     * @param acOffer What the player offers.
     */
    void SetOffer(const TradeOffer& acOffer) noexcept;

    /**
     * Add a stack of the player's inventory to the offer, or clear the offer, and send the whole offer.
     * The first stack of the item that is neither worn nor a quest item is offered, with its extra data.
     *
     * @param aFormId The item's form id in this game.
     * @param aCount How many to offer; 0 clears the whole offer.
     */
    void OfferFromInventory(uint32_t aFormId, int32_t aCount) noexcept;

    /**
     * Set the offer the trade window picked from the player's listed stacks, and send it.
     *
     * @param acPicks The picks, written "index:count,index:count" with the indexes of the list the page was sent; a count above what is held is cut.
     */
    void OfferFromPage(const std::string& acPicks) noexcept;

    /**
     * Accept both offers as they stand now, or take the acceptance back; refused in combat, and while the escrow still holds an earlier exchange.
     *
     * @param aConfirmed True to accept.
     */
    void Confirm(bool aConfirmed) noexcept;

    /**
     * Cancel the open trade, or withdraw the player's own invitation.
     */
    void Cancel() noexcept;

private:
    /**
     * Note an invitation and show it in the menu; TradeAskService asks the player.
     *
     * @param acMessage Who asks.
     */
    void OnInvite(const NotifyTradeInvite& acMessage) noexcept;

    /**
     * Keep the open trade's state and pass it to the menu, which opens for a new trade.
     *
     * @param acMessage The trade, both offers and both acceptances.
     */
    void OnState(const NotifyTradeState& acMessage) noexcept;

    /**
     * Queue an exchange step, done on the next frame the player is in the world.
     *
     * @param acMessage The step and its items.
     */
    void OnHandOver(const NotifyTradeHandOver& acMessage) noexcept;

    /**
     * Forget the ended trade, tell the player why it ended, and close the menu the trade opened.
     *
     * @param acMessage The trade and the reason.
     */
    void OnEnd(const NotifyTradeEnd& acMessage) noexcept;

    /**
     * Start the escrow of a take-out as soon as it arrives, so a reconnect before it runs still asks the server what became of it.
     * An escrow still holding another exchange's items is never overwritten: the take-out is reported failed, and nothing moves.
     *
     * @param aToken The take-out's token.
     * @return True when the take-out may run.
     */
    bool BeginEscrow(uint64_t aToken) noexcept;

    /**
     * Ask the server what became of an exchange held across a lost connection.
     *
     * @param acEvent The new connection.
     */
    void OnConnected(const ConnectedEvent& acEvent) noexcept;

    /**
     * Close the trade window when the connection goes: the server ends the open trade with the other player only.
     *
     * @param acEvent The lost connection.
     */
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;

    /**
     * Open the menu for a trade that just opened, so the inviter sees the window when the other player accepts.
     * The server never opens a trade in combat; when the menu cannot open now (a loading screen), the HUD says so instead.
     */
    void ShowNewTrade() noexcept;

    /**
     * Close the menu a trade opened, now that the trade has ended; the HUD has said how it ended.
     * The page must be told of the end first, so its trade window closes without cancelling anything.
     *
     * @param aTradeId The trade that ended.
     */
    void CloseMenuOpenedForTrade(uint32_t aTradeId) noexcept;

    /**
     * Forget the open trade and the offer drafted for it.
     */
    void ForgetOpenTrade() noexcept;

    /**
     * Do the queued exchange steps while the player is in the world.
     *
     * @param acEvent The frame.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;

    /**
     * Take the offer out of the player's inventory and report how it went.
     *
     * @param acStep The take-out step.
     */
    void TakeOut(const NotifyTradeHandOver& acStep) noexcept;

    /**
     * Add what a receive, give-back or unknown step settles to the player's inventory and report it applied.
     *
     * @param acStep The step.
     */
    void AddSettledItems(const NotifyTradeHandOver& acStep) noexcept;

    /**
     * Report how this game did an exchange step.
     *
     * @param aToken The step's token.
     * @param aReport What it did.
     */
    void SendStepReport(uint64_t aToken, HandOverReport aReport) const noexcept;

    World& m_world;
    TransportService& m_transport;
    TradeEscrow m_escrow;
    std::deque<NotifyTradeHandOver> m_steps; // steps waiting for the player to be in the world
    uint32_t m_inviterId{};                  // the player of the last invitation
    uint32_t m_tradeId{};                    // the open or exchanging trade; 0 for none
    bool m_menuOpenedForTrade{};             // the open trade opened the menu, which closes when it ends
    bool m_saidWaiting{};                    // the log said steps wait for the player, until they run
    uint32_t m_revision{};                   // the revision of the last state seen
    TradeOffer m_draft{};                    // the offer the player is putting together
    std::vector<TradePage::TradableItem> m_tradable; // the stacks the page was last sent, by index

    entt::scoped_connection m_inviteConnection;
    entt::scoped_connection m_stateConnection;
    entt::scoped_connection m_handOverConnection;
    entt::scoped_connection m_endConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_updateConnection;
};
