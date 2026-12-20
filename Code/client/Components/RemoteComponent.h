#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/Inventory.h>

#include <chrono>

struct RemoteComponent
{
    RemoteComponent(uint32_t aId, uint32_t aRefId, uint32_t aOwnershipEpoch) noexcept
        : Id(aId)
        , CachedRefId(aRefId)
        , OwnershipEpoch(aOwnershipEpoch)
    {
    }

    uint32_t Id;
    uint32_t CachedRefId;
    uint32_t OwnershipEpoch;
    //! The base form of the copy this client made for this character, or 0.
    //! The game reuses a deleted copy's form id; a changed base means CachedRefId now names another actor.
    //! See CharacterService::RunSpawnUpdates.
    uint32_t CachedBaseId{};
    //! The owner's game has said this actor is dead: it came dead, or its death arrived (the death message, or the server's spawn data).
    //! A copy can die here alone; its corpse is then not placed where its owner has the living actor (InterpolationSystem::Update).
    //! A health broadcast that kills the copy does not count: the copy's health can be lower than the owner's.
    bool DeadAtOwner{};
    //! The party leader's game still has to claim it: once it has its 3D, is near this player and is not on a ride (CharacterService::RunLeaderClaims).
    bool ClaimWhenNear{};
    //! When that claim last found it riding, or drawing a cart (RiderClaimRule); the claim waits until that ended a while ago.
    std::chrono::steady_clock::time_point LastRodeAt{};
};
