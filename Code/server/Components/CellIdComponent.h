#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/GridCellCoords.h>

struct CellIdComponent
{
    CellIdComponent() {}

    CellIdComponent(GameId aCellId)
        : Cell(aCellId)
    {
    }

    CellIdComponent(GameId aCellId, GameId aWorldSpaceId, GridCellCoords aCenterCoords)
        : Cell(aCellId)
        , WorldSpaceId(aWorldSpaceId)
        , CenterCoords(aCenterCoords)
    {
    }

    bool operator==(const CellIdComponent& acRhs) const noexcept { return Cell == acRhs.Cell; }

    bool operator!=(const CellIdComponent& acRhs) const noexcept { return !operator==(acRhs); }

    operator bool() const noexcept { return *this != CellIdComponent{}; }

    bool IsInInteriorCell() const noexcept { return !WorldSpaceId; }

    bool IsInRange(const CellIdComponent& acRhs, bool aIsDragon) const noexcept
    {
        if (IsInInteriorCell())
            return Cell == acRhs.Cell;

        if (WorldSpaceId != acRhs.WorldSpaceId)
            return false;

        return GridCellCoords::IsCellInGridCell(acRhs.CenterCoords, CenterCoords, aIsDragon);
    }

    /**
     * Check whether getting from one place to another took a load door or a teleport: another interior, another world, or in or out of one.
     * A walk from cell to cell outdoors stays in its world.
     *
     * @param acRhs The other place.
     * @return True when both places are known and nobody walks from one to the other.
     */
    bool IsApartFrom(const CellIdComponent& acRhs) const noexcept
    {
        if (!Cell || !acRhs.Cell)
            return false;

        return IsInInteriorCell() ? Cell != acRhs.Cell : WorldSpaceId != acRhs.WorldSpaceId;
    }

    GameId Cell{};
    GameId WorldSpaceId{};
    GridCellCoords CenterCoords{};
};
