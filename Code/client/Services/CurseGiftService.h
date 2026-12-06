#pragma once

#include <Services/CurseState.h>

struct World;
struct TransportService;
struct UpdateEvent;
struct ConnectedEvent;
struct DisconnectedEvent;
struct NotifyCurseGift;
struct NotifyCursesToGive;

/**
 * Passing vampirism or lycanthropy between players: a player asks another from the player list, the other accepts, and the asker's own game gives the curse to its player.
 * The giver's game checks that its player has the curse to pass on; the asker's game checks that its player may take it, when asking and again when it arrives.
 * What it gives is what the game itself gives: Sanguinare Vampiris (the game then turns the player in three days), the Vampire Lord power, or the Beast Form power.
 * The menu offers only the asks that can work: each game tells the others which curses its player can pass on, and its own menu which ones its player may take.
 */
struct CurseGiftService
{
    /**
     * Listen for the server's curse messages, the game's updates, and the start and end of the connection.
     *
     * @param aWorld The client's world.
     * @param aDispatcher Where the client's events and the server's messages arrive.
     * @param aTransport The connection to the server.
     */
    CurseGiftService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~CurseGiftService() noexcept = default;

    TP_NOCOPYMOVE(CurseGiftService);

    /**
     * Ask another player for a curse, from the menu's player list.
     * Nothing is sent when this player may not take it; the player is told why.
     *
     * @param aGiverId Player id of the player asked.
     * @param aKind The curse asked for; an unknown value is ignored.
     */
    void Ask(uint32_t aGiverId, CurseGift aKind) noexcept;

    /**
     * Answer another player's ask, from the menu's player list.
     *
     * @param aAskerId Player id of the asker.
     * @param aKind The curse they asked for.
     * @param aAccept True to give it, false to refuse.
     */
    void Answer(uint32_t aAskerId, CurseGift aKind, bool aAccept) noexcept;

protected:
    /**
     * Act on the server's word: an ask for this player's curse, or the answer to this player's own ask.
     *
     * @param acMessage The server's message.
     */
    void OnNotifyCurseGift(const NotifyCurseGift& acMessage) noexcept;

    /**
     * Show in the menu which curses another player can pass on now.
     *
     * @param acMessage The server's message.
     */
    void OnNotifyCursesToGive(const NotifyCursesToGive& acMessage) noexcept;

    /**
     * Once a second, report what this player's curses allow (ReportCurses).
     *
     * @param acEvent Unused.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;

    /**
     * Have the next report tell the server and the menu again: the server starts each connection knowing nothing of this player's curses.
     *
     * @param acEvent Unused.
     */
    void OnConnected(const ConnectedEvent& acEvent) noexcept;

    /**
     * Forget every ask, which the server forgets too.
     *
     * @param acEvent Unused.
     */
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;

private:
    using Clock = std::chrono::steady_clock;

    /** This player's own ask, which waits for the giver's answer. */
    struct OwnAsk
    {
        uint32_t GiverId{};
        CurseGift Kind{};
        //! When this game lets the player ask again; the server keeps the ask as long.
        Clock::time_point Until{};
    };

    /**
     * Read from the game which curses this player carries.
     *
     * @return What the player carries; nothing when there is no player.
     */
    CurseState::Curses ReadCurses() const noexcept;

    /**
     * Tell the server which curses this player can pass on, and the menu which ones this player may take, each when it changed.
     */
    void ReportCurses() noexcept;

    /**
     * Keep an ask for this player's curse for the menu, or answer it at once when this player has no such curse.
     *
     * @param aAskerId Player id of the asker.
     * @param aKind The curse asked for.
     */
    void TakeAsk(uint32_t aAskerId, CurseGift aKind) noexcept;

    /**
     * Give this player the curse the giver agreed to pass on, when this player asked for it and may still take it.
     *
     * @param aGiverId Player id of the giver.
     * @param aKind The curse.
     */
    void ReceiveCurse(uint32_t aGiverId, CurseGift aKind) noexcept;

    /**
     * Tell this player how their ask ended, when it did not end in the curse.
     *
     * @param aGiverId Player id of the player asked.
     * @param aKind The curse.
     * @param aStep How it ended.
     */
    void TellAskEnded(uint32_t aGiverId, CurseGift aKind, CurseGiftStep aStep) noexcept;

    /**
     * Send the server a step about a curse.
     *
     * @param aOtherId Player id of the other player.
     * @param aKind The curse.
     * @param aStep The step.
     */
    void SendStep(uint32_t aOtherId, CurseGift aKind, CurseGiftStep aStep) noexcept;

    /**
     * Show an ask in the asker's row of the menu's player list, with the buttons to give or refuse.
     *
     * @param aAskerId Player id of the asker.
     * @param aKind The curse asked for.
     */
    void ShowAskInMenu(uint32_t aAskerId, CurseGift aKind) const noexcept;

    /**
     * Take an ask away from the asker's row of the menu's player list.
     *
     * @param aAskerId Player id of the asker.
     */
    void HideAskInMenu(uint32_t aAskerId) const noexcept;

    /**
     * Tell the menu which curses another player can pass on: its row offers the asks for those this player may take.
     *
     * @param aPlayerId Player id of the other player.
     * @param aCurses The curses.
     */
    void ShowCursesToGiveInMenu(uint32_t aPlayerId, CurseGiftSet aCurses) const noexcept;

    /**
     * Tell the menu which curses this player may take: no row offers an ask for another one.
     *
     * @param aCurses The curses.
     * @return False when there is no menu to tell.
     */
    bool ShowCursesToTakeInMenu(CurseGiftSet aCurses) const noexcept;

    /**
     * Find another player's name.
     *
     * @param aPlayerId Player id.
     * @return The name, or "another player" when it is not known here.
     */
    String NameOf(uint32_t aPlayerId) const noexcept;

    World& m_world;
    TransportService& m_transport;
    //! This player's own ask; one at a time, as the server allows.
    std::optional<OwnAsk> m_ownAsk;
    //! The curse each asker asked this player for, by the asker's player id; the server tells when an answer comes too late.
    Map<uint32_t, CurseGift> m_asksHere;
    //! When ReportCurses runs next.
    Clock::time_point m_nextReport{};
    //! The curses the server was last told this player can pass on in this connection.
    CurseGiftSet m_toGiveSent{};
    //! The curses the menu was last told this player may take; none before it was told.
    std::optional<CurseGiftSet> m_toTakeShown;

    entt::scoped_connection m_curseGiftConnection;
    entt::scoped_connection m_cursesToGiveConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
};
