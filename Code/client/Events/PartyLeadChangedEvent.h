#pragma once

/**
 * The party's lead has passed to another player while this one stays in the party.
 */
struct PartyLeadChangedEvent
{
    bool IsLeader{}; // whether it is this player who leads now
};
