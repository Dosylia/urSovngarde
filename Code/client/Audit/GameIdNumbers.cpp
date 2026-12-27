#include <TiltedOnlinePCH.h>

#include <Audit/GameIdNumbers.h>

#include <Systems/ModSystem.h>
#include <AuditKinds.h>

/**
 * Add a form's GameId, as the server knows it, to an audit record's numbers: its mod, then its base.
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param aFormId The form id in this game; 0 for none, added as two zeros.
 * @param aNumbers Where the mod and base go.
 * @return False when the form's mod is unknown to the server, so the record would not compare; nothing is added then.
 */
bool AddGameIdNumbers(const ModSystem& acMods, const uint32_t aFormId, TiltedPhoques::Vector<int64_t>& aNumbers) noexcept
{
    uint32_t modId = 0;
    uint32_t baseId = 0;
    if (aFormId != 0 && !acMods.GetServerModId(aFormId, modId, baseId))
        return false;
    aNumbers.push_back(modId);
    aNumbers.push_back(baseId);
    return true;
}

/**
 * Find a form's GameId, as the server knows it, packed; a form made at run time, or of a plugin the server does not know, counts as one unknown form (AuditKinds::kMadeAtRunTime).
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param aFormId The form id in this game.
 * @return The packed GameId.
 */
uint64_t PackedGameIdOf(const ModSystem& acMods, const uint32_t aFormId) noexcept
{
    uint32_t modId = 0;
    uint32_t baseId = 0;
    // For a form made at run time the lookup answers no mod and this game's own number, and mod 0, the game's master, for a plugin the server does not know.
    constexpr uint32_t cPluginShift = 24;
    const bool cFromMaster = aFormId >> cPluginShift == 0;
    const bool cKnown = acMods.GetServerModId(aFormId, modId, baseId) && modId != AuditKinds::kMadeAtRunTime && (modId != 0 || cFromMaster);
    if (!cKnown)
        modId = baseId = AuditKinds::kMadeAtRunTime;
    return AuditKinds::PackGameId(modId, baseId);
}
