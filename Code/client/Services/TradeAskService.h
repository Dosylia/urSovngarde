#pragma once

#include <Services/TradeAskRule.h>

#include <chrono>

struct World;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyTradeInvite;
struct NotifyTradeState;
struct NotifyTradeEnd;

/**
 * How a trade starts: talking to another player opens a box with "Let's trade", and an invitation asks the invited player
 * in a box in front of them, Trade or Not now, as soon as they are free to answer. The trade itself is TradeService's.
 * The boxes are the game's own message box (ChoiceBox); where none can open (the flat build), activating invites at once
 * and the invitation is told in the HUD, as before.
 */
struct TradeAskService
{
    /**
     * Listen for invitations, their end, the frames and the connection.
     *
     * @param aWorld The client's world.
     * @param aDispatcher Where the client's events come from.
     */
    TradeAskService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;

    TP_NOCOPYMOVE(TradeAskService);

    /**
     * Talk to another player, as activating them does: a box with their name, "Let's trade" and "Never mind".
     *
     * @param aFormId The form id of the other player's character here.
     */
    void Talk(uint32_t aFormId) noexcept;

    /**
     * Forget a waiting invitation the player answered elsewhere (the urSovngarde menu), closing its box.
     *
     * @param aInviterId The inviting player's server id.
     */
    void Answered(uint32_t aInviterId) noexcept;

private:
    //! An invitation waiting for this player's answer.
    struct Pending
    {
        uint32_t InviterId{};
        std::chrono::steady_clock::time_point ExpiresAt{};
        //! Its box's ticket while the box is open (ChoiceBox); 0 before it opens, or after the game closed it unanswered.
        uint64_t Ticket{};
        //! Where no box can open (the flat build), the HUD told it instead.
        bool Told{};
        //! What held it back last, said once in the log.
        bool SaidWaiting{};
    };

    /**
     * Keep a new invitation, asked on the next frame the player is free.
     *
     * @param acMessage Who asks, and for how long.
     */
    void OnInvite(const NotifyTradeInvite& acMessage) noexcept;

    /**
     * Forget the waiting invitation once the trade with the player who asked opened.
     *
     * @param acMessage The trade.
     */
    void OnState(const NotifyTradeState& acMessage) noexcept;

    /**
     * Forget the waiting invitation when it ended, and tell an inviter whose invitation was declined.
     *
     * @param acMessage The trade or invitation, and why it ended.
     */
    void OnEnd(const NotifyTradeEnd& acMessage) noexcept;

    /**
     * Ask the waiting invitation when the player is free, or close its box when its time is up.
     *
     * @param acEvent The frame.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;

    /**
     * Forget the waiting invitation when the connection goes.
     *
     * @param acEvent The lost connection.
     */
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;

    /**
     * Read what the player is doing, for TradeAskRule.
     *
     * @return The moment.
     */
    [[nodiscard]] TradeAskRule::Moment ReadMoment() const noexcept;

    /**
     * Open the waiting invitation's box, or tell it in the HUD where no box can open.
     */
    void AskPending() noexcept;

    /**
     * Forget the waiting invitation, closing its box if it is open.
     */
    void DropPending() noexcept;

    /**
     * Find another player's character name.
     *
     * @param aPlayerId The player's server id.
     * @return The name; "Another player" when their character is not here.
     */
    [[nodiscard]] std::string NameOfPlayer(uint32_t aPlayerId) const noexcept;

    World& m_world;
    std::optional<Pending> m_pending;

    entt::scoped_connection m_inviteConnection;
    entt::scoped_connection m_stateConnection;
    entt::scoped_connection m_endConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
};
