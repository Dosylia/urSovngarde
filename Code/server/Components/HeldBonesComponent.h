#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/VRPose.h>

//! The bones of an NPC in the hand of a player whose game does not run it, as that player's game last sent them (CharacterService::RelayHeldBones).
struct HeldBonesComponent
{
    //! The holder's game sends about 30 times a second: after this long without news the hand is gone.
    static constexpr std::chrono::milliseconds kFresh{300};

    bool IsFresh(const std::chrono::steady_clock::time_point aNow) const noexcept { return aNow - CameAt < kFresh; }

    uint32_t HolderId{};
    uint64_t Tick{}; // the holder's tick of these bones
    std::chrono::steady_clock::time_point CameAt{};
    VRPose Pose{};
};
