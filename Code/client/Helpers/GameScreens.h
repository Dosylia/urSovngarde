#pragma once

/** Whether the game shows one of the screens that stand between it and the world: a loading screen or the main menu. */
namespace GameScreens
{
/**
 * Tell whether a loading screen is up.
 *
 * @return True while the game's Loading Menu is open; false when the game's interface does not exist yet.
 */
bool IsLoading() noexcept;

/**
 * Tell whether the game's main menu is open.
 *
 * @return True while the Main Menu is open; false when the game's interface does not exist yet.
 */
bool IsMainMenu() noexcept;
} // namespace GameScreens
