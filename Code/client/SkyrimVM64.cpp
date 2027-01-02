#include <Copies/CopyIdle.h>
#include <Copies/CopyStride.h>
#include <Copies/FrameStartKills.h>
#include <Games/Skyrim/VR/VRBodySync.h>
#include <Games/Skyrim/Watches/BoneHold.h>
#include <Games/Skyrim/Watches/EyeBoneWatch.h>
#include <Games/Skyrim/Watches/SlowLoadWatch.h>
#include <Services/AuditService.h>
#include <Services/CharacterService.h>
#include <World.h>
#include <TiltedOnlinePCH.h>
#include "TiltedOnlineApp.h"
#include <Misc/GameVM.h>
#include <Interface/Menus/SleepWaitOk.h>
#include <Interface/Menus/SleepWaitVoteLine.h>
#include <Interface/Menus/SkillsMenu.h>
#include <Interface/Menus/MapMenu.h>
#include <Interface/UI.h>
#include <Games/Skyrim/MainLoop.h>
#include <Helpers/ModuleImage.h>
#include <Helpers/PatchCheck.h>

extern std::unique_ptr<TiltedOnlineApp> g_appInstance;

struct Main;

TP_THIS_FUNCTION(TVMUpdate, int, GameVM, float);
TP_THIS_FUNCTION(TMainUpdate, short, Main);
TP_THIS_FUNCTION(TVMDestructor, uintptr_t, void);

static TVMUpdate* VMUpdate = nullptr;
static TMainUpdate* RealMainUpdate = nullptr;
static TVMDestructor* VMDestructor = nullptr;

/**
 * The turn at the client's world: the client's update runs on whichever thread the game gives it, and the readings between frames run on the main thread.
 * During a load the two can come at once. The one that comes second goes without and is called again next frame.
 * Neither waits for the other, as either may hold a lock of the game's that the other needs.
 * An update never gives way to another update: one held up by a load would otherwise keep the connection from being served.
 */
class WorldTurn
{
public:
    /** What the world is used for. */
    enum class Use
    {
        kUpdate,
        kReading
    };

    explicit WorldTurn(const Use aUse) noexcept
        : m_use(aUse)
        , m_isMine(aUse == Use::kUpdate ? BeginUpdate() : BeginReading())
    {
        static std::array<std::atomic<bool>, 2> s_said{};
        if (!m_isMine && !s_said[static_cast<size_t>(aUse)].exchange(true))
            spdlog::info("Main loop: {} was left out for a frame, as another thread used the client's world", aUse == Use::kUpdate ? "the client's update" : "the reading between frames");
    }
    ~WorldTurn() noexcept
    {
        if (m_isMine)
            s_users.fetch_add(m_use == Use::kUpdate ? -1 : 1);
    }

    TP_NOCOPYMOVE(WorldTurn);

    //! Whether the world may be used until this object goes.
    explicit operator bool() const noexcept { return m_isMine; }

private:
    /**
     * Count one more update, unless the world is being read.
     *
     * @return True when the update may run.
     */
    static bool BeginUpdate() noexcept
    {
        int users = s_users.load();
        while (users >= 0)
            if (s_users.compare_exchange_weak(users, users + 1))
                return true;
        return false;
    }

    /**
     * Take the world for a reading, unless an update runs.
     *
     * @return True when it may be read.
     */
    static bool BeginReading() noexcept
    {
        int none = 0;
        return s_users.compare_exchange_strong(none, -1);
    }

    //! How many updates run; -1 while the world is read between frames.
    static inline std::atomic<int> s_users{0};
    Use m_use;
    bool m_isMine;
};

int TP_MAKE_THISCALL(HookVMUpdate, GameVM, float a2)
{
    if (apThis->inactive == 0)
    {
        if (const WorldTurn cTurn{WorldTurn::Use::kUpdate})
            g_appInstance->Update();
    }

    return TiltedPhoques::ThisCall(VMUpdate, apThis, a2);
}

