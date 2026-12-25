#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/Watches/LongWaits.h>
#include <Games/Skyrim/Watches/SlowLoadWatch.h>

#include <CrashHandler.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESObjectWEAP.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Games/Skyrim/Misc/BipedAnim.h>
#include <Helpers/GameScreens.h>
#include <Helpers/Throttle.h>
#include <PlayerCharacter.h>
#include <World.h>

namespace
{
//! Marks a wait as this player's own weapon's; the rest is its form id.
constexpr uint64_t cOwnWeapon = 1ull << 32;
//! About two cells: a character farther off may rightly have no model.
constexpr float cCloseBy = 8192.f;
constexpr uint32_t cMostReports = 3;
constexpr auto cBetweenReports = std::chrono::seconds(60);
//! Right after a loading screen everything still loads.
constexpr auto cAfterLoadingScreen = std::chrono::seconds(15);

/**
 * Tell whether an actor's body shows a weapon, in the hand or in its sheath.
 *
 * @param apActor The actor.
 * @param acpWeapon The weapon.
 * @return True when it does, or when the body cannot be told.
 */
bool IsOnBody(Actor* apActor, const TESForm* acpWeapon) noexcept
{
    BipedAnim* const* ppBody = apActor->GetBiped(false);
    const BipedAnim* pBody = ppBody ? *ppBody : nullptr;
    if (!pBody)
        return true;
    for (size_t slot = BipedAnim::kBodyPartCount; slot < BipedAnim::kPartCount; ++slot)
        if (pBody->Parts[slot].pItem == acpWeapon && pBody->Parts[slot].pShown3D)
            return true;
    return false;
}

/**
 * List what waits for its model now: this player's weapon, and the characters close by that this client made or was given.
 *
 * @param apPlayer This player, with their body.
 * @return What waits: a character's form id, or a weapon's with cOwnWeapon.
 */
std::vector<uint64_t> WhatWaits(PlayerCharacter* apPlayer) noexcept
{
    std::vector<uint64_t> waiting;
    const TESForm* pWeapon = apPlayer->GetEquippedWeapon(1);
    // A weapon of the bare hands' kind has no model.
    if (pWeapon && pWeapon->formType == FormType::Weapon && static_cast<const TESObjectWEAP*>(pWeapon)->GetKind() != TESObjectWEAP::Kind::HandToHand && !IsOnBody(apPlayer, pWeapon))
        waiting.push_back(cOwnWeapon | pWeapon->formID);

    const auto view = World::Get().view<FormIdComponent, WaitingFor3D>();
    for (const auto cEntity : view)
    {
        const Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(cEntity).Id));
        if (!pActor || pActor->IsDisabled() || !pActor->parentCell || !pActor->parentCell->IsAttached())
            continue;
        if (glm::distance(glm::vec3(pActor->position), glm::vec3(apPlayer->position)) < cCloseBy)
            waiting.push_back(pActor->formID);
    }
    return waiting;
}

/**
 * Log one wait, and have every thread logged with a long one: three times a session at most, a minute apart.
 *
 * @param acTold The wait.
 * @param aNow When it is told.
 */
void Tell(const LongWaits::Told& acTold, const LongWaits::TTime aNow) noexcept
{
    static uint32_t s_reports = 0;
    static LongWaits::TTime s_nextReport{};
    const auto cFormId = static_cast<uint32_t>(acTold.Who);
    const char* pWhat = acTold.Who & cOwnWeapon ? "this player's weapon" : "character";
    const float cSeconds = std::chrono::duration<float>(acTold.For).count();
    if (!acTold.StillWaits)
    {
        spdlog::info("SlowLoad: {} {:X} no longer waits for its model, after {:.1f} s", pWhat, cFormId, cSeconds);
        return;
    }
    const bool cWithThreads = s_reports < cMostReports && aNow >= s_nextReport;
    spdlog::warn("SlowLoad: {} {:X} has waited {:.1f} s for its model{}", pWhat, cFormId, cSeconds, cWithThreads ? "; where every thread is:" : "");
    if (!cWithThreads)
        return;
    ++s_reports;
    s_nextReport = aNow + cBetweenReports;
    FreezeWatchdog::AskForThreads();
}
} // namespace

namespace SlowLoadWatch
{
/**
 * Look at what waits for its model, twice a second; between frames on the main thread, from the main loop.
 */
void Update() noexcept
{
    static LongWaits s_waits;
    static uint32_t s_loadingScreens = 0;
    static LongWaits::TTime s_quietUntil{};
    static Throttle s_look(500ms);
    if (!s_look.TakeTurn())
        return;

    const auto cNow = std::chrono::steady_clock::now();
    const uint32_t cLoadingScreens = UI::LoadingScreensQueued();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (cLoadingScreens != s_loadingScreens || !pPlayer || !pPlayer->GetNiNode() || GameScreens::IsLoading() || GameScreens::IsMainMenu())
    {
        s_loadingScreens = cLoadingScreens;
        s_quietUntil = cNow + cAfterLoadingScreen;
        s_waits.Forget();
        return;
    }
    // A menu that pauses the game can hold back the model of a weapon equipped in it.
    if (UI::IsGamePaused())
    {
        s_waits.Forget();
        return;
    }
    if (cNow < s_quietUntil)
        return;
    for (const LongWaits::Told& acTold : s_waits.Look(WhatWaits(pPlayer), cNow))
        Tell(acTold, cNow);
}
} // namespace SlowLoadWatch
