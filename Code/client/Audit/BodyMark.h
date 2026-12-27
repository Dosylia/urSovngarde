#pragma once

#include <AuditKinds.h>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

/**
 * A body's joints at an exact moment, from the two readings around it: plain values, so the unit tests check them without the game.
 */
namespace BodyMark
{
/** The joints read, in their order; the server knows them by these numbers (AuditKinds::BodyPointKey). */
enum Joint : size_t
{
    kNeck,
    kLeftHand,
    kRightHand,
    kHips,
    kLeftFoot,
    kRightFoot,
    kJointCount
};

//! Where each joint is in the world.
using Joints = std::array<glm::vec3, kJointCount>;

/** One reading of a body. */
struct Frame
{
    //! The moment it shows, on the server's clock, in milliseconds.
    double Tick{};
    BodyMark::Joints Joints{};
    //! How each joint moves, in game units a second; told only at a mark (AtMark).
    BodyMark::Joints Velocities{};
};

//! Readings this close to a mark are kept; two farther apart than this say nothing of the moment between them.
constexpr double kNearMarkMs = 100.0;
//! A joint that moved this far between two readings was teleported, not moved.
constexpr float kTeleportUnits = 100.f;

/**
 * Tell whether a moment is close enough to a mark that its reading may be one of the two around it.
 *
 * @param aTick The moment, on the server's clock.
 * @return True within kNearMarkMs of a mark.
 */
inline bool IsNearMark(const double aTick) noexcept
{
    if (aTick <= 0.0)
        return false;
    const double cIntoMark = std::fmod(aTick, static_cast<double>(AuditKinds::kReportEveryMs));
    return cIntoMark <= kNearMarkMs || cIntoMark >= AuditKinds::kReportEveryMs - kNearMarkMs;
}

/**
 * Find a body's joints at the mark between two readings, each joint on the straight line between them, and how each moves.
 *
 * @param acBefore The reading before.
 * @param acAfter The reading after.
 * @return The body at the mark; none when no mark lies between them, they are too far apart, or the body was teleported.
 */
inline std::optional<Frame> AtMark(const Frame& acBefore, const Frame& acAfter) noexcept
{
    const double cApart = acAfter.Tick - acBefore.Tick;
    const double cMark = std::floor(acAfter.Tick / AuditKinds::kReportEveryMs) * AuditKinds::kReportEveryMs;
    if (cApart <= 0.0 || cApart > kNearMarkMs || acBefore.Tick >= cMark)
        return std::nullopt;
    const auto cPart = static_cast<float>((cMark - acBefore.Tick) / cApart);
    Frame atMark{cMark, {}, {}};
    for (size_t i = 0; i < kJointCount; ++i)
    {
        const glm::vec3 cMoved = acAfter.Joints[i] - acBefore.Joints[i];
        if (glm::length(cMoved) > kTeleportUnits)
            return std::nullopt;
        atMark.Joints[i] = acBefore.Joints[i] + cMoved * cPart;
        atMark.Velocities[i] = cMoved * static_cast<float>(1000.0 / cApart);
    }
    return atMark;
}
} // namespace BodyMark
