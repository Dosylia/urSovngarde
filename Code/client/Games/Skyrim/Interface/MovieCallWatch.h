#pragma once

// TEMPORARY (T-241): this whole file is a diagnostic, removed once T-241's cause is known.

/**
 * TEMPORARY (T-241): follows the calls into the menus' Flash movies (Scaleform's GFxValue::Invoke) and the handling of
 * the UI's message queue, and logs when two threads are in the same movie at once, or one in a movie while another
 * handles the queue. VR only; its hooks are put in by MovieCallWatch.cpp itself.
 */
namespace MovieCallWatch
{
/**
 * TEMPORARY (T-241): log the movie a menu opened unpaused runs, so the watch's lines can be matched to that menu.
 *
 * @param acpMenuName The menu's name as the game knows it, such as "InventoryMenu"; null is logged as "?".
 * @param apMovie The menu's movie (IMenu::uiMovie); null when it has none.
 */
void LogMenuMovie(const char* acpMenuName, const void* apMovie) noexcept;
} // namespace MovieCallWatch
