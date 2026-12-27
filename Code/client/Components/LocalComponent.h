#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/ActionEvent.h>

#include <chrono>
#include <optional>

struct LocalComponent
{
    LocalComponent(uint32_t aId, uint32_t aOwnershipEpoch) noexcept
        : Id(aId)
        , OwnershipEpoch(aOwnershipEpoch)
    {
    }

    uint32_t Id;
    uint32_t OwnershipEpoch;
    ActionEvent CurrentAction;
    bool IsDead = false;
    bool IsWeaponDrawn = false;
    // Whether the last draw or sheathe sent said its weapon would be out, and when; none once the weapon's state was told after it (InventoryService::RunWeaponStateUpdates).
    std::optional<bool> DrawnByLastAction{};
    std::chrono::steady_clock::time_point LastDrawActionAt{};
};
