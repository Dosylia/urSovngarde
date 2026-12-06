#pragma once

#include <Events/PacketEvent.h>

#include <CurseGiftRules.h>

struct World;
struct Player;
struct PlayerLeaveEvent;
struct CurseGiftRequest;

/**
 * Passes asks for a curse between players, and the giver's answers back.
 * The server only relays: the giver's game checks that its player has the curse, and the asker's game gives it to its own player once the giver agreed.
 * An answer goes through only for an ask that waits, so no game can give a curse nobody asked for, and none is given without the giver's yes.
 */
struct CurseGiftService
{
    /**
     * Listen for curse messages and for players who leave.
     *
     * @param aWorld The server's world.
     * @param aDispatcher Where the server's events and messages arrive.
     */
    CurseGiftService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~CurseGiftService() noexcept = default;

    TP_NOCOPYMOVE(CurseGiftService);

protected:
    /**
     * Pass an ask on to the giver, or an answer on to the asker, or tell the sender why not.
     *
     * @param acMessage The message and the player who sent it.
     */
    void OnCurseGift(const PacketEvent<CurseGiftRequest>& acMessage) noexcept;

    /**
     * Drop every ask the leaving player made or was asked.
     *
     * @param acEvent Names the player who left.
     */
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;

private:
    /**
     * Check an ask and pass it on to the giver; the asker is told when it does not go on.
     *
     * @param apAsker The player who asks.
     * @param acRequest The ask.
     */
    void PassAsk(Player* apAsker, const CurseGiftRequest& acRequest) noexcept;

    /**
     * Pass a giver's answer on to the asker, when it answers an ask that waits.
     *
     * @param apGiver The player who answers.
     * @param acRequest The answer.
     */
    void PassAnswer(Player* apGiver, const CurseGiftRequest& acRequest) noexcept;

    /**
     * Send one player a step about a curse.
     *
     * @param apTo The player told.
     * @param aOtherId Player id of the other player in the exchange.
     * @param aKind The curse.
     * @param aStep What happened.
     */
    void Tell(Player* apTo, uint32_t aOtherId, CurseGift aKind, CurseGiftStep aStep) const noexcept;

    World& m_world;
    CurseGiftRules::WaitingAsks m_asks;

    entt::scoped_connection m_curseGiftConnection;
    entt::scoped_connection m_leaveConnection;
};
