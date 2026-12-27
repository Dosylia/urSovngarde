#pragma once

#include <cstdint>

//! Where a piece of a puzzle (a pillar or its gate, a claw door's ring or lock) stands for everyone, and whose game says so.
struct TurningPieceRecord
{
    uint8_t Position{}; // 1 to 3
    uint32_t SetBy{};   // the number of the player whose game set it; players are numbered as they join, and get a new one when they come back
    bool Used{};        // it was used in this session, and not only found so

    /**
     * Check if the piece as found by a player coming in counts instead of this record.
     * What was done in this session stays, unless the player who did it is alone there and loaded an older save.
     * Otherwise the player who joined first has it right, so a later one's save never changes that player's puzzle.
     *
     * @param aPlayer The number of the player coming in.
     * @param aOthersHere Whether another player has that place loaded.
     * @return True when that player's game counts from now on.
     */
    [[nodiscard]] constexpr bool GivesWayTo(const uint32_t aPlayer, const bool aOthersHere) const noexcept
    {
        return Used ? aPlayer == SetBy && !aOthersHere : aPlayer <= SetBy;
    }
};
