#pragma once

#include <Structs/AuditRecord.h>

#include <cstdint>

struct Actor;
struct ModSystem;

/**
 * What an actor wears and carries on its body in this game, for the sync audit: what the game says it wears, and what its body really shows.
 * Used between frames on the main thread only: in a frame the game's jobs change bodies and inventories.
 */
namespace ShownGear
{
/**
 * Add what an actor wears, and which of those pieces its body shows, as two records; nothing when its inventory was never made.
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param apActor The actor.
 * @param aServerId Its server id.
 * @param aWornKind The kind of the first record: how many pieces, a fingerprint of which, and as many of the pieces as it holds.
 * @param aShownKind The kind of the second: the slots that show one, and a fingerprint of those.
 * @param aRecords The report's records.
 */
void AddWornAndShown(const ModSystem& acMods, Actor* apActor, uint32_t aServerId, uint16_t aWornKind, uint16_t aShownKind, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept;

/**
 * Find the weapon whose model hangs on an actor's body, in its hand or its sheath.
 * What the game has equipped can differ: a copy's weapon can hang in its sheath while none is equipped, and the other way round.
 *
 * @param apActor The actor.
 * @return The weapon's form id; 0 for none.
 */
uint32_t WeaponShownOn(Actor* apActor) noexcept;
} // namespace ShownGear
