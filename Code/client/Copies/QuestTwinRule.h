#pragma once

#include <cstdint>

//! Which game keeps a quest's created actor when two games each made their own for the same quest alias.
//! Pure, so the unit tests check it (Code/tests/quest_twins.cpp).
namespace QuestTwinRule
{
//! What this game knows when it holds its own actor for an alias and sees another game's actor for the same alias.
struct Seen
{
    //! This player is in a party.
    bool InParty{};
    //! This player leads it.
    bool IsLeader{};
    //! The party leader's player id.
    uint32_t LeaderId{};
    //! The player whose game made the other actor.
    uint32_t MadeBy{};
};

/**
 * Whether this game's own actor gives way to the other one: only a party member's, and only to the leader's.
 * The leader's game runs the quest that the others follow, so its actor is the one its scenes wait on.
 * Two members never give way to each other, so an alias always keeps at least one actor.
 *
 * @param acSeen What this game knows.
 * @return True when this game's own actor is to be hidden behind the leader's.
 */
[[nodiscard]] inline bool GivesWay(const Seen& acSeen) noexcept
{
    return acSeen.InParty && !acSeen.IsLeader && acSeen.MadeBy != 0 && acSeen.MadeBy == acSeen.LeaderId;
}
} // namespace QuestTwinRule
