#pragma once

#include <functional>
#include <string>
#include <vector>

//! The game's own message box with buttons, opened by our code: a question to the player, answered with the VR pointer or the mouse.
//! The box runs unpaused (UI.cpp lets MessageBoxMenu run without pausing and keeps it visible in VR).
//! One of ours at a time; each box has a ticket, so a caller only ever closes its own. Only on the main thread.
namespace ChoiceBox
{
//! Called on the main thread with the index of the button pressed, from 0.
using Answer = std::function<void(uint32_t aButton)>;

/**
 * Open a box with a text and buttons.
 *
 * @param acText The text above the buttons.
 * @param acButtons The buttons' labels, one or two (the game's message call takes no more).
 * @param aAnswer Called once with the button pressed; never when the box is closed by Close.
 * @return The box's ticket; 0 when no box could open (one of ours is open already, the game's UI is not ready, or this is the flat build).
 */
uint64_t Show(const std::string& acText, const std::vector<std::string>& acButtons, Answer aAnswer) noexcept;

/**
 * Tell whether one of our boxes is open, waiting for its answer.
 *
 * @return True while it waits.
 */
bool IsOpen() noexcept;

/**
 * Tell whether a given box of ours is still open, waiting for its answer.
 *
 * @param aTicket The box's ticket, from Show.
 * @return True while that box waits; false once answered, closed, or lost to a loading screen.
 */
bool IsOpen(uint64_t aTicket) noexcept;

/**
 * Close a box of ours without an answer, as when its question no longer stands; another box is left alone.
 * When it is the box shown, its last button ("no") is pressed through the game, which closes it properly; its answer is not called.
 * A box of ours not shown yet (behind a game box) stays queued, and pressing it later does nothing.
 *
 * @param aTicket The box's ticket, from Show.
 */
void Close(uint64_t aTicket) noexcept;

/**
 * Press a button of our open box through the game, as the player would: for the test rig.
 * The answer comes through the game's own call to the box's callback.
 *
 * @param aButton The button's index, from 0.
 * @return False when none of ours is the box shown.
 */
bool AnswerForTest(uint32_t aButton) noexcept;
} // namespace ChoiceBox
