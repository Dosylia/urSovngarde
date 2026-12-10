#pragma once

struct TESObjectREFR;

/**
 * The open container menu, kept in step with what our sync does to the container it shows.
 * Online the menu runs unpaused, so another player's looting changes that container while the list is on screen,
 * and the body it shows can be switched off while it is open.
 */
namespace ContainerMenuRefresh
{
/**
 * Rebuild the open container menu's item list at once when it shows this reference, as the game does on its own inventory update.
 * The list then never keeps an entry whose item was just freed, which the item preview would read.
 * Called on the main thread, right after our sync changed the reference's items.
 *
 * @param apReference The reference whose items just changed; null does nothing.
 */
void RefreshIfShowing(const TESObjectREFR* apReference) noexcept;

/**
 * Close the container menu at once when it shows this reference, as the player's own close does.
 * A copy switched off with its menu still open leaves the player able to take items whose data the game frees with the copy.
 * Only on the main thread at the start of a frame, while none of the frame's jobs run (UI::RunMessageNow); VR only.
 *
 * @param apReference The reference about to be switched off; null does nothing.
 * @return True when the menu showed it and was closed.
 */
bool CloseIfShowing(const TESObjectREFR* apReference) noexcept;
} // namespace ContainerMenuRefresh
