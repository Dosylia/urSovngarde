#include <TiltedOnlinePCH.h>

#include <Audit/WorldAudit.h>

#include <AuditKinds.h>
#include <World.h>
#include <PlayerCharacter.h>
#include <Services/QuestService.h>
#include <Services/SyncedObjects.h>
#include <Services/ObjectService.h>
#include <Services/TurningPieceService.h>
#include <Services/DroppedItemService.h>
#include <Audit/GameIdNumbers.h>
#include <Helpers/GameScreens.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraCount.h>
#include <Forms/TESObjectCELL.h>
#include <Games/Misc/Lock.h>

#include <algorithm>
#include <map>

namespace
{
/**
 * Tell whether a door is moving, so its state is between two and is not compared.
 *
 * @param aState The door's state.
 * @return True while it opens or closes.
 */
bool IsMoving(const TESObjectREFR::OpenState aState) noexcept
{
    return aState == TESObjectREFR::kOpening || aState == TESObjectREFR::kClosing;
}

/**
 * Make a fingerprint of things and how many of each, whatever order and however split they were found in: a stack of five and five single ones are alike.
 *
 * @param acCounts Each thing's packed GameId and how many, a thing possibly more than once.
 * @return How many kinds of thing, and the fingerprint.
 */
std::pair<int64_t, uint64_t> FingerprintOfCounts(const std::vector<std::pair<uint64_t, int64_t>>& acCounts) noexcept
{
    std::map<uint64_t, int64_t> totals;
    for (const auto& [cThing, cCount] : acCounts)
        totals[cThing] += cCount;
    std::vector<uint64_t> thingsAndCounts;
    for (const auto& [cThing, cCount] : totals)
    {
        thingsAndCounts.push_back(cThing);
        thingsAndCounts.push_back(static_cast<uint64_t>(cCount));
    }
    return {static_cast<int64_t>(totals.size()), AuditKinds::FingerprintOfList(thingsAndCounts)};
}

/**
 * Tell whether an item lying here is one both games should show: placed by a plugin, or a drop the server shares.
 * Each game drops some items on its own (an NPC's torch at a fight, a dying NPC's weapon), and a light source stands in every cell, so neither counts.
 * An item a quest holds in an alias is the player's own, as quest items stay per player.
 *
 * @param apItem The item's reference.
 * @param acDrops The service that knows the shared drops.
 * @return True when it counts.
 */
bool IsSharedLyingItem(const TESObjectREFR* apItem, const DroppedItemService& acDrops) noexcept
{
    if (apItem->baseForm->formType == FormType::Light || apItem->extraData.Contains(ExtraDataType::AliasInstanceArray))
        return false;
    return !apItem->IsTemporary() || acDrops.IsShared(apItem->formID);
}

/**
 * Read how many items a reference lying in the world stands for: a dropped stack is one reference.
 *
 * @param apItem The item's reference.
 * @return Its count; 1 without a count of its own.
 */
int64_t CountOf(const TESObjectREFR* apItem) noexcept
{
    const auto* pCount = static_cast<const ExtraCount*>(apItem->extraData.GetByType(ExtraDataType::Count));
    return pCount && pCount->count > 0 ? pCount->count : 1;
}
} // namespace

/**
 * Keep the world, to read the server's ids of the objects at each report.
 *
 * @param aWorld The client's world.
 */
WorldAudit::WorldAudit(World& aWorld) noexcept
    : m_world(aWorld)
{
}

/**
 * Add the doors', containers' and puzzle pieces' states of the player's cell, what is switched off and lying there, and the civil war's holds and objectives.
 *
 * @param aRecords The report's records.
 */
void WorldAudit::Collect(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    // A load replaces the cell and its objects.
    if (GameScreens::IsLoading() || GameScreens::IsMainMenu())
        return;
    AddCellObjects(aRecords);
    AddPuzzlePieces(aRecords);
    AddWar(aRecords);
}

/**
 * Add the doors and containers of the cell the player is in, and what is switched off and lying there.
 *
 * @param aRecords The report's records.
 */
