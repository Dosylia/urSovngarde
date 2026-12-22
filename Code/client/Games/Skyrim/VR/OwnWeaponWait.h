#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

/**
 * How long this player's own right-hand weapon takes to reach the hand they see.
 * Measured from an equip made with the hands out, or from the start of a draw, until the weapon hangs in the seen hand.
 * Game types stay out of it, so it is tested without the game.
 */
namespace OwnWeaponWait
{
using Clock = std::chrono::steady_clock;

//! The longest wait measured; past it the weapon counts as not reaching the hand.
constexpr auto kLongest = std::chrono::seconds(10);
//! A draw is reported only when slower than this; an equip with the hands out always is.
constexpr auto kSlowDraw = std::chrono::milliseconds(1500);
//! Readings further apart than this (a menu, a load, a reconnection) end the wait under way: the time between was not watched.
constexpr auto kLongestGap = std::chrono::milliseconds(250);

/**
 * Where the hands are, from the game's weapon state.
 */
enum class Hands : uint8_t
{
    Away,
    Drawing,
    Out,
    PuttingAway,
};

/**
 * What started a wait.
 */
enum class Cause : uint8_t
{
    Equip, // a weapon equipped with the hands out
    Draw,  // a draw begun
};

/**
 * Tell where the hands are from the game's weapon state (ActorState::WeaponState).
 *
 * @param aWeaponState 0 sheathed, 1 wanting to draw, 2 drawing, 3 drawn, 4 wanting to sheathe, 5 sheathing.
 * @return Where the hands are.
 */
constexpr Hands HandsFromWeaponState(const uint32_t aWeaponState) noexcept
{
    switch (aWeaponState)
    {
    case 1:
    case 2: return Hands::Drawing;
    case 3: return Hands::Out;
    case 4:
    case 5: return Hands::PuttingAway;
    default: return Hands::Away;
    }
}

/**
 * One reading of this player.
 */
struct Reading
{
    uint32_t Weapon = 0; // the right-hand weapon's form id, 0 for none, fists, or a kind not watched
    Hands State = Hands::Away;
    bool InHand = false;   // that weapon hangs in the hand this player sees
    bool Swinging = false; // the attack state is not 0
    Clock::time_point At{};
};

/**
 * One wait that ended: the weapon reached the hand, or the longest wait passed with the hands not put away.
 */
struct Outcome
{
    uint32_t Weapon = 0;
    Cause StartedBy = Cause::Equip;
    bool Reached = false;
    int64_t Milliseconds = 0;
    uint32_t Swings = 0;   // swings begun while it waited
    uint32_t PutAways = 0; // times the hands began to be put away while it waited
};

/**
 * Follows the readings one by one and ends each wait once.
 */
class Watch
{
public:
    /**
     * Take one reading.
     *
     * @param acReading This reading.
     * @return A wait that ended with it, if one did.
     */
    std::optional<Outcome> Step(const Reading& acReading) noexcept
    {
        const bool cFollowsOn = m_hasLast && acReading.At - m_last.At <= kLongestGap;
        if (!cFollowsOn)
            m_waiting = false;
        else
            StartIfDue(acReading);
        std::optional<Outcome> ended = m_waiting ? Follow(acReading) : std::nullopt;
        m_last = acReading;
        m_hasLast = true;
        return ended;
    }

private:
    /**
     * Start a wait at a new weapon equipped with the hands out, or at the start of a draw of a weapon not yet in the hand.
     *
     * @param acReading This reading.
     */
    void StartIfDue(const Reading& acReading) noexcept
    {
        if (acReading.Weapon == 0 || acReading.InHand)
            return;
        const bool cEquippedHandsOut = acReading.Weapon != m_last.Weapon && m_last.State == Hands::Out;
        const bool cDrawBegun = m_last.State == Hands::Away && (acReading.State == Hands::Drawing || acReading.State == Hands::Out);
        // A draw the game starts by itself after such an equip belongs to the wait already under way.
        const bool cSameWait = m_waiting && m_weapon == acReading.Weapon;
        if (!cEquippedHandsOut && (!cDrawBegun || cSameWait))
            return;
        m_waiting = true;
        m_weapon = acReading.Weapon;
        m_cause = cEquippedHandsOut ? Cause::Equip : Cause::Draw;
        m_since = acReading.At;
        m_swings = 0;
        m_putAways = 0;
    }

    /**
     * Follow the wait under way: it ends when the weapon is in the hand or the longest wait passed.
     * It is dropped without an outcome when the weapon changes, or when the hands are away at the longest wait.
     * A put-away on the way is counted, not ended on: the game may sheathe and draw again after an equip.
     *
     * @param acReading This reading.
     * @return The wait, when it ended with this reading.
     */
    std::optional<Outcome> Follow(const Reading& acReading) noexcept
    {
        if (acReading.Weapon != m_weapon)
        {
            m_waiting = false;
            return std::nullopt;
        }
        CountWhatHappened(acReading);
        const auto cWaited = acReading.At - m_since;
        if (!acReading.InHand && cWaited < kLongest)
            return std::nullopt;
        m_waiting = false;
        if (!acReading.InHand && acReading.State == Hands::Away)
            return std::nullopt;
        return Outcome{m_weapon, m_cause, acReading.InHand, std::chrono::duration_cast<std::chrono::milliseconds>(cWaited).count(), m_swings, m_putAways};
    }

    /**
     * Count the swings and put-aways begun since the last reading.
     *
     * @param acReading This reading.
     */
    void CountWhatHappened(const Reading& acReading) noexcept
    {
        if (acReading.Swinging && !m_last.Swinging)
            ++m_swings;
        const bool cWasUp = m_last.State == Hands::Drawing || m_last.State == Hands::Out;
        const bool cGoingAway = acReading.State == Hands::PuttingAway || acReading.State == Hands::Away;
        if (cWasUp && cGoingAway)
            ++m_putAways;
    }

    Reading m_last{};
    bool m_hasLast = false;
    bool m_waiting = false;
    uint32_t m_weapon = 0;
    Cause m_cause = Cause::Equip;
    Clock::time_point m_since{};
    uint32_t m_swings = 0;
    uint32_t m_putAways = 0;
};

/**
 * Whether a wait is worth a log line: every equip with the hands out, and only slow or failed draws.
 *
 * @param acOutcome The wait that ended.
 * @return True when it should be logged.
 */
inline bool WorthALine(const Outcome& acOutcome) noexcept
{
    return acOutcome.StartedBy == Cause::Equip || !acOutcome.Reached || std::chrono::milliseconds(acOutcome.Milliseconds) > kSlowDraw;
}
} // namespace OwnWeaponWait
