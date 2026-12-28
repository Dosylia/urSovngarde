#pragma once

#include <Events/PacketEvent.h>

#include <CurseGiftRules.h>

struct World;
struct Player;
struct PlayerJoinEvent;
struct PlayerLeaveEvent;
struct CurseGiftRequest;
struct CursesToGiveRequest;

/**
 * Passes asks for a curse between players, and the giver's answers back.
 * The server only relays: the giver's game checks that its player has the curse, and the asker's game gives it to its own player once the giver agreed.
 * An answer goes through only for an ask that waits, so no game can give a curse nobody asked for, and none is given without the giver's yes.
 * Each game also says which curses its player can pass on, and the server tells the others, so that their menus offer only the asks that can work.
 */
struct CurseGiftService
{
    /**
     * Listen for curse messages and for players who join or leave.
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
     * Keep the curses a player can pass on now, and tell the other players.
     *
     * @param acMessage The player's set and the player who sent it.
     */
    void OnCursesToGive(const PacketEvent<CursesToGiveRequest>& acMessage) noexcept;

    /**
     * Tell a player who joins which curses each player already there can pass on.
     *
     * @param acEvent Names the player who joined.
     */
    void OnPlayerJoin(const PlayerJoinEvent& acEvent) noexcept;

    /**
     * Drop every ask the leaving player made or was asked, and the curses they could pass on.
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
    //! The curses each player can pass on, by player id, as their game last said.
    Map<uint32_t, CurseGiftSet> m_cursesToGive;

    entt::scoped_connection m_curseGiftConnection;
    entt::scoped_connection m_cursesToGiveConnection;
    entt::scoped_connection m_joinConnection;
    entt::scoped_connection m_leaveConnection;
};