void WorldAudit::AddCellObjects(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const TESObjectCELL* pCell = pPlayer ? pPlayer->parentCell : nullptr;
    if (!pCell || !pCell->IsAttached())
        return;
    if (!m_world.GetServerSettings().SyncPlayerHomes && IsPlayerHome(pCell))
        return;
    const TiltedPhoques::Set<const TESObjectREFR*> cStashes = GetPlayerStashContainers();
    for (TESObjectREFR* pObject : pCell->GetRefsByFormTypes({FormType::Door, FormType::Container}))
    {
        if (!IsAudited(pObject, cStashes))
            continue;
        uint32_t modId = 0;
        uint32_t baseId = 0;
        if (!m_world.GetModSystem().GetServerModId(pObject->formID, modId, baseId))
            continue;
        const uint64_t cObject = AuditKinds::PackGameId(modId, baseId);
        AddLock(pObject, cObject, aRecords);
        if (pObject->baseForm->formType != FormType::Door)
            AddContents(pObject, cObject, aRecords);
        // A door this game's script moved while it does not lead stays where the script put it, on purpose.
        else if (!m_world.ctx().at<ObjectService>().IsDoorMovedHere(pObject->formID))
            AddDoorOpen(pObject, cObject, aRecords);
    }
    AddSwitchedOffAndLying(*pCell, aRecords);
}

/**
 * Add which of the cell's references the leader's scripts switch for the party are switched off, and the items lying in it.
 *
 * @param acCell The player's cell.
 * @param aRecords The report's records.
 */
void WorldAudit::AddSwitchedOffAndLying(const TESObjectCELL& acCell, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    uint32_t modId = 0;
    uint32_t baseId = 0;
    if (!m_world.GetModSystem().GetServerModId(acCell.formID, modId, baseId))
        return;
    const uint64_t cCell = AuditKinds::PackGameId(modId, baseId);
    const DroppedItemService& cDrops = m_world.ctx().at<DroppedItemService>();
    std::vector<std::pair<uint64_t, int64_t>> switchedOff;
    std::vector<std::pair<uint64_t, int64_t>> lying;
    for (TESObjectREFR* pRef : acCell.GetRefs())
    {
        if (pRef->IsDeleted())
            continue;
        if (pRef->IsDisabled())
        {
            if (IsSharedSwitchKind(pRef))
                switchedOff.emplace_back(PackedGameIdOf(m_world.GetModSystem(), pRef->formID), 1);
            continue;
        }
        // A dropped item is a reference of this game only: it is known by what it is, not by its id.
        if (IsItem(pRef) && IsSharedLyingItem(pRef, cDrops))
            lying.emplace_back(PackedGameIdOf(m_world.GetModSystem(), pRef->baseForm->formID), CountOf(pRef));
    }
    const auto [cSwitchedOffCount, cSwitchedOffPrint] = FingerprintOfCounts(switchedOff);
    const auto [cLyingKinds, cLyingPrint] = FingerprintOfCounts(lying);
    aRecords.push_back(AuditRecord{AuditKinds::kSwitchedOff, cCell, 0, 0, {cSwitchedOffCount, static_cast<int64_t>(cSwitchedOffPrint)}});
    aRecords.push_back(AuditRecord{AuditKinds::kGroundItems, cCell, 0, 0, {cLyingKinds, static_cast<int64_t>(cLyingPrint)}});
}

/**
 * Tell whether an object of the player's cell is one the mod syncs, and so one the audit reads.
 *
 * @param apObject The door or container.
 * @param acStashes The stash containers (GetPlayerStashContainers).
 * @return False for a temporary reference (in this game only), one switched off or deleted, and those the mod leaves apart.
 */
bool WorldAudit::IsAudited(const TESObjectREFR* apObject, const TiltedPhoques::Set<const TESObjectREFR*>& acStashes) noexcept
{
    return !apObject->IsTemporary() && !apObject->IsDisabled() && !apObject->IsDeleted() && ShouldSyncObject(apObject, acStashes);
}

