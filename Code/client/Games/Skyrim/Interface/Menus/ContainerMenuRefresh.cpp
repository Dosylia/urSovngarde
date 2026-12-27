#include <TiltedOnlinePCH.h>
#include <Interface/Menus/ContainerMenuRefresh.h>

#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <TESObjectREFR.h>

namespace
{
// ContainerMenu fields the game's own refresh reads, at the same place on flat and VR.
constexpr size_t kItemListOffset = 0x68; // the menu's ItemList, rebuilt by the refresh
constexpr size_t kItemCardOffset = 0x78; // the menu's ItemCard, updated after it

// Handle of the reference the open container menu shows (ContainerMenu::GetTargetRefHandle reads it).
constexpr uint32_t kTargetHandleFlatId = 405962;
constexpr uint32_t kTargetHandleVrId = 519421;
// ContainerMenu's item list update: rebuilds the list from the player and the target for the menu's mode, then sorts it.
constexpr uint32_t kUpdateItemListVrId = 50215;
// ContainerMenu's item card and bottom bar update, which the game runs right after the list's.
constexpr uint32_t kUpdateItemCardVrId = 50214;
// Neither update has a known flat id.
constexpr uint32_t kNoFlatId = 0;

using TMenuUpdate = void(IMenu*);

/**
 * Find the reference the open container menu shows.
 *
 * @return The reference; null when the menu's handle names none.
 */
TESObjectREFR* GetContainerMenuTarget() noexcept
{
    POINTER_SKYRIMSE(uint32_t, s_targetHandle, kTargetHandleFlatId, kTargetHandleVrId);
    const uint32_t* pHandle = s_targetHandle.Get();
    return pHandle ? TESObjectREFR::GetByHandle(*pHandle) : nullptr;
}

/**
 * Read one of the menu's pointer fields.
 *
 * @param apMenu The open container menu.
 * @param aOffset Where the field sits in the menu, in bytes.
 * @return The field's value; null when it is not set.
 */
const void* ReadMenuPointer(const IMenu* apMenu, const size_t aOffset) noexcept
{
    return *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(apMenu) + aOffset);
}

/**
 * Check that the menu holds everything the game's refresh reads without checking it.
 *
 * @param apMenu The open container menu.
 * @return True when its movie, item list and item card are all set.
 */
bool IsReadyForRefresh(const IMenu* apMenu) noexcept
{
    return apMenu->uiMovie && ReadMenuPointer(apMenu, kItemListOffset) && ReadMenuPointer(apMenu, kItemCardOffset);
}

/**
 * Run the game's own refresh of the menu's item list and item card, as its handling of an inventory update with no item does.
 *
 * @param apMenu The open container menu, ready for a refresh.
 */
void RunGameRefresh(IMenu* apMenu) noexcept
{
    POINTER_SKYRIMSE(TMenuUpdate, s_updateItemList, kNoFlatId, kUpdateItemListVrId);
    POINTER_SKYRIMSE(TMenuUpdate, s_updateItemCard, kNoFlatId, kUpdateItemCardVrId);
    if (!s_updateItemList.Get() || !s_updateItemCard.Get())
        return;

    s_updateItemList.Get()(apMenu);
    s_updateItemCard.Get()(apMenu);
}

/**
 * The container menu's name, interned once: it is looked up on every item change.
 *
 * @return "ContainerMenu" as the game's UI knows it.
 */
const BSFixedString& ContainerMenuName() noexcept
{
    static const BSFixedString s_name("ContainerMenu");
    return s_name;
}

/**
 * Find the open container menu when it shows this reference.
 *
 * @param apReference The reference.
 * @return The menu; null when it is not open or shows another reference.
 */
IMenu* FindMenuShowing(const TESObjectREFR* apReference) noexcept
{
    if (!apReference)
        return nullptr;
    IMenu* pMenu = UI::FindOpenMenu(ContainerMenuName());
    return pMenu && GetContainerMenuTarget() == apReference ? pMenu : nullptr;
}
} // namespace

/**
 * Rebuild the open container menu's item list at once when it shows this reference, as the game does on its own inventory update.
 * The list then never keeps an entry whose item was just freed, which the item preview would read.
 * Called on the main thread, right after our sync changed the reference's items.
 *
 * @param apReference The reference whose items just changed; null does nothing.
 */
void ContainerMenuRefresh::RefreshIfShowing(const TESObjectREFR* apReference) noexcept
{
    IMenu* pMenu = FindMenuShowing(apReference);
    if (!pMenu || !IsReadyForRefresh(pMenu))
        return;

    RunGameRefresh(pMenu);
}

/**
 * Close the container menu at once when it shows this reference, as the player's own close does.
 * A copy switched off with its menu still open leaves the player able to take items whose data the game frees with the copy.
 * Only on the main thread at the start of a frame, while none of the frame's jobs run (UI::RunMessageNow); VR only.
 *
 * @param apReference The reference about to be switched off; null does nothing.
 * @return True when the menu showed it and was closed.
 */
bool ContainerMenuRefresh::CloseIfShowing(const TESObjectREFR* apReference) noexcept
{
#ifdef SKYRIMVR
    if (!FindMenuShowing(apReference))
        return false;

    void* pQueue = UI::MessageQueue();
    UI* pUI = UI::Get();
    if (!pQueue || !pUI)
        return false;

    pUI->RunMessageNow(pQueue, ContainerMenuName(), UIMessage::kHide, nullptr);
    return true;
#else
    (void)apReference;
    return false;
#endif
}
