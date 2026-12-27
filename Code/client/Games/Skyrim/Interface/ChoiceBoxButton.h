#pragma once

#include <cstdint>

//! Which button the game's message box reports.
//! Pure, so the unit tests check it (Code/tests/trade_ask.cpp).
namespace ChoiceBoxButton
{
/**
 * The button the game's message to a box's function names: boxes made by the game's message call count their buttons from 0.
 * A value that names no button of the box counts as its last button, which is always "no" here, so nothing is ever accepted by accident.
 *
 * @param aMessage The value the game passed to the function.
 * @param aButtonCount How many buttons the box has, at least one.
 * @return The button's index, from 0.
 */
[[nodiscard]] inline uint32_t FromGameMessage(const uint32_t aMessage, const uint32_t aButtonCount) noexcept
{
    const uint32_t cLast = aButtonCount ? aButtonCount - 1 : 0;
    return aMessage > cLast ? cLast : aMessage;
}
} // namespace ChoiceBoxButton
