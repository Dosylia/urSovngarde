#pragma once

#include <cstdint>

/**
 * Where the game's main loop is: WinMain, which the launcher starts, Main::Update, which the loop calls once a frame, and that one call.
 * Flat Skyrim (1.7.104) runs the loop inside WinMain itself; Skyrim VR runs it in a function of its own that WinMain calls.
 */
namespace MainLoop
{
/**
 * Find the game's WinMain, which the launcher starts in place of the game's own entry.
 *
 * @return Its address, or null when the game's address library lacks it.
 */
void* FindWinMain() noexcept;

/**
 * Find Main::Update, the game's update of one frame.
 *
 * @return Its address, or null when the game's address library lacks it.
 */
void* FindMainUpdate() noexcept;

/**
 * Find the main loop's call to Main::Update, the only one in the game.
 *
 * @return The call's first byte, or null when the address it sits in is not known.
 */
uint8_t* FindMainUpdateCall() noexcept;
} // namespace MainLoop