/**
 * Add a door's open state, unless it leads elsewhere or is moving.
 *
 * @param apDoor The door.
 * @param aObject Its GameId, packed.
 * @param aRecords The report's records.
 */
void WorldAudit::AddDoorOpen(TESObjectREFR* apDoor, const uint64_t aObject, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    // A door that leads elsewhere is used, never left open, and the mod syncs no open state for it.
    if (apDoor->extraData.Contains(ExtraDataType::Teleport))
        return;
    const TESObjectREFR::OpenState cState = apDoor->GetOpenState();
    if (cState == TESObjectREFR::kNone || IsMoving(cState))
        return;
    aRecords.push_back(AuditRecord{AuditKinds::kDoorOpen, aObject, 0, 0, {cState == TESObjectREFR::kOpen ? 1 : 0}});
}

/**
 * Add a door's or a container's lock: none counts as unlocked, and an unlocked one has no level.
 *
 * @param apObject The door or container.
 * @param aObject Its GameId, packed.
 * @param aRecords The report's records.
 */
void WorldAudit::AddLock(const TESObjectREFR* apObject, const uint64_t aObject, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    // An unlocked lock's level says nothing: a game may have made the lock only to receive another game's lock data.
    const Lock* pLock = apObject->GetLock();
    const bool cLocked = pLock && pLock->IsLocked();
    aRecords.push_back(AuditRecord{AuditKinds::kObjectLock, aObject, 0, 0, {cLocked ? 1 : 0, cLocked ? pLock->lockLevel : 0}});
}

/**
 * Add what a container holds beyond its form's own list, once its game has its contents; one whose contents were never made is left out.
 * Quest items are left out: each player keeps their own in a shared container on purpose, and the quest items kind compares them.
 *
 * @param apContainer The container.
 * @param aObject Its GameId, packed.
 * @param aRecords The report's records.
 */
void WorldAudit::AddContents(const TESObjectREFR* apContainer, const uint64_t aObject, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    // A container nobody opened in this game has no contents made yet: it is not compared there.
    const ExtraContainerChanges::Data* pChanges = apContainer->GetContainerChanges();
    if (!pChanges || !pChanges->entries)
        return;
    std::vector<std::pair<uint64_t, int64_t>> items;
    for (ExtraContainerChanges::Entry* pEntry : *pChanges->entries)
    {
        if (!pEntry || !pEntry->form || pEntry->count == 0 || pEntry->IsQuestObject())
            continue;
        items.emplace_back(PackedGameIdOf(m_world.GetModSystem(), pEntry->form->formID), pEntry->count);
    }
    const auto [cKinds, cFingerprint] = FingerprintOfCounts(items);
    aRecords.push_back(AuditRecord{AuditKinds::kContainerContents, aObject, 0, 0, {cKinds, static_cast<int64_t>(cFingerprint)}});
}

/**
 * Add how each piece of a puzzle in the player's cell stands, unless it is turning.
 *
 * @param aRecords The report's records.
 */
void WorldAudit::AddPuzzlePieces(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    for (const auto& [cFormId, cPosition, cShared] : m_world.ctx().at<TurningPieceService>().PiecesStandingHere())
        aRecords.push_back(AuditRecord{AuditKinds::kPuzzlePiece, PackedGameIdOf(m_world.GetModSystem(), cFormId), 0, 0, {cPosition, cShared ? 1 : 0}});
}

/**
 * Add who holds each hold and the war quest's objectives, while this game's war quest runs.
 *
 * @param aRecords The report's records.
 */
void WorldAudit::AddWar(TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    WarState war{};
    if (!QuestService::ReadWar(war))
        return;
    for (size_t i = 0; i < WarState::kHolds.size(); ++i)
        aRecords.push_back(AuditRecord{AuditKinds::kHoldOwner, i, 0, 0, {war.Owners[i]}});
    for (size_t i = 0; i < WarState::kObjectives.size(); ++i)
        aRecords.push_back(AuditRecord{AuditKinds::kWarObjective, WarState::kObjectives[i], 0, 0, {war.Objectives[i]}});
}
