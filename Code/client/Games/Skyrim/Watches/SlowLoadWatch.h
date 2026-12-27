#pragma once

/**
 * TEMPORARY: finds out what holds the game up when models stop loading while it plays on.
 * The player's weapon is then in no hand, and characters stay unseen, for up to 20 s, with nothing wrong in any log.
 * When this player's weapon or a character close by has waited 5 s, every thread is logged with where it is (FreezeWatchdog::AskForThreads).
 */
namespace SlowLoadWatch
{
/**
 * Look at what waits for its model, twice a second; between frames on the main thread, from the main loop.
 */
void Update() noexcept;
} // namespace SlowLoadWatch