/**
 * Do our work that reads many characters at once, between frames: the sync audit's report, the watch for models that stop loading, and the copies' idles and walk.
 */
static void ReadWorldBetweenFrames() noexcept
{
    if (!entt::locator<World>::has_value())
        return;
    const WorldTurn cTurn{WorldTurn::Use::kReading};
    if (!cTurn)
        return;
    World::Get().ctx().at<AuditService>().ReportBetweenFrames();
    SlowLoadWatch::Update();
    CopyIdle::Update();
    CopyStride::Update();
}

short TP_MAKE_THISCALL(HookMainUpdate, Main)
{
#ifdef SKYRIMVR
    UnpausedMenusOnMainLoop();
    UpdateSkillsMenuChecks();
    RunDeferredSkillsTreeUpdate();
    ReleaseClosedSkillsTrees();
    RunHeldMapHide();
    VRBodySync::AddPendingWeaponBodies();
    FrameStartKills::CarryOut();
    if (entt::locator<World>::has_value())
        World::Get().GetCharacterService().LayDownStandingBodies();
    // On the main thread between frames: the client's own update may run on another thread during a load.
    BoneHold::Update();
    EyeBoneWatch::Update();
#endif
    // The shared sleep's agreed OK and the vote's line in the menu: on the main thread, before the frame's update runs the menus.
    SleepWaitOk::PressAgreedOk();
    SleepWaitVoteLine::Update();
    CharacterService::DisableQueuedCopies();
    ReadWorldBetweenFrames();

    return TiltedPhoques::ThisCall(RealMainUpdate, apThis);
}

uintptr_t TP_MAKE_THISCALL(HookVMDestructor, void)
{
    TP_EMPTY_HOOK_PLACEHOLDER

    return TiltedPhoques::ThisCall(VMDestructor, apThis);
}

/**
 * Put our work between frames in front of Main::Update by swapping the main loop's call to it, leaving the function itself as it is.
 * CBPC detours Main::Update on both games, following a jump at its start and copying the bytes it finds there without relocating them.
 * With the function detoured by us, CBPC's copy held our hook's first call, which then landed in the heap and crashed the game at the main menu.
 * A call another plugin swapped first is swapped again on top: our hook then calls that plugin's code, which calls Main::Update.
 *
 * @return True when the call was swapped; false when it is not the expected call, which is then left alone.
 */
static bool SwapMainUpdateCall() noexcept
{
    uint8_t* pCall = MainLoop::FindMainUpdateCall();
    const ModuleImage::Range cGame = ModuleImage::RangeOf(GetModuleHandleW(nullptr));
    if (!PatchCheck::IsCallToOrSwapped(pCall, MainLoop::FindMainUpdate(), cGame.Begin, cGame.End))
    {
        spdlog::error("Main loop: {} is not the call to Main::Update ({}), leaving it alone; the work between frames does not run "
                      "(the Sleep/Wait OK works as in the game and time is not shared, queued copies are not switched off there, and no NPC dies on another game's word)",
                      fmt::ptr(pCall), PatchCheck::Bytes(pCall, PatchCheck::kCallLength));
        return false;
    }
    TiltedPhoques::SwapCall(pCall, RealMainUpdate, &HookMainUpdate);
    return true;
}

static TiltedPhoques::Initializer s_mainHooks(
    []()
    {
        POINTER_SKYRIMSE(TVMUpdate, cVMUpdate, 53926, 53926);
        VMUpdate = cVMUpdate.Get();
        TP_HOOK(&VMUpdate, HookVMUpdate);

        // The shared sleep's agreed OK and its line in the menu need our work before Main::Update.
        if (SwapMainUpdateCall())
            SleepWaitOk::EnableHold();

#ifndef SKYRIMVR
        // An empty placeholder, and the address does not exist on VR.
        POINTER_SKYRIMSE(TVMDestructor, cVMDestructor, 40412, 40412);
        VMDestructor = cVMDestructor.Get();
        TP_HOOK(&VMDestructor, HookVMDestructor);
#endif
    });

