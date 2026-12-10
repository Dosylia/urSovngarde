#include <TiltedOnlinePCH.h>

#include <LeveledListRepair.h>

#include <Games/ListUnlink.h>
#include <ExtraData/ExtraContainerChanges.h>

#include <unordered_set>

namespace
{
/**
 * One key for a holder and an item, its form id in the high half and the item's in the low one.
 *
 * @param apRef The holder.
 * @param apItem The item.
 * @return The key.
 */
uint64_t MakeHolderItemKey(const TESObjectREFR* apRef, const TESForm* apItem) noexcept
{
    constexpr uint32_t cHolderShift = 32;
    return (static_cast<uint64_t>(apRef->formID) << cHolderShift) | apItem->formID;
}

/**
 * Log once per holder and list that a leveled list was taken out of an inventory.
 *
 * @param apRef The holder.
 * @param apItem The leveled list.
 */
void LogTakenOutOnce(const TESObjectREFR* apRef, const TESForm* apItem) noexcept
{
    static std::unordered_set<uint64_t> s_said;
    if (!s_said.insert(MakeHolderItemKey(apRef, apItem)).second)
        return;
    spdlog::info("Inventory repair: {:X} held leveled list {:X} as an item, as saves from older builds can; it is taken out, as the game cannot remove it", apRef->formID,
                 apItem->formID);
}
} // namespace

/**
 * Take a leveled list out of a reference's inventory changes, as the game's own removal cannot.
 * The stack is unlinked and nothing is freed, so code walking the inventory at that moment goes on safely.
 *
 * @param apRef The reference holding it.
 * @param apItem The item the game asked to remove; anything but a leveled list is left alone.
 * @return True when a leveled list was taken out.
 */
bool LeveledListRepair::TakeOut(TESObjectREFR* apRef, const TESForm* apItem) noexcept
{
    if (!apRef || !apItem || apItem->formType != FormType::LeveledItem)
        return false;

    ExtraContainerChanges::Data* pChanges = apRef->GetContainerChanges();
    const ExtraContainerChanges::Entry* pStack = ExtraContainerChanges::FindEntry(pChanges, apItem);
    if (!pStack || !ListUnlink::Unlink(pChanges->entries->entry, pStack))
        return false;

    LogTakenOutOnce(apRef, apItem);
    return true;
}
