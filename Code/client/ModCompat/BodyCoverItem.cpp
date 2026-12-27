#include <TiltedOnlinePCH.h>

#include <ModCompat/BodyCoverItem.h>

#include <Actor.h>
#include <Games/TES.h>
#include <Services/Generic/NpcEquipmentCheck.h>
#include <World.h>

namespace
{
constexpr const char* kPluginName = "TheNewGentleman.esp";
// TNG_GenitalCover, Common::Util::coverID in the mod's source.
constexpr uint32_t kCoverBaseId = 0xAFF;

/**
 * Find the cover item's form id in this game's load order.
 *
 * @return The form id, or 0 when the mod is not installed.
 */
uint32_t FindCoverFormId() noexcept
{
    const Mod* pPlugin = ModManager::Get()->GetByName(kPluginName);
    return pPlugin ? pPlugin->GetFormId(kCoverBaseId) : 0;
}
} // namespace

namespace BodyCoverItem
{
/**
 * Check whether a form is that item.
 *
 * @param acpForm The form, or null.
 * @return True for the mod's cover item; false for any other form, and always when the mod is not installed.
 */
bool Is(const TESForm* acpForm) noexcept
{
    static const uint32_t s_coverFormId = FindCoverFormId();
    return acpForm && s_coverFormId != 0 && acpForm->formID == s_coverFormId;
}

/**
 * Check whether a copy may put on an item because this game's own mod asks for it, not the copy's owner.
 *
 * @param acCopy The copy.
 * @param acpItem The item.
 * @param aIsQueued True when the equip is only queued and comes again as the real one.
 * @return True for the cover item, as long as the copy is loaded here and does not wear it yet.
 */
bool MayCopyPutOn(const Actor& acCopy, const TESForm* acpItem, const bool aIsQueued) noexcept
{
    if (!Is(acpItem) || !acCopy.HasLoadedProcess())
        return false;
    if (aIsQueued)
        return true;

    // Equipping an item that is worn already can take it off again.
    GameId coverId{};
    return World::Get().GetModSystem().GetServerModId(acpItem->formID, coverId) && !NpcEquipmentCheck::IsWorn(acCopy.GetWornArmor(), coverId);
}
} // namespace BodyCoverItem
