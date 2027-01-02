#pragma once

#include <Structs/AuditRecord.h>

struct ModSystem;

/**
 * Add a form's GameId, as the server knows it, to an audit record's numbers: its mod, then its base.
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param aFormId The form id in this game; 0 for none, added as two zeros.
 * @param aNumbers Where the mod and base go.
 * @return False for a form made at run time or of a plugin the server does not know, as the record would not compare; nothing is added then.
 */
bool AddGameIdNumbers(const ModSystem& acMods, uint32_t aFormId, TiltedPhoques::Vector<int64_t>& aNumbers) noexcept;

/**
 * Find a form's GameId, as the server knows it, packed; a form made at run time, or of a plugin the server does not know, counts as one unknown form (AuditKinds::kMadeAtRunTime).
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param aFormId The form id in this game.
 * @return The packed GameId.
 */
uint64_t PackedGameIdOf(const ModSystem& acMods, uint32_t aFormId) noexcept;
