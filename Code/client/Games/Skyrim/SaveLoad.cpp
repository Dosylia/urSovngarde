#include <TiltedOnlinePCH.h>

#include <SaveLoad.h>
#include <Helpers/GameScreens.h>
#include <Helpers/ModuleImage.h>

#include <atomic>

namespace
{
// When the game last built a save load request, in steady clock ticks; 0 when none waits.
std::atomic<std::chrono::steady_clock::rep> s_loadAskedAt{0};

// A built request shows its loading screen well within this; one without by then did not go ahead.
constexpr auto cLoadScreenWithin = std::chrono::seconds(5);
} // namespace

// Every save load asked for through BGSSaveLoadManager::Load_Impl (CommonLibVR), logged with its file and caller.
// The launcher reads the "SaveLoad: load requested" line.
TP_THIS_FUNCTION(TSaveLoadManagerLoad, bool, BGSSaveLoadManager, const char* apFileName, int32_t aDeviceId, uint32_t aOutputStats, bool aCheckForMods);
static TSaveLoadManagerLoad* RealSaveLoadManagerLoad = nullptr;

bool TP_MAKE_THISCALL(HookSaveLoadManagerLoad, BGSSaveLoadManager, const char* apFileName, int32_t aDeviceId, uint32_t aOutputStats, bool aCheckForMods)
{
    // Who asked for the load: the game itself, or a plugin.
    const std::string cCaller = ModuleImage::Where(_ReturnAddress());
    spdlog::info("SaveLoad: load requested for '{}' (device {}, stats {}, check mods {}) from {}", apFileName ? apFileName : "(null)", aDeviceId, aOutputStats, aCheckForMods, cCaller);
    const bool result = TiltedPhoques::ThisCall(RealSaveLoadManagerLoad, apThis, apFileName, aDeviceId, aOutputStats, aCheckForMods);
    spdlog::info("SaveLoad: load of '{}' returned {}", apFileName ? apFileName : "(null)", result);
    return result;
}

/**
 * Check whether a save load was asked for and has not finished.
 *
 * @return True from the game's load request until the load has finished, or until 5 s have passed with no loading screen.
 */
bool SaveLoad::IsLoadAsked() noexcept
{
    auto askedAt = s_loadAskedAt.load();
    if (askedAt == 0)
        return false;
    if (GameScreens::IsLoading())
        return true;
    const std::chrono::steady_clock::time_point cAskedAt{std::chrono::steady_clock::duration{askedAt}};
    if (std::chrono::steady_clock::now() - cAskedAt < cLoadScreenWithin)
        return true;
    // No loading screen came, so the load did not go ahead: a later loading screen is a door's or a travel's.
    s_loadAskedAt.compare_exchange_strong(askedAt, 0);
    return false;
}

/**
 * Note that a save has finished loading.
 */
void SaveLoad::NoteLoadFinished() noexcept
{
    s_loadAskedAt.store(0);
}

// The game builds a queued request of type 0xD0000010 for every save load that goes ahead, whichever path asked for it (VR 1.4.15 RVAs below).
// Load_Impl builds it at once; the reload after a death and the main menu build it without Load_Impl.
// The save-warning callback (+0x595B60) builds it on a yes to the question about missing content.
// From then on the game carries out queued switch-offs only inside the load, so the request is noted for IsLoadAsked.
namespace
{
constexpr uintptr_t kRequestCtorRva = 0x594D80;

using TRequestCtor = void*(void* apThis, uint64_t a2, uint64_t a3, uint64_t a4);
TRequestCtor* RealRequestCtor = nullptr;

/**
 * Note the save load request the game builds for IsLoadAsked, then build it.
 *
 * @param apThis The request being built; a2 to a4 are the game's arguments, passed on unchanged.
 * @return What the game's constructor returns.
 */
void* HookRequestCtor(void* apThis, uint64_t a2, uint64_t a3, uint64_t a4)
{
    s_loadAskedAt.store(std::chrono::steady_clock::now().time_since_epoch().count());
    const std::string cCaller = ModuleImage::Where(_ReturnAddress());
    void* pResult = RealRequestCtor(apThis, a2, a3, a4);
    spdlog::info("SaveLoad: request built, from {}", cCaller);
    return pResult;
}
} // namespace

static TiltedPhoques::Initializer s_saveLoadHooks(
    []()
    {
#ifdef SKYRIMVR
        POINTER_SKYRIMSE(TSaveLoadManagerLoad, s_load, 34819, 34819);
        if (s_load.Get())
        {
            RealSaveLoadManagerLoad = s_load.Get();
            TP_HOOK(&RealSaveLoadManagerLoad, HookSaveLoadManagerLoad);
        }
        else
            spdlog::warn("SaveLoad: id 34819 not resolved; save load requests are not seen");

        RealRequestCtor = reinterpret_cast<TRequestCtor*>(reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr)) + kRequestCtorRva);
        TP_HOOK(&RealRequestCtor, HookRequestCtor);
#endif
    });

void BGSSaveLoadManager::Save(SaveData* apData)
{
    apData->flags |= 4;

    const char* cSaveName = "";
    if (apData->saveName)
        cSaveName = apData->saveName;
}
