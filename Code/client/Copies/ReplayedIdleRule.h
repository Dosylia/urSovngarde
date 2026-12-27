#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>

//! What a replayed action does to a copy's place in furniture, read from its graph event's name.
//! Pure, so the unit tests check it (Code/tests/replayed_idle.cpp).
namespace ReplayedIdleRule
{
enum class Change
{
    kNone,
    kIntoFurniture,
    kOutOfFurniture
};

//! Idles a script or a ride holds an NPC in. Its AI would not put it back, so a copy in one is not counted as in furniture.
constexpr std::array<std::string_view, 3> kHeldByScript{"idlecart", "idleboundknees", "idleexecutioner"};
//! Events that put a graph back to standing and do not say "exit", from the server's list of exits (AnimationEventLists::kExitSpecial).
constexpr std::array<std::string_view, 8> kBackToStanding{"idleforcedefaultstate", "idlereturntodefault", "returndefaultstate", "returntodefault",
                                                          "idlestop",              "idlestopinstant",     "idlemesmerizestop",  "idlewoodchopstop"};

/**
 * Read what an action does: sit its actor down, lean it on something or lay it in a bed, or take it out of that again.
 * Skyrim names these IdleChairFrontEnter, IdleTableEnterInstant, IdleRailLeanEnter..., and IdleChairExitStart, IdleFurnitureExit...
 *
 * @param aEvent The action's graph event.
 * @return Into furniture, out of it, or neither.
 */
[[nodiscard]] inline Change Read(const std::string_view aEvent) noexcept
{
    std::string event(aEvent);
    std::transform(event.begin(), event.end(), event.begin(), [](const unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });

    if (event.find("exit") != std::string::npos || std::find(kBackToStanding.begin(), kBackToStanding.end(), event) != kBackToStanding.end())
        return Change::kOutOfFurniture;

    const bool cHeldByScript = std::any_of(kHeldByScript.begin(), kHeldByScript.end(), [&event](const std::string_view aPrefix) { return event.starts_with(aPrefix); });
    if (!cHeldByScript && event.starts_with("idle") && event.find("enter") != std::string::npos)
        return Change::kIntoFurniture;

    return Change::kNone;
}
} // namespace ReplayedIdleRule
