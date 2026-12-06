#pragma once

#include <Services/CurseState.h>

struct World;
struct TransportService;
struct DisconnectedEvent;
struct NotifyCurseGift;

/**
 * Passing vampirism or lycanthropy between players: a player asks another from the player list, the other accepts, and the asker's own game gives the curse to its player.
 * The giver's game checks that its player has the curse to pass on; the asker's game checks that its player may take it, when asking and again when it arrives.
 * What it gives is what the game itself gives: Sanguinare Vampiris (the game then turns the player in three days), the Vampire Lord power, or the Beast Form power.
 */
struct CurseGiftService
{
    /**
     * Listen for the server's curse messages and for the end of the connection.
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

    entt::scoped_connection m_curseGiftConnection;
    entt::scoped_connection m_disconnectedConnection;
};
