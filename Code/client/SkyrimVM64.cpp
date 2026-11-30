#include <Games/Skyrim/VR/VRBodySync.h>
#include <Games/Skyrim/Watches/BoneHold.h>
#include <Games/Skyrim/Watches/EyeBoneWatch.h>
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

int TP_MAKE_THISCALL(HookVMUpdate, GameVM, float a2)
{
    if (apThis->inactive == 0)
        g_appInstance->Update();

    return TiltedPhoques::ThisCall(VMUpdate, apThis, a2);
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
                      "(the Sleep/Wait OK works as in the game and time is not shared, queued copies are not switched off there)",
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

