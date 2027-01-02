#pragma once

#include <Structs/AuditRecord.h>

#include <cstdint>

struct Actor;
struct ModSystem;

/**
 * What an actor looks like in this game, for the sync audit: its race now, and an NPC's size or a player's sex.
 * Used between frames on the main thread only: in a frame the game's jobs change bodies.
 */
namespace ShownLook
{
/**
 * Add an NPC's race and the size its body is drawn at (AuditKinds::kNpcLook); nothing when it has no race the server knows or no 3D.
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param apNpc The NPC.
 * @param aServerId Its server id.
 * @param aRecords The report's records.
 */
void AddNpc(const ModSystem& acMods, Actor* apNpc, uint32_t aServerId, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept;

/**
 * Add a player character's race and sex (AuditKinds::kPlayerLook); its size is told by its body's points (BodyAudit).
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param apPlayer The player character, or its copy.
 * @param aServerId Its server id.
 * @param aRecords The report's records.
 */
void AddPlayer(const ModSystem& acMods, Actor* apPlayer, uint32_t aServerId, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept;
} // namespace ShownLook
