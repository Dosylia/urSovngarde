#include <TiltedOnlinePCH.h>

#ifdef SKYRIMVR
#include <Actor.h>
#include <Events/EventDispatcher.h>
#include <Forms/TESForm.h>
#include <Games/ActorExtension.h>
#include <Helpers/PatchCheck.h>

#include <mutex>

/**
 * A copy hit by nobody here is not told to this game's scripts.
 * Such a hit has no attacker: PLANCK reports one for each physical bump, and a copy moved to where its owner has it bumps into its seat and its neighbours far more often than the original.
 * Its owner's game decides what happens to the NPC and runs the same scripts on the hits it takes there.
 * A script can take the missing attacker for an attacker it looks for and cannot find: in the Helgen intro, Lokir died on his cart in the game that only showed him.
 * A hit with an attacker, a player's, an NPC's or a trap's, goes through.
 */
namespace
{
using THandHitToScripts = uint32_t(__fastcall)(void* apVmSink, const TESHitEvent* apEvent, void* apSource);
THandHitToScripts* RealHandHitToScripts = nullptr;

/**
 * Check whether a hit has no attacker and lands on an actor another game runs.
 *
 * @param acEvent The hit.
 * @return True for a hit by nobody on a copy.
 */
bool IsByNobodyOnCopy(const TESHitEvent& acEvent) noexcept
{
    if (acEvent.hitter || !acEvent.hit)
        return false;
    Actor* pActor = Cast<Actor>(acEvent.hit);
    const ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
    return pExtension && pExtension->IsRemote();
}

/**
 * Log the hits kept from the scripts: the last one and how many there were, at most once every 30 s.
 *
 * @param acEvent The hit.
 */
void NoteKept(const TESHitEvent& acEvent) noexcept
{
    constexpr std::chrono::seconds cBetweenLines{30};
    static std::mutex s_lock;
    static std::chrono::steady_clock::time_point s_nextLine{};
    static uint32_t s_kept = 0;

    std::scoped_lock lock(s_lock);
    ++s_kept;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_nextLine)
        return;
    s_nextLine = cNow + cBetweenLines;

    spdlog::info("HitByNobody: copy {:X} was hit by nobody here (source {:X}, projectile {:X}); not told to this game's scripts ({} such hit(s) since the last line)", acEvent.hit->formID,
                 acEvent.source, acEvent.projectile, s_kept);
    s_kept = 0;
}

uint32_t __fastcall HookHandHitToScripts(void* apVmSink, const TESHitEvent* apEvent, void* apSource)
{
    if (apEvent && IsByNobodyOnCopy(*apEvent))
    {
        NoteKept(*apEvent);
        return 0; // go on with the next listener
    }
    return RealHandHitToScripts(apVmSink, apEvent, apSource);
}

TiltedPhoques::Initializer s_handHitToScriptsHook(
    []()
    {
        // SkyrimVM's listener for hits (BSTEventSink<TESHitEvent>), the one place that raises OnHit, whoever sent the hit.
        // No address library names it, so its first bytes are checked.
        auto* pFunction = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr)) + 0x961C30;
        if (!PatchCheck::Is(pFunction, {0x48, 0x8B, 0xC4, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0xC7, 0x40, 0xC8, 0xFE, 0xFF, 0xFF, 0xFF}))
        {
            spdlog::warn("HitByNobody: the scripts' listener for hits is not the expected code ({}); scripts here hear of every hit on a copy", PatchCheck::Bytes(pFunction, 20));
            return;
        }
        RealHandHitToScripts = reinterpret_cast<THandHitToScripts*>(pFunction);
        TP_HOOK(&RealHandHitToScripts, HookHandHitToScripts);
    });
} // namespace
#endif
