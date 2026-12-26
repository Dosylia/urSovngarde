#pragma once

#include <cstdint>

//! Where a piece of a puzzle stands, as it travels in messages: a pillar or a ring has three positions, a lock and a gate two.
namespace TurningPiecePosition
{
constexpr uint8_t kFirst = 1;
constexpr uint8_t kLast = 3;

/**
 * Check if a number is a position a piece can stand in.
 *
 * @param aPosition The number.
 * @return True for 1 to 3.
 */
constexpr bool IsValid(const uint8_t aPosition) noexcept
{
    return aPosition >= kFirst && aPosition <= kLast;
}
} // namespace TurningPiecePosition
