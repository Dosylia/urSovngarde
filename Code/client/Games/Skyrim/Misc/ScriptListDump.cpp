#include <TiltedOnlinePCH.h>

#ifdef SKYRIMVR
#include <Games/TES.h>
#include <Misc/GameVM.h>

/**
 * The game's list of waiting scripts is left out while script logging is off.
 * When more than a hundred scripts wait for several seconds, the game writes what each of them does to the script log.
 * It first waits for every script to stop, for up to 30 seconds, and draws no frame meanwhile: the game hangs and the connection goes unserved.
 * With script logging off the list is written nowhere, so nothing is lost without it.
 * A save waits for the scripts in a function of its own, which stays as it is.
 */
namespace
{
TP_THIS_FUNCTION(TListWaitingScripts, void, GameVM);
TListWaitingScripts* RealListWaitingScripts = nullptr;

/**
 * Check whether the player has the game write its script log, by bEnableLogging under [Papyrus] in Skyrim's ini file.
 *
 * @return True when it does, or when the setting cannot be found.
 */
bool IsScriptLogOn() noexcept
{
    INISettingCollection* pSettings = INISettingCollection::Get();
    const Setting* pLogging = pSettings ? pSettings->GetSetting("bEnableLogging:Papyrus") : nullptr;
    return !pLogging || pLogging->AsBool();
}

/**
 * The game's SkyrimVM::DumpStacks: stop every script and write to the script log what each was doing. Left out while that log is off.
 * The game asks for it once a minute at most, and the console command DumpPapyrusStacks asks for it too.
 */
void TP_MAKE_THISCALL(HookListWaitingScripts, GameVM)
{
    if (!IsScriptLogOn())
    {
        spdlog::info("ScriptListDump: the game's list of waiting scripts is left out, as script logging is off; it can hang the game for 30 s");
        return;
    }
    TiltedPhoques::ThisCall(RealListWaitingScripts, apThis);
}

TiltedPhoques::Initializer s_listWaitingScriptsHook(
    []()
    {
        // The VR address is known; the flat game's id for this function is not.
        POINTER_SKYRIMSE(TListWaitingScripts, cListWaitingScripts, 53209, 53209);
        RealListWaitingScripts = cListWaitingScripts.Get();
        TP_HOOK(&RealListWaitingScripts, HookListWaitingScripts);
    });
} // namespace
#endif
