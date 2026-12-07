#include <TiltedOnlinePCH.h>

#include <ExtraData/ExtraContainerChanges.h>

/**
 * Find the first change entry of an item, the one the game's RemoveItem works on.
 *
 * @param apChanges The inventory changes; may be null.
 * @param apItem The item.
 * @return Its entry, or null when there is none.
 */
const ExtraContainerChanges::Entry* ExtraContainerChanges::FindEntry(const Data* apChanges, const TESForm* apItem) noexcept
{
    if (!apChanges || !apChanges->entries)
        return nullptr;
    for (const Entry* pEntry : *apChanges->entries)
        if (pEntry && pEntry->form == apItem)
            return pEntry;
    return nullptr;
}

void ExtraContainerChanges::Data::Save(BGSSaveFormBuffer* apBuffer)
{
    TP_THIS_FUNCTION(TSaveFunc, void*, ExtraContainerChanges::Data, BGSSaveFormBuffer*);

    POINTER_SKYRIMSE(TSaveFunc, s_save, 16142, 16142);

    TiltedPhoques::ThisCall(s_save, this, apBuffer);
}

void ExtraContainerChanges::Data::Load(BGSLoadFormBuffer* apBuffer)
{
    TP_THIS_FUNCTION(TLoadFunc, void*, ExtraContainerChanges::Data, BGSLoadFormBuffer*);

    POINTER_SKYRIMSE(TLoadFunc, s_load, 16143, 16143);

    TiltedPhoques::ThisCall(s_load, this, apBuffer);
}

bool ExtraContainerChanges::Entry::IsQuestObject() noexcept
{
    TP_THIS_FUNCTION(TIsQuestObject, bool, ExtraContainerChanges::Entry);

    POINTER_SKYRIMSE(TIsQuestObject, s_isQuestObject, 16005, 16005);

    return TiltedPhoques::ThisCall(s_isQuestObject, this);
}

TESObjectARMO* ExtraContainerChanges::Data::GetArmor(uint32_t aSlotId) noexcept
{
    TP_THIS_FUNCTION(TGetArmor, TESObjectARMO*, ExtraContainerChanges::Data, uint32_t);

#ifdef SKYRIMVR
    // GetArmorInSlot doesn't exist on VR (CommonLibVR reimplements it). See Actor::IsWearingBodyPiece.
    (void)aSlotId;
    return nullptr;
#endif
    POINTER_SKYRIMSE(TGetArmor, s_getArmor, 16113, 16113);

    return TiltedPhoques::ThisCall(s_getArmor, this, aSlotId);
}
