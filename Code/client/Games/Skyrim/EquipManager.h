#pragma once

struct TESForm;
struct ExtraDataList;
struct Actor;

struct EquipManager
{
    static EquipManager* Get() noexcept;

    /**
     * Tell whether an item fills both hands: a bow, a two-handed weapon or a spell cast with both.
     *
     * @param apItem The item or spell.
     * @return True when its own equip slot is neither hand's nor the voice's.
     */
    static bool FillsBothHands(TESForm* apItem) noexcept;

    /**
     * Give the slot to equip an item in for one hand: a bow or a two-handed weapon takes its own both-hands slot, anything else (a one-handed weapon, a shield, a torch) the hand's slot.
     * Leaving the slot to the game would put a second one-handed weapon in whichever hand is free.
     *
     * @param apItem The item.
     * @param aLeft True for the left hand.
     * @return The slot to pass to Equip.
     */
    static TESForm* HandSlot(TESForm* apItem, bool aLeft) noexcept;

    void* Equip(Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot, bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow);
    void* UnEquip(Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot, bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow, TESForm* apSlotToReplace);
    void* EquipSpell(Actor* apActor, TESForm* apSpell, uint32_t aSlotId);
    void* UnEquipSpell(Actor* apActor, TESForm* apSpell, uint32_t aSlotId);
    void* EquipShout(Actor* apActor, TESForm* apShout);
    void* UnEquipShout(Actor* apActor, TESForm* apShout);
    void UnequipAll(Actor* apActor);
};
