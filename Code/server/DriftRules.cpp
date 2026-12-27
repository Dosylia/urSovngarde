#include "DriftRules.h"

#include <cmath>

namespace DriftRules
{
namespace
{
/**
 * Count the milliseconds between two reports.
 *
 * @param aFirst One report's time.
 * @param aSecond The other's.
 * @return The gap, whichever came first.
 */
uint64_t GapMs(const uint64_t aFirst, const uint64_t aSecond) noexcept
{
    return aFirst > aSecond ? aFirst - aSecond : aSecond - aFirst;
}

/**
 * Tell whether two reports were taken at one moment.
 *
 * @param aFirst One report's time on the server's clock.
 * @param aSecond The other's.
 * @return True when both have a time and they are within kSameMomentMs.
 */
bool AtOneMoment(const uint64_t aFirst, const uint64_t aSecond) noexcept
{
    return aFirst != 0 && aSecond != 0 && GapMs(aFirst, aSecond) <= kSameMomentMs;
}

/**
 * Tell whether a copy's health is another than its owner's.
 *
 * @param aOwner The owner's health.
 * @param aCopy The copy's.
 * @param aShare The share of the limits that applies: 1, or kEndInsideShare for an open drift.
 * @return True when they differ by more than both limits.
 */
bool HealthApart(const float aOwner, const float aCopy, const float aShare) noexcept
{
    const float cGap = std::fabs(aOwner - aCopy);
    return cGap > aShare * kHealthApartPoints && cGap > aShare * kHealthApartShare * std::fabs(aOwner);
}
} // namespace

/**
 * Work out how fast a character moved between two reports of one game.
 *
 * @param acBefore The earlier report.
 * @param acNow The later report.
 * @return Game units a second across the ground; 0 when the reports have no time between them.
 */
float SpeedBetween(const Sample& acBefore, const Sample& acNow) noexcept
{
    if (acBefore.Tick == 0 || acNow.Tick <= acBefore.Tick)
        return 0.f;
    const float cSeconds = static_cast<float>(acNow.Tick - acBefore.Tick) / 1000.f;
    return std::hypot(acNow.X - acBefore.X, acNow.Y - acBefore.Y) / cSeconds;
}

/**
 * Compare a copy with its owner's character, when both reports describe one moment.
 *
 * @param acOwner What the owner's game shows, with its speed.
 * @param acCopy What the other game shows.
 * @param aOpen Whether a drift is open for this copy: it then ends only inside kEndInsideShare of the limits.
 * @return What differs; nothing when the reports are not one moment or a sender gave no time.
 */
std::optional<Finding> Compare(const Sample& acOwner, const Sample& acCopy, const bool aOpen) noexcept
{
    if (!AtOneMoment(acOwner.Tick, acCopy.Tick))
        return std::nullopt;

    const float cShare = aOpen ? kEndInsideShare : 1.f;
    Finding finding{};
    // Across the ground only: a body's reference and its ragdoll can sit at different heights.
    finding.Distance = std::hypot(acOwner.X - acCopy.X, acOwner.Y - acCopy.Y);
    // A moving copy trails its owner by its playback delay, and by the gap between the two reports.
    const float cTrailSeconds = static_cast<float>(GapMs(acOwner.Tick, acCopy.Tick) + kPlaybackLagMs) / 1000.f;
    finding.Allowed = cShare * (kPlaceApart + acOwner.Speed * cTrailSeconds);
    if (acOwner.Dead != acCopy.Dead)
        finding.Kinds |= kLife;
    if (finding.Distance > finding.Allowed)
        finding.Kinds |= kPlace;
    // The dead have no health to compare: a body keeps whatever its last hit left.
    if (!acOwner.Dead && !acCopy.Dead && HealthApart(acOwner.Health, acCopy.Health, cShare))
        finding.Kinds |= kHealth;
    return finding;
}
} // namespace DriftRules
