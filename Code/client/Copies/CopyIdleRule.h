#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

/**
 * When a copy of an NPC is to get up, as its body sits, lies or kneels while its owner's game has it on its feet.
 * Only the body tells: the copy's own animation values are written over with its owner's, so they always agree.
 * Plain values in and out, so the unit tests check it without the game (CopyIdle feeds it).
 */
namespace CopyIdleRule
{
//! Hips lower over the lower foot than this part of the leg's length are those of a body that sits, kneels or lies; a stance with bent knees stays over it.
constexpr float kHipsLow = 0.7f;
//! How many of the owner's reports in a row, one reading apart, must have the NPC up: its own way up reaches the copy sooner.
constexpr uint32_t kReportsWrong = 6;
//! How many times in a row a copy is told to get up; one that still does not is left to its owner's next action.
constexpr uint32_t kMostOrders = 3;

//! The values of a report that each say why the body of an NPC may be low, by their names in the graph of people.
constexpr std::array<const char*, 9> kLowOnPurpose{"bAnimationDriven", "bIdlePlaying", "isInFurniture", "IsSneaking", "IsBleedingOut", "bIsSynced", "IsStaggering", "bIsRiding", "bInJumpState"};

/**
 * Tell whether a body sits, kneels or lies, whatever its size.
 *
 * @param aHipsOverFoot How high its hips are over the lower foot.
 * @param aLegLength How long its leg is, from the hip over the knee to the foot.
 * @return True when it does; false for a leg without length.
 */
constexpr bool IsBodyLow(const float aHipsOverFoot, const float aLegLength) noexcept
{
    return aLegLength > 0.f && aHipsOverFoot < aLegLength * kHipsLow;
}

/** One copy's readings, one after the other. */
class Watch
{
public:
    /**
     * Take the next reading.
     *
     * @param aCopyIsLow True when the copy's body sits, kneels or lies.
     * @param aOwnerIsUp True when its owner's newest report has it on its feet.
     * @param aReportTick That report's tick; a report read before says nothing new.
     * @return Which order to get up this is, from 1, when the copy is to be told now; 0 otherwise.
     */
    constexpr uint32_t Take(const bool aCopyIsLow, const bool aOwnerIsUp, const uint64_t aReportTick) noexcept
    {
        if (!aCopyIsLow || !aOwnerIsUp)
        {
            *this = {};
            return 0;
        }
        if (aReportTick <= m_lastTick)
            return 0;
        m_lastTick = aReportTick;
        if (++m_wrong < kReportsWrong || m_given >= kMostOrders)
            return 0;
        m_wrong = 0;
        return ++m_given;
    }

private:
    uint64_t m_lastTick{};
    //! The reports in a row that had the NPC up, since the copy was last told.
    uint32_t m_wrong{};
    uint32_t m_given{};
};
} // namespace CopyIdleRule
