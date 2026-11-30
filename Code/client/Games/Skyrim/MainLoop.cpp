#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/MainLoop.h>
#include <Helpers/PatchCheck.h>

namespace
{
// Both ids are the flat game's (AE); VR maps the same numbers to its own addresses in VRAddressOverrides.h.
constexpr uint32_t kWinMainId = 36544;
constexpr uint32_t kMainUpdateId = 36564;
#ifdef SKYRIMVR
// VR's main loop is a function of its own; its call to Main::Update sits this far into the game's image.
constexpr uintptr_t kMainUpdateCallInGame = 0x5B6E8F;
#else
// Flat's WinMain runs the main loop itself and calls Main::Update this far into it, checked on SkyrimSE.exe 1.7.104.
constexpr size_t kMainUpdateCallInWinMain = 0x160;
#endif
} // namespace

/**
 * Find the game's WinMain, which the launcher starts in place of the game's own entry.
 *
 * @return Its address, or null when the game's address library lacks it.
 */
void* MainLoop::FindWinMain() noexcept
{
    POINTER_SKYRIMSE(void, s_winMain, kWinMainId, kWinMainId);
    return s_winMain.GetPtr();
}

/**
 * Find Main::Update, the game's update of one frame.
 *
 * @return Its address, or null when the game's address library lacks it.
 */
void* MainLoop::FindMainUpdate() noexcept
{
    POINTER_SKYRIMSE(void, s_mainUpdate, kMainUpdateId, kMainUpdateId);
    return s_mainUpdate.GetPtr();
}

/**
 * Find the main loop's call to Main::Update, the only one in the game.
 *
 * @return The call's first byte, or null when the address it sits in is not known.
 */
uint8_t* MainLoop::FindMainUpdateCall() noexcept
{
#ifdef SKYRIMVR
    return reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + kMainUpdateCallInGame);
#else
    return PatchCheck::At(FindWinMain(), kMainUpdateCallInWinMain);
#endif
}
