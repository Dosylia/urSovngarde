#pragma once

#include <optional>
#include <string_view>
#include <utility>

/**
 * The game's actions that draw or sheathe a weapon, one list for the client and the server.
 */
namespace WeaponDrawEvents
{
//! Each action's event, and whether it draws (true) or sheathes (false).
constexpr std::pair<std::string_view, bool> kEvents[] = {{"WeapEquip", true},     {"WeapSoloEquip", true}, {"WeapForceEquip", true},
                                                         {"WeapEquip_Out", true}, {"WeapUnEquip", false},  {"Unequip", false}};

/**
 * Tell whether an action draws or sheathes a weapon.
 *
 * @param acEventName The action's event.
 * @return True when it draws, false when it sheathes; none for any other action.
 */
constexpr std::optional<bool> DrawsWeapon(const std::string_view acEventName) noexcept
{
    for (const auto& [cEvent, cDraws] : kEvents)
        if (cEvent == acEventName)
            return cDraws;
    return std::nullopt;
}
} // namespace WeaponDrawEvents
