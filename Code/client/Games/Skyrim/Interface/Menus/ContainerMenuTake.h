#pragma once

/**
 * A take from the open container menu through the menu's own transfer, as a VR controller's take runs it.
 * Only the test rig asks for it: its keys can neither highlight nor take in the VR menu.
 */
namespace ContainerMenuTake
{
/**
 * Highlight the open container menu's row of one item and move one of it to the player, through the menu's own transfer.
 * Logs what was taken, or why nothing was. Called on the main thread.
 *
 * @param aBaseId The item's base form id; 0 takes the top row's item.
 */
void TakeItem(uint32_t aBaseId) noexcept;
} // namespace ContainerMenuTake
