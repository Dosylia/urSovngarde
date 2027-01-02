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
 * @return False for a form made at run time or of a plugin the server does not know, as the record would not compare; nothing is added then.
 */
bool AddGameIdNumbers(const ModSystem& acMods, const uint32_t aFormId, TiltedPhoques::Vector<int64_t>& aNumbers) noexcept
{
    const uint64_t cPacked = aFormId != 0 ? PackedGameIdOf(acMods, aFormId) : 0;
    if (cPacked == AuditKinds::PackGameId(AuditKinds::kMadeAtRunTime, AuditKinds::kMadeAtRunTime))
        return false;
    constexpr uint32_t cModShift = 32;
    aNumbers.push_back(static_cast<uint32_t>(cPacked >> cModShift));
    aNumbers.push_back(static_cast<uint32_t>(cPacked));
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
