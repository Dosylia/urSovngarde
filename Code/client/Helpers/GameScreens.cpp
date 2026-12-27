#include <Helpers/GameScreens.h>

#include <Interface/UI.h>

/**
 * Tell whether a loading screen is up.
 *
 * @return True while the game's Loading Menu is open; false when the game's interface does not exist yet.
 */
bool GameScreens::IsLoading() noexcept
{
    static const BSFixedString s_loading("Loading Menu");
    const UI* pUI = UI::Get();
    return pUI && pUI->GetMenuOpen(s_loading);
}

/**
 * Tell whether the game's main menu is open.
 *
 * @return True while the Main Menu is open; false when the game's interface does not exist yet.
 */
bool GameScreens::IsMainMenu() noexcept
{
    static const BSFixedString s_mainMenu("Main Menu");
    const UI* pUI = UI::Get();
    return pUI && pUI->GetMenuOpen(s_mainMenu);
}
