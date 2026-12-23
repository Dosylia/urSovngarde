#include <TiltedOnlinePCH.h>

#include <SaveLoad.h>
#include <Helpers/GameScreens.h>
#include <Helpers/ModuleImage.h>
#include <Helpers/ReadableMemory.h>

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
// The save-warning callback (+0x595B60) queues it on response 1, a yes to the question about missing content.
// From then on the game carries out queued switch-offs only inside the load, so the request is noted for IsLoadAsked.
// TEMPORARY: the request's caller, first words and stack are logged, as the queue hides who built it, and so is the warning's response.
// The warning callback's hook and DescribeAddress, CaptureStack and FirstWords serve only those logs.
namespace
{
uintptr_t GameBase() noexcept
{
    return reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
}

void DescribeAddress(const void* apAddress, char* apOut, const size_t aOutSize) noexcept
{
    HMODULE hModule = nullptr;
    char name[MAX_PATH] = {};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCSTR>(apAddress), &hModule) && hModule &&
        GetModuleFileNameA(hModule, name, sizeof(name)))
    {
        const char* pBase = strrchr(name, 92);
        _snprintf_s(apOut, aOutSize, _TRUNCATE, "%s+0x%llx", pBase ? pBase + 1 : name, static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(apAddress) - reinterpret_cast<uintptr_t>(hModule)));
        return;
    }
    _snprintf_s(apOut, aOutSize, _TRUNCATE, "<0x%llx>", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(apAddress)));
}

std::string CaptureStack() noexcept
{
    void* stack[16] = {};
    const USHORT count = RtlCaptureStackBackTrace(2, 16, stack, nullptr);
    std::string frames;
    for (USHORT i = 0; i < count; ++i)
    {
        char frame[160];
        DescribeAddress(stack[i], frame, sizeof(frame));
        frames += fmt::format("{}{}", i == 0 ? "" : " < ", frame);
    }
    return frames;
}

std::string FirstWords(const void* apObject, const int aCount) noexcept
{
    if (!ReadableMemory::IsReadable(apObject, aCount * 8))
        return "(unreadable)";
    std::string words;
    const uint64_t* pWords = static_cast<const uint64_t*>(apObject);
    for (int i = 0; i < aCount; ++i)
        words += fmt::format("{}{:x}", i == 0 ? "" : " ", pWords[i]);
    return words;
}

constexpr uintptr_t kRequestCtorRva = 0x594D80;
constexpr uintptr_t kWarningCallbackRva = 0x595B60;

using TRequestCtor = void*(void* apThis, uint64_t a2, uint64_t a3, uint64_t a4);
using TWarningCallback = uint64_t(void* apThis, uint64_t aResponse, uint64_t a3, uint64_t a4);
TRequestCtor* RealRequestCtor = nullptr;
TWarningCallback* RealWarningCallback = nullptr;

/**
 * Note the save load request the game builds for IsLoadAsked, then build it.
 *
 * @param apThis The request being built; a2 to a4 are the game's arguments, passed on unchanged.
 * @return What the game's constructor returns.
 */
void* HookRequestCtor(void* apThis, uint64_t a2, uint64_t a3, uint64_t a4)
{
    s_loadAskedAt.store(std::chrono::steady_clock::now().time_since_epoch().count());
    char caller[160];
    DescribeAddress(_ReturnAddress(), caller, sizeof(caller));
    void* pResult = RealRequestCtor(apThis, a2, a3, a4);
    spdlog::info("SaveLoad: request built (ctor +0x594D80) this {:x}, args {:x} {:x} {:x}, words after [{}], from {}; stack [{}]", reinterpret_cast<uintptr_t>(apThis), a2, a3, a4,
                 FirstWords(apThis, 6), caller, CaptureStack());
    return pResult;
}

uint64_t HookWarningCallback(void* apThis, uint64_t aResponse, uint64_t a3, uint64_t a4)
{
    char caller[160];
    DescribeAddress(_ReturnAddress(), caller, sizeof(caller));
    spdlog::info("SaveLoad: warning callback (+0x595B60) this {:x}, response {} (rdx {:x}), words [{}], from {}; stack [{}]", reinterpret_cast<uintptr_t>(apThis), aResponse & 0xFF, aResponse,
                 FirstWords(apThis, 4), caller, CaptureStack());
    return RealWarningCallback(apThis, aResponse, a3, a4);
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

        RealRequestCtor = reinterpret_cast<TRequestCtor*>(GameBase() + kRequestCtorRva);
        TP_HOOK(&RealRequestCtor, HookRequestCtor);
        RealWarningCallback = reinterpret_cast<TWarningCallback*>(GameBase() + kWarningCallbackRva);
        TP_HOOK(&RealWarningCallback, HookWarningCallback);
        spdlog::info("SaveLoad: request constructor and warning callback probes installed at SkyrimVR+0x{:x} and +0x{:x}", kRequestCtorRva, kWarningCallbackRva);
#endif
    });

void BGSSaveLoadManager::Save(SaveData* apData)
{
    apData->flags |= 4;

    const char* cSaveName = "";
    if (apData->saveName)
        cSaveName = apData->saveName;
}
