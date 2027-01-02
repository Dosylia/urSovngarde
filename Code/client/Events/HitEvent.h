#pragma once

struct HitEvent
{
    HitEvent() = delete;
    HitEvent(uint32_t aHitterId, uint32_t aHitteeId, bool aIsBlow = true)
        : HitterId(aHitterId)
        , HitteeId(aHitteeId)
        , IsBlow(aIsBlow)
    {
    }

    uint32_t HitterId;
    uint32_t HitteeId;
    //! A hit that deals damage here; false for a spell of another player's that only touches the NPC here, as an area effect does twice a second.
    bool IsBlow;
};
