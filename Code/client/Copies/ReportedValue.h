#pragma once

#include <optional>

struct Actor;
struct InterpolationComponent;

/**
 * Reads single animation values out of what an NPC's owner last reported of it.
 * The copy's own graph cannot be asked: the same values are written into it from those reports.
 */
namespace ReportedValue
{
/**
 * Read a boolean of the newest report.
 *
 * @param apCopy The copy.
 * @param acInterpolation What its owner's game reports of it.
 * @param acpName The value's name in the graph, as a literal.
 * @return Its value; nothing when there is no report, or this graph's reports do not have it in every game.
 */
std::optional<bool> Boolean(Actor* apCopy, const InterpolationComponent& acInterpolation, const char* acpName) noexcept;
} // namespace ReportedValue
