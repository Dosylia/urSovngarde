#include <TiltedOnlinePCH.h>
#include <Interface/Menus/ContainerMenuTake.h>

#include <Interface/GFxValue.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <Forms/TESForm.h>

namespace
{
// The container menu's ItemList, the same field ContainerMenuRefresh reads.
constexpr size_t kItemListOffset = 0x68;
// The ItemList's Flash list object, whose selectedIndex is the highlighted row (ItemList::GetSelectedItem reads it there).
constexpr size_t kFlashListOffset = 0x8;
// The ItemList's entries, one per row from the top, and how many there are (ItemList::GetSelectedItem reads both).
constexpr size_t kEntriesOffset = 0x38;
constexpr size_t kEntryCountOffset = 0x48;
// Where an ItemList entry keeps the inventory entry it shows; the entry's first field is the item's form.
constexpr size_t kInventoryEntryOffset = 0x8;
// The row a take highlights when it names no item: the top one.
constexpr uint32_t kTopRow = 0;

// ItemList::GetSelectedItem: the entry the menu highlights, null when none is.
constexpr uint32_t kGetSelectedItemVrId = 50086;
// ContainerMenu's "ItemTransfer" callback, which the menu's Flash movie calls for a take or a give (SE 0x85e150).
constexpr uint32_t kItemTransferVrId = 50203;
// Neither function has a known flat id.
constexpr uint32_t kNoFlatId = 0;

// One item at a time, as a single take moves it.
constexpr double kTakeCount = 1.0;
// The callback's second argument: true when the player looks at the container's side, so the item goes to the player.
constexpr bool kFromContainer = true;

/**
 * The arguments the game hands a menu's Flash callback (Scaleform's FxDelegateArgs).
 * The "ItemTransfer" callback reads the handler and the arguments only.
 */
struct FlashCallArgs
{
    GFxValue ResponseId;
    void* pHandler;        // the menu itself: IMenu's first base is the callback handler
    void* pMovie;          // the menu's movie
    const GFxValue* pArgs; // the count, then whether the item comes from the container
    uint32_t ArgCount;
};
static_assert(offsetof(FlashCallArgs, pHandler) == 0x18);
static_assert(offsetof(FlashCallArgs, pArgs) == 0x28);

using TGetSelectedItem = void*(void*);
using TItemTransfer = void(const FlashCallArgs&);

/**
 * Find the open container menu's ItemList.
 *
 * @param apMenu The open container menu.
 * @return The ItemList; null when the menu has none yet.
 */
uint8_t* GetItemList(const IMenu* apMenu) noexcept
{
    return *reinterpret_cast<uint8_t* const*>(reinterpret_cast<const uint8_t*>(apMenu) + kItemListOffset);
}

/**
 * Find the form of the item one entry of the menu's list shows.
 *
 * @param apListEntry The ItemList entry.
 * @return The item's form; null when the entry shows none.
 */
const TESForm* GetEntryItem(const uint8_t* apListEntry) noexcept
{
    const auto* pInventoryEntry = *reinterpret_cast<const TESForm* const* const*>(apListEntry + kInventoryEntryOffset);
    return pInventoryEntry ? *pInventoryEntry : nullptr;
}

/**
 * Find the row of the menu's list that shows one item.
 *
 * @param apItemList The open container menu's ItemList.
 * @param aBaseId The item's base form id; 0 for the top row.
 * @return The row, from 0 at the top; nothing when no row shows that item.
 */
std::optional<uint32_t> FindRowOf(const uint8_t* apItemList, const uint32_t aBaseId) noexcept
{
    if (aBaseId == 0)
        return kTopRow;

    const auto* pEntries = *reinterpret_cast<const uint8_t* const* const*>(apItemList + kEntriesOffset);
    const uint32_t cCount = *reinterpret_cast<const uint32_t*>(apItemList + kEntryCountOffset);
    for (uint32_t row = 0; pEntries && row < cCount; ++row)
    {
        const TESForm* pItem = pEntries[row] ? GetEntryItem(pEntries[row]) : nullptr;
        if (pItem && pItem->formID == aBaseId)
            return row;
    }
    return std::nullopt;
}

/**
 * Highlight one row of the menu's item list, as a VR controller pointing at it does.
 *
 * @param apItemList The open container menu's ItemList.
 * @param aRow The row, from 0 at the top.
 * @return False when the Flash list refused the write.
 */
bool HighlightRow(uint8_t* apItemList, const uint32_t aRow) noexcept
{
    auto* pFlashList = reinterpret_cast<GFxValue*>(apItemList + kFlashListOffset);
    GFxValue row;
    row.SetNumber(aRow);
    return pFlashList->SetMember("selectedIndex", row);
}

/**
 * Find the form of the item the menu's list highlights.
 *
 * @param apItemList The open container menu's ItemList.
 * @return The item's form; null when nothing is highlighted or the game's function is not found.
 */
const TESForm* GetHighlightedItem(uint8_t* apItemList) noexcept
{
    POINTER_SKYRIMSE(TGetSelectedItem, s_getSelectedItem, kNoFlatId, kGetSelectedItemVrId);
    if (!s_getSelectedItem.Get())
        return nullptr;

    const uint8_t* pListEntry = static_cast<const uint8_t*>(s_getSelectedItem.Get()(apItemList));
    return pListEntry ? GetEntryItem(pListEntry) : nullptr;
}

/**
 * Run the menu's "ItemTransfer" callback as its Flash movie does when the player takes the highlighted item.
 *
 * @param apMenu The open container menu.
 * @return False when the game's callback is not found.
 */
bool RunItemTransfer(IMenu* apMenu) noexcept
{
    POINTER_SKYRIMSE(TItemTransfer, s_itemTransfer, kNoFlatId, kItemTransferVrId);
    if (!s_itemTransfer.Get())
        return false;

    GFxValue args[2];
    args[0].SetNumber(kTakeCount);
    args[1].SetBool(kFromContainer);
    const FlashCallArgs cCall{{}, apMenu, apMenu->uiMovie, args, 2};
    s_itemTransfer.Get()(cCall);
    return true;
}
} // namespace

/**
 * Highlight the open container menu's row of one item and move one of it to the player, through the menu's own transfer.
 * Logs what was taken, or why nothing was. Called on the main thread.
 *
 * @param aBaseId The item's base form id; 0 takes the top row's item.
 */
void ContainerMenuTake::TakeItem(const uint32_t aBaseId) noexcept
{
    static const BSFixedString s_name("ContainerMenu");
    IMenu* pMenu = UI::FindOpenMenu(s_name);
    uint8_t* pItemList = pMenu ? GetItemList(pMenu) : nullptr;
    if (!pItemList)
    {
        spdlog::info("ContainerMenuTake: no container menu with an item list is open");
        return;
    }

    const std::optional<uint32_t> cRow = FindRowOf(pItemList, aBaseId);
    if (!cRow)
    {
        spdlog::info("ContainerMenuTake: no row of the container menu shows item {:X}", aBaseId);
        return;
    }

    if (!HighlightRow(pItemList, *cRow))
        spdlog::info("ContainerMenuTake: the item list refused to highlight row {}", *cRow);

    const TESForm* pItem = GetHighlightedItem(pItemList);
    if (!pItem)
    {
        spdlog::info("ContainerMenuTake: the container menu highlights no item at row {}", *cRow);
        return;
    }

    if (!RunItemTransfer(pMenu))
    {
        spdlog::warn("ContainerMenuTake: the menu's transfer function is not found");
        return;
    }
    spdlog::info("ContainerMenuTake: the menu's transfer ran for item {:X} at row {}", pItem->formID, *cRow);
}
