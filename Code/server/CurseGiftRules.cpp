#include "CurseGiftRules.h"

#include <algorithm>

namespace CurseGiftRules
{
/**
 * Decide whether an ask may go on to the giver.
 *
 * @param acCheck What the server knows about the ask.
 * @return kAsk when it goes on; otherwise the step that tells the asker why not (kTurnedOff, kNotAvailable or kTooFar).
 */
CurseGiftStep CheckAsk(const AskCheck& acCheck) noexcept
{
    if (!acCheck.Enabled)
        return CurseGiftStep::kTurnedOff;
    if (acCheck.AskerId == acCheck.GiverId || !acCheck.GiverHere || acCheck.Kind >= CurseGift::kCount)
        return CurseGiftStep::kNotAvailable;
    // Written so that a distance that is not a number counts as too far.
    if (!acCheck.PlacesKnown || !acCheck.SamePlace || !(acCheck.Distance <= cReachUnits))
        return CurseGiftStep::kTooFar;
    return CurseGiftStep::kAsk;
}

/**
 * Tell whether a giver's answer is one the server passes on.
 *
 * @param aStep The step the giver's game sent.
 * @return True for kAccepted, kDeclined and kCannotGive.
 */
bool IsAnswer(const CurseGiftStep aStep) noexcept
{
    return aStep == CurseGiftStep::kAccepted || aStep == CurseGiftStep::kDeclined || aStep == CurseGiftStep::kCannotGive;
}

/**
 * Keep an ask until the giver answers it or it runs out.
 *
 * @param aAskerId Player id of the asker.
 * @param aGiverId Player id of the player asked.
 * @param aKind The curse asked for.
 * @param aNow The time now.
 * @return kAsk when kept; kAlreadyAsked when the asker has an ask waiting already, which stays as it was.
 */
CurseGiftStep WaitingAsks::Add(const uint32_t aAskerId, const uint32_t aGiverId, const CurseGift aKind, const Clock::time_point aNow) noexcept
{
    DropRunOut(aNow);
    const bool cWaiting = std::any_of(m_asks.begin(), m_asks.end(), [aAskerId](const Ask& acAsk) { return acAsk.AskerId == aAskerId; });
    if (cWaiting)
        return CurseGiftStep::kAlreadyAsked;

    m_asks.push_back({aAskerId, aGiverId, aKind, aNow + cCurseAskWait});
    return CurseGiftStep::kAsk;
}

/**
 * Take the ask an answer belongs to, so that it is answered only once.
 *
 * @param aAskerId Player id of the asker, as the answer names them.
 * @param aGiverId Player id of the player who answers.
 * @param aKind The curse the answer is about.
 * @param aNow The time now.
 * @return True when that ask was waiting and had not run out.
 */
bool WaitingAsks::Take(const uint32_t aAskerId, const uint32_t aGiverId, const CurseGift aKind, const Clock::time_point aNow) noexcept
{
    DropRunOut(aNow);
    const auto cAsk = std::find_if(m_asks.begin(), m_asks.end(), [&](const Ask& acAsk) { return acAsk.AskerId == aAskerId && acAsk.GiverId == aGiverId && acAsk.Kind == aKind; });
    if (cAsk == m_asks.end())
        return false;

    m_asks.erase(cAsk);
    return true;
}

/**
 * Drop every ask a player made or was asked, when the player leaves.
 *
 * @param aPlayerId Player id of the player who left.
 */
void WaitingAsks::Forget(const uint32_t aPlayerId) noexcept
{
    std::erase_if(m_asks, [aPlayerId](const Ask& acAsk) { return acAsk.AskerId == aPlayerId || acAsk.GiverId == aPlayerId; });
}

/**
 * Drop the asks that ran out.
 *
 * @param aNow The time now.
 */
void WaitingAsks::DropRunOut(const Clock::time_point aNow) noexcept
{
    std::erase_if(m_asks, [aNow](const Ask& acAsk) { return aNow > acAsk.Until; });
}
} // namespace CurseGiftRules
