#include <TiltedOnlinePCH.h>

#include <Games/TES.h>

TES* TES::Get() noexcept
{
    POINTER_SKYRIMSE(TES*, tes, 400441, 400441);

    return *tes.Get();
}

/**
 * Get the height of the land at a place outdoors, from the cell loaded there.
 *
 * @param acPosition The place, in game units; only its x and y count.
 * @param aHeight Receives the land's height there, in game units, when there is land.
 * @return False when there is no land loaded there: an interior, or a cell not loaded.
 */
bool TES::GetLandHeight(const NiPoint3& acPosition, float& aHeight) noexcept
{
    // TES::GetLandHeight: Anniversary Edition 13344 on flat, SE 13198 for VR (the VR Address Library has it).
    TP_THIS_FUNCTION(TGetLandHeight, bool, TES, const NiPoint3&, float&);
    POINTER_SKYRIMSE(TGetLandHeight, s_getLandHeight, 13344, 13198);
    // An address library without that id gives no address: no land is known anywhere.
    if (!s_getLandHeight.Get())
        return false;
    return TiltedPhoques::ThisCall(s_getLandHeight, this, acPosition, aHeight);
}

ProcessLists* ProcessLists::Get() noexcept
{
    POINTER_SKYRIMSE(ProcessLists*, processLists, 400315, 514167);

    return *processLists.Get();
}
