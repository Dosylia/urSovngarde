#include <TiltedOnlinePCH.h>

#include <Audit/ShownLook.h>
#include <Audit/GameIdNumbers.h>

#include <AuditKinds.h>
#include <Actor.h>
#include <Forms/TESNPC.h>
#include <Forms/TESRace.h>
#include <Games/Skyrim/NetImmerse/NiRead.h>
#include <Games/Skyrim/NetImmerse/NiTransform.h>

#include <cmath>

namespace
{
/**
 * Start a record of an actor's look with the race it has now.
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param apActor The actor.
 * @param aServerId Its server id.
 * @param aKind The record's kind.
 * @return The record; nothing when the actor has no race, or one the server does not know.
 */
std::optional<AuditRecord> StartWithRace(const ModSystem& acMods, const Actor* apActor, const uint32_t aServerId, const uint16_t aKind) noexcept
{
    AuditRecord record{aKind, aServerId, 0, 0, {}};
    if (!apActor->race || !AddGameIdNumbers(acMods, apActor->race->formID, record.Numbers))
        return std::nullopt;
    return record;
}
} // namespace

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
void AddNpc(const ModSystem& acMods, Actor* apNpc, const uint32_t aServerId, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    void* pBody = apNpc->GetNiNode();
    auto record = StartWithRace(acMods, apNpc, aServerId, AuditKinds::kNpcLook);
    if (!pBody || !record)
        return;
    const float cScale = NiRead::At<NiTransform>(pBody, NiLayout::kWorldOffset).scale;
    record->Numbers.push_back(std::lround(cScale * AuditKinds::kScaleParts));
    aRecords.push_back(std::move(*record));
}

/**
 * Add a player character's race and sex (AuditKinds::kPlayerLook); its size is told by its body's points (BodyAudit).
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param apPlayer The player character, or its copy.
 * @param aServerId Its server id.
 * @param aRecords The report's records.
 */
void AddPlayer(const ModSystem& acMods, Actor* apPlayer, const uint32_t aServerId, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    const TESNPC* pBase = Cast<TESNPC>(apPlayer->baseForm);
    auto record = StartWithRace(acMods, apPlayer, aServerId, AuditKinds::kPlayerLook);
    if (!pBase || !record)
        return;
    record->Numbers.push_back(pBase->actorData.IsFemale() ? 1 : 0);
    aRecords.push_back(std::move(*record));
}
} // namespace ShownLook
