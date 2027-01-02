#pragma once

#include <cstdint>

/**
 * When a copy of an NPC is to stop its walk, as its legs walk while its owner's game reports it standing.
 * The owner's game sends an NPC's place all the time, but the end of its walk once, as an action the copy can miss or refuse.
 * It then walks on the spot until the next one.
 * Plain values in and out, so the unit tests check it without the game (CopyStride feeds it).
 */
namespace CopyStrideRule
{
//! An NPC its owner reports at this speed or slower, in units a second, stands.
constexpr float kOwnerStands = 2.f;
//! Feet that swing more than this against the pelvis in a window walk: those of someone standing move about 3 units.
//! A walk swings them 25 to 75, but one whose owner reports it standing has slowed down, and takes several windows for a step.
//! A copy that only shifted its weight is told for nothing, and its graph refuses the stop.
constexpr float kFeetWalk = 6.f;
//! A body that turned more than this in a window, in radians (about 10 degrees), steps round, which its feet do without a walk.
constexpr float kTurnsRound = 0.17f;
//! How many windows in a row the legs must be wrong: the owner's own end comes in the first.
constexpr uint32_t kWindowsWrong = 2;
//! How many times in a row a copy is told; one that still does not stop is left to its owner's next action.
constexpr uint32_t kMostStops = 3;

/** What a copy did over a window of time, and what its owner's game reported meanwhile. */
struct Window
{
    //! How far the feet swung against the pelvis (LegSwing).
    float FeetSpan{};
    //! The fastest the owner's reports had it going.
    float Fastest{};
    //! How far the body turned from where the window found it, in radians.
    float Turned{};
};

/**
 * Tell whether a copy walked on the spot for a whole window.
 *
 * @param acWindow The window.
 * @return True when it did.
 */
constexpr bool WalksOnTheSpot(const Window& acWindow) noexcept
{
    return acWindow.Fastest <= kOwnerStands && acWindow.Turned <= kTurnsRound && acWindow.FeetSpan > kFeetWalk;
}

/** One copy's windows, one after the other. */
class Watch
{
public:
    /**
     * Take the next window.
     *
     * @param acWindow The window.
     * @return True when the copy is to stop its walk now; false while its legs are right, were wrong too shortly, or were told often enough.
     */
    constexpr bool Take(const Window& acWindow) noexcept
    {
        if (!WalksOnTheSpot(acWindow))
        {
            m_wrong = 0;
            m_given = 0;
            return false;
        }
        if (++m_wrong < kWindowsWrong || m_given >= kMostStops)
            return false;
        m_wrong = 0;
        ++m_given;
        return true;
    }

private:
    //! The windows in a row the legs were wrong, since they became so or since the last stop.
    uint32_t m_wrong{};
    uint32_t m_given{};
};
} // namespace CopyStrideRule
