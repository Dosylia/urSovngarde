#pragma once

#include <chrono>
#include <cstdint>
#include <vector>

#include <Structs/CurseGift.h>

/**
 * Who may ask whom for a curse, and the asks that wait for the giver's answer.
 * Plain values in and out, so the unit tests check the rules without a server (CurseGiftService applies them).
 */
namespace CurseGiftRules
{
//! Farthest the two players may stand apart, by the server's positions: a few steps, and the server's positions lag by up to a snapshot.
constexpr float cReachUnits = 500.f;

/** What the server knows about one ask, for CheckAsk. */
struct AskCheck
{
    //! The server's setting lets players pass curses.
    bool Enabled{};
    uint32_t AskerId{};
    uint32_t GiverId{};
    //! The giver is on the server.
    bool GiverHere{};
    CurseGift Kind{};
    //! The server has a place for both players.
    bool PlacesKnown{};
    //! The same worldspace outdoors, or the same interior cell.
    bool SamePlace{};
    float Distance{};
};

/**
 * Decide whether an ask may go on to the giver.
 *
 * @param acCheck What the server knows about the ask.
 * @return kAsk when it goes on; otherwise the step that tells the asker why not (kTurnedOff, kNotAvailable or kTooFar).
 */
CurseGiftStep CheckAsk(const AskCheck& acCheck) noexcept;

/**
 * Tell whether a giver's answer is one the server passes on.
 *
 * @param aStep The step the giver's game sent.
 * @return True for kAccepted, kDeclined and kCannotGive.
 */
bool IsAnswer(CurseGiftStep aStep) noexcept;

/** The asks that wait for a giver's answer: one at a time for each asker, each for cCurseAskWait. */
class WaitingAsks
{
public:
    using Clock = std::chrono::steady_clock;

    /**
     * Keep an ask until the giver answers it or it runs out.
     *
     * @param aAskerId Player id of the asker.
     * @param aGiverId Player id of the player asked.
     * @param aKind The curse asked for.
     * @param aNow The time now.
     * @return kAsk when kept; kAlreadyAsked when the asker has an ask waiting already, which stays as it was.
     */
    CurseGiftStep Add(uint32_t aAskerId, uint32_t aGiverId, CurseGift aKind, Clock::time_point aNow) noexcept;

    /**
     * Take the ask an answer belongs to, so that it is answered only once.
     *
     * @param aAskerId Player id of the asker, as the answer names them.
     * @param aGiverId Player id of the player who answers.
     * @param aKind The curse the answer is about.
     * @param aNow The time now.
     * @return True when that ask was waiting and had not run out.
     */
    bool Take(uint32_t aAskerId, uint32_t aGiverId, CurseGift aKind, Clock::time_point aNow) noexcept;

    /**
     * Drop every ask a player made or was asked, when the player leaves.
     *
     * @param aPlayerId Player id of the player who left.
     */
    void Forget(uint32_t aPlayerId) noexcept;

private:
    struct Ask
    {
        uint32_t AskerId{};
        uint32_t GiverId{};
        CurseGift Kind{};
        Clock::time_point Until{};
    };

    /**
     * Drop the asks that ran out.
     *
     * @param aNow The time now.
     */
    void DropRunOut(Clock::time_point aNow) noexcept;

    std::vector<Ask> m_asks;
};
} // namespace CurseGiftRules
