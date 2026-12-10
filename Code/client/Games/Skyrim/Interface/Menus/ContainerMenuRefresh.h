#pragma once

struct TESObjectREFR;

/**
 * The open container menu's item list, kept in step with items our sync takes out of or puts into the container it shows.
 * Online the menu runs unpaused, so another player's looting changes that container while the list is on screen.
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
} // namespace ContainerMenuRefresh
