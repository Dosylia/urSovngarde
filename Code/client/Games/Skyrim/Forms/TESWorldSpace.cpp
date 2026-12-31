#include "TESWorldSpace.h"

#ifdef SKYRIMVR
#include <Helpers/PatchCheck.h>
#endif

TESObjectCELL* TESWorldSpace::LoadCell(int32_t aXCoordinate, int32_t aYCoordinate) noexcept
{
    TP_THIS_FUNCTION(TLoadCell, TESObjectCELL*, TESWorldSpace, int32_t aXCoordinate, int32_t aYCoordinate);
    POINTER_SKYRIMSE(TLoadCell, s_loadCell, 20460, 20026);
    return TiltedPhoques::ThisCall(s_loadCell, this, aXCoordinate, aYCoordinate);
}

#ifdef SKYRIMVR
/**
 * Make the game finish loading an outdoor cell's large objects with that cell's own world space.
 * The game uses the player's there, and crashes on an object that already has a cell when the player has none.
 * The player has none indoors, once the game has let go of the last outdoor cell around the door.
 * Left alone it loads outdoor cells only around the player, but LoadCell also loads them where another player or an NPC is.
 * It also keeps the objects of a cell in another world, such as Solstheim's while the player is in Skyrim, out of the player's world.
 */
static void FinishLargeObjectsInTheirWorldSpace() noexcept
{
    // "mov rbp, [r15 + 0x120]", the cell's own world space.
    constexpr size_t cOwnWorldSpaceLength = 7;
    // "mov rax, [TES]" and "mov rcx, [rax + 0x140]", the player's world space.
    constexpr size_t cPlayersWorldSpaceLength = 14;

    const VersionDbPtr<uint8_t> cPatchSite(9000019);
    uint8_t* pSite = cPatchSite.Get();
    if (!pSite || !PatchCheck::Is(pSite - cOwnWorldSpaceLength, {0x49, 0x8B, 0xAF, 0x20, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x05, 0x7E, 0xCF,
                                                               0xD9, 0x02, 0x48, 0x8B, 0x88, 0x40, 0x01, 0x00, 0x00, 0x48, 0x85, 0xC9}))
    {
        spdlog::error("LargeObjects: the end of their loading is not the expected code ({}); the game can crash indoors while another player walks outside",
                      pSite ? PatchCheck::Bytes(pSite - cOwnWorldSpaceLength, 24) : std::string("no address"));
        return;
    }
    // "mov rcx, rbp".
    TiltedPhoques::Nop(pSite, cPlayersWorldSpaceLength);
    TiltedPhoques::Put<uint16_t>(pSite, 0x8B48);
    TiltedPhoques::Put<uint8_t>(pSite + 2, 0xCD);
}

static TiltedPhoques::Initializer s_largeObjectsPatch([]() { FinishLargeObjectsInTheirWorldSpace(); });
#endif
