#include <TiltedOnlinePCH.h>

#include <Audit/ShownGear.h>
#include <Audit/GameIdNumbers.h>

#include <AuditKinds.h>
#include <Actor.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraDataList.h>
#include <Forms/TESObjectARMO.h>
#include <Games/Skyrim/Misc/BipedAnim.h>
#include <Helpers/GuardedRead.h>
#include <ModCompat/BodyCoverItem.h>

#include <algorithm>

namespace
{
/**
 * Tell whether a container entry is worn: a worn extra on one of its stacks.
 *
 * @param apEntry The entry.
 * @return True when it is.
 */
bool IsWorn(const ExtraContainerChanges::Entry* apEntry) noexcept
{
    if (!apEntry || !apEntry->dataList)
        return false;
    for (ExtraDataList* pList : *apEntry->dataList)
        if (pList && (pList->Contains(ExtraDataType::Worn) || pList->Contains(ExtraDataType::WornLeft)))
            return true;
    return false;
}

/**
 * List the armour an actor is said to wear, without the invisible cover each game's own mod puts on it.
 *
 * @param apActor The actor.
 * @return The pieces; none when its inventory was never made.
 */
std::optional<std::vector<const TESForm*>> WornArmour(const Actor* apActor) noexcept
{
    const ExtraContainerChanges::Data* pChanges = apActor->GetContainerChanges();
    if (!pChanges || !pChanges->entries)
        return std::nullopt;
    std::vector<const TESForm*> worn;
    for (ExtraContainerChanges::Entry* pEntry : *pChanges->entries)
        if (pEntry && pEntry->form && Cast<TESObjectARMO>(pEntry->form) && !BodyCoverItem::Is(pEntry->form) && IsWorn(pEntry))
            worn.push_back(pEntry->form);
    return worn;
}

/**
 * Add the armour an actor wears: how many pieces, a fingerprint of which, and as many of the pieces as a record holds, so one that differs is named.
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param aServerId The actor's server id.
 * @param aKind The record's kind.
 * @param acWorn The pieces it wears (WornArmour).
 * @param aRecords The report's records.
 */
void AddWorn(const ModSystem& acMods, const uint32_t aServerId, const uint16_t aKind, const std::vector<const TESForm*>& acWorn,
             TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    // A piece made at run time has no id another game shares; it counts as one unknown piece.
    std::vector<uint64_t> worn;
    for (const TESForm* pPiece : acWorn)
        worn.push_back(PackedGameIdOf(acMods, pPiece->formID));
    std::sort(worn.begin(), worn.end());
    AuditRecord record{aKind, aServerId, 0, 0, {static_cast<int64_t>(worn.size()), static_cast<int64_t>(AuditKinds::FingerprintOfList(worn))}};
    static_assert(AuditKinds::kWornPiecesAt == 2);
    for (size_t i = 0; i < worn.size() && record.Numbers.size() < AuditRecord::kMostNumbers; ++i)
        record.Numbers.push_back(static_cast<int64_t>(worn[i]));
    aRecords.push_back(std::move(record));
}

/**
 * Add which of the pieces an actor wears its body really shows: the slots where one has its model attached, and a fingerprint of them.
 * What it wears can be right with no model on the body, and it then stands there naked.
 * Bare skin and hair fill slots too and are left out, as is the shield, which is told with what it holds.
 *
 * @param acMods The game's plugins and the server's ids for them.
 * @param apActor The actor.
 * @param aServerId Its server id.
 * @param aKind The record's kind.
 * @param acWorn The pieces it wears (WornArmour).
 * @param aRecords The report's records.
 */
void AddShown(const ModSystem& acMods, Actor* apActor, const uint32_t aServerId, const uint16_t aKind, const std::vector<const TESForm*>& acWorn,
              TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    constexpr size_t cShieldSlot = 9;
    BipedAnim* const* ppBody = apActor->GetBiped(false);
    const BipedAnim* pBody = ppBody ? *ppBody : nullptr;
    if (!pBody)
        return;
    uint32_t shownSlots = 0;
    std::vector<uint64_t> shown;
    for (size_t slot = 0; slot < BipedAnim::kBodyPartCount; ++slot)
    {
        // The game can drop a body while it is read here: a piece is only looked up among those worn, never followed.
        TESForm* pItem = nullptr;
        void* pShown3D = nullptr;
        if (slot == cShieldSlot || !GuardedRead::Value(&pBody->Parts[slot].pItem, pItem) || !GuardedRead::Value(&pBody->Parts[slot].pShown3D, pShown3D) || !pShown3D)
            continue;
        const auto cPiece = std::find(acWorn.begin(), acWorn.end(), pItem);
        if (cPiece == acWorn.end())
            continue;
        shownSlots |= 1u << slot;
        shown.push_back(PackedGameIdOf(acMods, (*cPiece)->formID));
    }
    aRecords.push_back(AuditRecord{aKind, aServerId, 0, 0, {shownSlots, static_cast<int64_t>(AuditKinds::FingerprintOfList(shown))}});
}
} // namespace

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
void AddWornAndShown(const ModSystem& acMods, Actor* apActor, const uint32_t aServerId, const uint16_t aWornKind, const uint16_t aShownKind,
                     TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    const auto cWorn = WornArmour(apActor);
    if (!cWorn)
        return;
    AddWorn(acMods, aServerId, aWornKind, *cWorn, aRecords);
    AddShown(acMods, apActor, aServerId, aShownKind, *cWorn, aRecords);
}

/**
 * Find the weapon whose model hangs on an actor's body, in its hand or its sheath.
 * What the game has equipped can differ: a copy's weapon can hang in its sheath while none is equipped, and the other way round.
 *
 * @param apActor The actor.
 * @return The weapon's form id; 0 for none.
 */
uint32_t WeaponShownOn(Actor* apActor) noexcept
{
    // The weapon slots come after the body's: the fists first, and the quiver last.
    constexpr size_t cFirstWeaponSlot = BipedAnim::kBodyPartCount + 1;
    constexpr size_t cQuiverSlot = BipedAnim::kPartCount - 1;
    BipedAnim* const* ppBody = apActor->GetBiped(false);
    const BipedAnim* pBody = ppBody ? *ppBody : nullptr;
    for (size_t slot = cFirstWeaponSlot; pBody && slot < cQuiverSlot; ++slot)
    {
        // The game can drop a body while it is read here.
        TESForm* pWeapon = nullptr;
        void* pShown3D = nullptr;
        uint32_t formId = 0;
        if (GuardedRead::Value(&pBody->Parts[slot].pItem, pWeapon) && GuardedRead::Value(&pBody->Parts[slot].pShown3D, pShown3D) && pWeapon && pShown3D &&
            GuardedRead::Value(&pWeapon->formID, formId))
            return formId;
    }
    return 0;
}
} // namespace ShownGear
