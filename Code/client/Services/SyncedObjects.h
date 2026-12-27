#pragma once

#include <TiltedCore/Stl.hpp>

struct TESObjectCELL;
struct TESObjectREFR;

/**
 * Tell whether a cell is a player home: its contents are not synced, unless the server says so, as chests there are the player's own storage.
 *
 * @param apCell The cell.
 * @return True for a cell in the no-reset zone, but for one known exception.
 */
bool IsPlayerHome(const TESObjectCELL* apCell) noexcept;

/**
 * Find each loaded faction's containers for a jailed player's belongings and stolen items, which are never synced: each player's items stay apart (#700).
 *
 * @return The containers; only compared by address, never read through.
 */
TiltedPhoques::Set<const TESObjectREFR*> GetPlayerStashContainers() noexcept;

/**
 * Tell whether a door or container is synced between the games.
 *
 * @param apObject The object.
 * @param acPlayerStashContainers The stash containers (GetPlayerStashContainers).
 * @return False for a stash container and the quest chests that take the player's whole inventory.
 */
bool ShouldSyncObject(const TESObjectREFR* apObject, const TiltedPhoques::Set<const TESObjectREFR*>& acPlayerStashContainers) noexcept;

/**
 * Tell whether a reference is of a kind the party leader's scripts switch on and off for the whole party.
 *
 * @param apRef The reference.
 * @return True for markers and other statics, activators, containers, doors, trees, plants and furniture; false for a temporary reference, the mod's and DynDOLOD's own, and a trigger box.
 */
bool IsSharedSwitchKind(const TESObjectREFR* apRef) noexcept;

/**
 * Tell whether a reference is an item lying in the world, of a kind a player can pick up.
 *
 * @param apRef The reference.
 * @return True for a weapon, armour, ammunition, book, ingredient, potion, misc item, key, soul gem, scroll or light.
 */
bool IsItem(const TESObjectREFR* apRef) noexcept;
