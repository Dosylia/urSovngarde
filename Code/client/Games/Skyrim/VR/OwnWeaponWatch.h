#pragma once

#include <chrono>

struct PlayerCharacter;

/**
 * Logs how long this player's own swung weapon takes to reach the hand they see (OwnWeaponWait), after an equip with the hands out or a slow draw.
 */
namespace OwnWeaponWatch
{
/**
 * Take this player's reading for this tick and log a wait that ended.
 *
 * @param apPlayer The local player.
 * @param apRightSlotAttach The first-person attach node the right-hand weapon hangs from (WEAPON); null when not found.
 * @param aNow The time now.
 */
void Note(PlayerCharacter* apPlayer, void* apRightSlotAttach, std::chrono::steady_clock::time_point aNow) noexcept;
} // namespace OwnWeaponWatch
