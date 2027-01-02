#include "Projectile.h"
#include <Games/Skyrim/Forms/TESObjectWEAP.h>
#include <Games/Skyrim/Forms/MagicItem.h>
#include <Games/Skyrim/Forms/TESAmmo.h>
#include <Actor.h>
#include <Games/ActorExtension.h>
#include <World.h>
#include <Events/ProjectileLaunchedEvent.h>
#include <Games/Skyrim/Forms/TESObjectCELL.h>
#include <Games/Skyrim/Forms/EffectSetting.h>
#include <Games/Skyrim/Components/TESModel.h>
#include <Forms/SpellItem.h>
#include <Helpers/ReadableMemory.h>
#include <Helpers/PatchCheck.h>
#include <Games/Skyrim/VR/VRBodySync.h>
#include <PlayerCharacter.h>
#include <Audit/ImpactAudit.h>
#include <atomic>

TP_THIS_FUNCTION(TLaunch, BSPointerHandle<Projectile>*, BSPointerHandle<Projectile>, Projectile::LaunchData& arData);
static TLaunch* RealLaunch = nullptr;

BSPointerHandle<Projectile>* Projectile::Launch(BSPointerHandle<Projectile>* apResult, LaunchData& apLaunchData) noexcept
{
    BSPointerHandle<Projectile>* result = TiltedPhoques::ThisCall(RealLaunch, apResult, apLaunchData);

    TP_ASSERT(result, "No projectile handle returned.");
    if (!result)
    {
        spdlog::error("No projectile handle returned.");
        return nullptr;
    }

    TESObjectREFR* pObject = TESObjectREFR::GetByHandle(result->handle.iBits);
    Projectile* pProjectile = Cast<Projectile>(pObject);

    TP_ASSERT(pProjectile, "No projectile found.");
    if (!pProjectile)
    {
        spdlog::error("No projectile found.");
        return nullptr;
    }

    pProjectile->fPower = apLaunchData.fPower;

    return result;
}

// The form id behind a LaunchData pointer, or 0 on VR unless that id maps back to this pointer.
// A wrong layout then costs an unsynced projectile, not a crash.
static uint32_t ValidFormId(const void* apForm) noexcept
{
    if (!apForm)
        return 0;

#ifdef SKYRIMVR
    if (!ReadableMemory::IsReadable(apForm, sizeof(TESForm)))
        return 0;
#endif

    const auto* pForm = static_cast<const TESForm*>(apForm);
    const uint32_t formId = pForm->formID;

#ifdef SKYRIMVR
    if (TESForm::GetById(formId) != pForm)
        return 0;
#endif

    return formId;
}

/**
 * Say what a projectile made at run time looks like, and of which spell and effect it is.
 * It exists in this game alone, so no other player sees the shot, and its id tells nothing of where it comes from.
 * Said once for shots of one kind in a row.
 *
 * @param aProjectileId The projectile's form id.
 * @param aSpellId The form id of the spell that launched it, or 0 for none.
 */
static void LogMadeAtRunTime(const uint32_t aProjectileId, const uint32_t aSpellId) noexcept
{
    static std::atomic<uint32_t> s_lastSaid{0};
    if (!TESForm::IsTemporaryId(aProjectileId) || s_lastSaid.exchange(aProjectileId) == aProjectileId)
        return;

    const auto* pModel = Cast<TESModel>(TESForm::GetById(aProjectileId));
    const auto* pSpell = Cast<MagicItem>(TESForm::GetById(aSpellId));
    const auto* pName = Cast<TESFullName>(pSpell);
    const bool cHasEffect = pSpell && pSpell->listOfEffects.length > 0 && pSpell->listOfEffects[0];
    const EffectSetting* pEffect = cHasEffect ? pSpell->listOfEffects[0]->pEffectSetting : nullptr;
    const auto cTextOf = [](const char* apText) { return apText ? apText : "?"; };
    spdlog::info("Projectile {:X} was made at run time, so the other players do not see it: model '{}', spell {:X} '{}', its first effect {:X} '{}'", aProjectileId,
                 cTextOf(pModel ? pModel->name.AsAscii() : nullptr), aSpellId, cTextOf(pName ? pName->value.AsAscii() : nullptr), pEffect ? pEffect->formID : 0,
                 cTextOf(pEffect ? pEffect->fullName.value.AsAscii() : nullptr));
}

// A held spell is cast again on its caster's copy, and each frame a flame or a beam takes its shooter's aim.
// A copy's aim is its body's. The real spell follows the hand, as turned by whatever spell mods the caster runs.
// So the real one's angles travel with the VR pose, and these calls give them to the copy's.
// They are the four calls to the actor's aim in the flame's and the beam's updates, heading then pitch in each.
// The flat game makes the same four calls, and there too a VR player's copy has no aim of its own: its body plays no aiming animation.
#ifdef SKYRIMVR
// The updates are VR 0x140768570 (flame) and 0x14075E720 (beam).
constexpr uintptr_t kAimHeading = 0x6104F0;
constexpr uintptr_t kAimPitch = 0x610590;
constexpr uintptr_t kFlameHeadingCall = 0x76869B;
constexpr uintptr_t kFlamePitchCall = 0x7686AE;
constexpr uintptr_t kBeamHeadingCall = 0x75E8CF;
constexpr uintptr_t kBeamPitchCall = 0x75E8E2;
// This player's own angles are read where each update turns its spell to its hand: a launch's angles can be the game's aim assist.
constexpr uintptr_t kHandAim = 0x778ED0;
constexpr uintptr_t kFlameHandAimCall = 0x76875B;
constexpr uintptr_t kBeamHandAimCall = 0x75E987;
#else
// The actor's aim, and the flame's and the beam's updates with how far into each they call it, checked on SkyrimSE.exe 1.7.104.
constexpr uint32_t kAimHeadingId = 37929;
constexpr uint32_t kAimPitchId = 37930;
constexpr uint32_t kFlameUpdateId = 43894;
constexpr uint32_t kBeamUpdateId = 43749;
constexpr size_t kFlameHeadingOffset = 0x128;
constexpr size_t kFlamePitchOffset = 0x13B;
constexpr size_t kBeamHeadingOffset = 0x1AB;
constexpr size_t kBeamPitchOffset = 0x1BE;
#endif

using TActorAim = float(Actor*);
static TActorAim* RealFlameHeading = nullptr;
static TActorAim* RealFlamePitch = nullptr;
static TActorAim* RealBeamHeading = nullptr;
static TActorAim* RealBeamPitch = nullptr;

#ifdef SKYRIMVR
using THandAim = void(Projectile*, const void*);
static THandAim* RealFlameHandAim = nullptr;
static THandAim* RealBeamHandAim = nullptr;
#endif

/**
 * Check if a second has passed since this said true last for one log line, so the line is written at most once a second.
 * The updates can run on any thread.
 *
 * @param aNext When the line may be written next, in milliseconds of the steady clock; moved on a second when this says true.
 * @return True when the line may be written now.
 */
static bool SecondPassed(std::atomic<int64_t>& aNext) noexcept
{
    const int64_t cNow = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    int64_t next = aNext.load(std::memory_order_relaxed);
    return cNow >= next && aNext.compare_exchange_strong(next, cNow + 1000);
}

/**
 * Read where the owner of another player's copy aims its held spell, as its pose carries it.
 *
 * @param apShooter The actor the flame or the beam belongs to, or null.
 * @param aZAngle Set to the heading, in radians, when there is an aim.
 * @param aXAngle Set to the pitch, in radians, when there is an aim.
 * @return True for another player's copy whose pose carries an aim; false for any other actor, which keeps the game's own aim.
 */
static bool OwnerSpellAim(const Actor* apShooter, float& aZAngle, float& aXAngle) noexcept
{
    if (!apShooter)
        return false;
    const ActorExtension* pExtension = const_cast<Actor*>(apShooter)->GetExtension();
    return pExtension && pExtension->IsRemotePlayer() && VRBodySync::CopySpellAim(apShooter->formID, aZAngle, aXAngle);
}

/**
 * Log where a copy's held spell goes and how far it passes from this player, at most once a second.
 *
 * @param apShooter The copy holding the spell.
 * @param aZAngle The spell's heading, in radians.
 * @param aXAngle The spell's pitch, in radians.
 */
static void SayCopySpellAim(const Actor* apShooter, const float aZAngle, const float aXAngle) noexcept
{
    static std::atomic<int64_t> s_next{0};
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !SecondPassed(s_next))
        return;
    const glm::vec3 cWay = glm::vec3(pPlayer->position) - glm::vec3(apShooter->position);
    const float cToPlayer = std::atan2(cWay.x, cWay.y);
    spdlog::info("SpellAimDiag: copy {:X}'s held spell goes heading {:.1f}, pitch {:.1f}; this player is {:.1f} degrees off it, {:.0f} units away", apShooter->formID,
                 glm::degrees(aZAngle), glm::degrees(aXAngle), glm::degrees(std::remainder(cToPlayer - aZAngle, glm::two_pi<float>())), glm::length(cWay));
}

/**
 * The flame's call to its shooter's heading: the owner's aim for another player's copy, the game's own otherwise.
 *
 * @param apShooter The actor the flame belongs to.
 * @return The heading, in radians.
 */
static float HookFlameHeading(Actor* apShooter)
{
    float zAngle = 0.f, xAngle = 0.f;
    if (!OwnerSpellAim(apShooter, zAngle, xAngle))
        return RealFlameHeading(apShooter);
    SayCopySpellAim(apShooter, zAngle, xAngle);
    return zAngle;
}

/**
 * The flame's call to its shooter's pitch: the owner's aim for another player's copy, the game's own otherwise.
 *
 * @param apShooter The actor the flame belongs to.
 * @return The pitch, in radians.
 */
static float HookFlamePitch(Actor* apShooter)
{
    float zAngle = 0.f, xAngle = 0.f;
    return OwnerSpellAim(apShooter, zAngle, xAngle) ? xAngle : RealFlamePitch(apShooter);
}

/**
 * The beam's call to its shooter's heading: the owner's aim for another player's copy, the game's own otherwise.
 *
 * @param apShooter The actor the beam belongs to.
 * @return The heading, in radians.
 */
static float HookBeamHeading(Actor* apShooter)
{
    float zAngle = 0.f, xAngle = 0.f;
    if (!OwnerSpellAim(apShooter, zAngle, xAngle))
        return RealBeamHeading(apShooter);
    SayCopySpellAim(apShooter, zAngle, xAngle);
    return zAngle;
}

/**
 * The beam's call to its shooter's pitch: the owner's aim for another player's copy, the game's own otherwise.
 *
 * @param apShooter The actor the beam belongs to.
 * @return The pitch, in radians.
 */
static float HookBeamPitch(Actor* apShooter)
{
    float zAngle = 0.f, xAngle = 0.f;
    return OwnerSpellAim(apShooter, zAngle, xAngle) ? xAngle : RealBeamPitch(apShooter);
}

#ifdef SKYRIMVR
static void NoteHandAim(const Projectile* apThis) noexcept
{
    VRBodySync::NoteSpellAim(apThis->rotation.z, apThis->rotation.x);

    static std::atomic<int64_t> s_next{0};
    if (const PlayerCharacter* pPlayer = PlayerCharacter::Get(); pPlayer && SecondPassed(s_next))
        spdlog::info("SpellAimDiag: this player's held spell goes heading {:.1f}, pitch {:.1f}; its body at heading {:.1f}", glm::degrees(apThis->rotation.z),
                     glm::degrees(apThis->rotation.x), glm::degrees(pPlayer->rotation.z));
}

static void HookFlameHandAim(Projectile* apThis, const void* apHandMatrix)
{
    RealFlameHandAim(apThis, apHandMatrix);
    NoteHandAim(apThis);
}

static void HookBeamHandAim(Projectile* apThis, const void* apHandMatrix)
{
    RealBeamHandAim(apThis, apHandMatrix);
    NoteHandAim(apThis);
}

#endif

/**
 * The four calls to the actor's aim in the flame's and the beam's updates, and the two aim functions they call.
 */
struct CopyAimCalls
{
    uint8_t* pFlameHeading = nullptr;
    uint8_t* pFlamePitch = nullptr;
    uint8_t* pBeamHeading = nullptr;
    uint8_t* pBeamPitch = nullptr;
    uintptr_t AimHeading = 0;
    uintptr_t AimPitch = 0;
};

/**
 * Find the four calls to the actor's aim in the flame's and the beam's updates.
 *
 * @return Where each call is and the aim functions they must call; null calls and functions when the game's addresses are not known.
 */
static CopyAimCalls FindCopyAimCalls() noexcept
{
#ifdef SKYRIMVR
    const auto cExe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto cAt = [cExe](const uintptr_t aOffset) { return reinterpret_cast<uint8_t*>(cExe + aOffset); };
    return {cAt(kFlameHeadingCall), cAt(kFlamePitchCall), cAt(kBeamHeadingCall), cAt(kBeamPitchCall), cExe + kAimHeading, cExe + kAimPitch};
#else
    const VersionDbPtr<uint8_t> aimHeading(kAimHeadingId);
    const VersionDbPtr<uint8_t> aimPitch(kAimPitchId);
    const VersionDbPtr<uint8_t> flameUpdate(kFlameUpdateId);
    const VersionDbPtr<uint8_t> beamUpdate(kBeamUpdateId);
    return {PatchCheck::At(flameUpdate.Get(), kFlameHeadingOffset), PatchCheck::At(flameUpdate.Get(), kFlamePitchOffset),
            PatchCheck::At(beamUpdate.Get(), kBeamHeadingOffset),   PatchCheck::At(beamUpdate.Get(), kBeamPitchOffset),
            reinterpret_cast<uintptr_t>(aimHeading.Get()),          reinterpret_cast<uintptr_t>(aimPitch.Get())};
#endif
}

/**
 * Check that the four calls are the game's own calls to the actor's aim, so swapping them changes nothing else.
 *
 * @param acCalls The calls FindCopyAimCalls found.
 * @return True when each one calls the aim it should.
 */
static bool AreCopyAimCalls(const CopyAimCalls& acCalls) noexcept
{
    if (!acCalls.AimHeading || !acCalls.AimPitch)
        return false;
    const bool cFlameCallsAim = PatchCheck::IsCallTo(acCalls.pFlameHeading, acCalls.AimHeading) && PatchCheck::IsCallTo(acCalls.pFlamePitch, acCalls.AimPitch);
    const bool cBeamCallsAim = PatchCheck::IsCallTo(acCalls.pBeamHeading, acCalls.AimHeading) && PatchCheck::IsCallTo(acCalls.pBeamPitch, acCalls.AimPitch);
    return cFlameCallsAim && cBeamCallsAim;
}

/**
 * Log the four calls' bytes when one of them is not the game's call to the actor's aim.
 *
 * @param acCalls The calls FindCopyAimCalls found.
 */
static void SayUnexpectedCopyAimCalls(const CopyAimCalls& acCalls) noexcept
{
    spdlog::error("Projectile: the flame's or the beam's aim calls are not the expected code ({}, {}, {}, {}); another player's held spell follows its copy's body",
                  PatchCheck::Bytes(acCalls.pFlameHeading, PatchCheck::kCallLength), PatchCheck::Bytes(acCalls.pFlamePitch, PatchCheck::kCallLength),
                  PatchCheck::Bytes(acCalls.pBeamHeading, PatchCheck::kCallLength), PatchCheck::Bytes(acCalls.pBeamPitch, PatchCheck::kCallLength));
}

#ifdef SKYRIMVR
/**
 * The two calls that turn this player's own held spell to its hand, in the flame's and the beam's updates, and the hand aim they call.
 */
struct HandAimCalls
{
    uint8_t* pFlameHandAim = nullptr;
    uint8_t* pBeamHandAim = nullptr;
    uintptr_t HandAim = 0;
};

/**
 * Find the two calls that turn this player's own held spell to its hand.
 *
 * @return Where each call is, and the hand aim they must call.
 */
static HandAimCalls FindHandAimCalls() noexcept
{
    const auto cExe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    return {reinterpret_cast<uint8_t*>(cExe + kFlameHandAimCall), reinterpret_cast<uint8_t*>(cExe + kBeamHandAimCall), cExe + kHandAim};
}

/**
 * Check that the two calls are the game's calls to the hand aim, where this player's own aim is read for its pose.
 *
 * @param acCalls The calls FindHandAimCalls found.
 * @return True when both call the hand aim; when not, their bytes are logged.
 */
static bool AreHandAimCalls(const HandAimCalls& acCalls) noexcept
{
    if (PatchCheck::IsCallTo(acCalls.pFlameHandAim, acCalls.HandAim) && PatchCheck::IsCallTo(acCalls.pBeamHandAim, acCalls.HandAim))
        return true;
    spdlog::error("Projectile: the flame's or the beam's hand aim calls are not the expected code ({}, {}); another player's held spell follows its copy's body",
                  PatchCheck::Bytes(acCalls.pFlameHandAim, PatchCheck::kCallLength), PatchCheck::Bytes(acCalls.pBeamHandAim, PatchCheck::kCallLength));
    return false;
}

/**
 * Read this player's own held-spell aim where each update turns the spell to its hand, so it travels with its pose.
 *
 * @param acCalls The calls FindHandAimCalls found, checked.
 */
static void SwapHandAimCalls(const HandAimCalls& acCalls) noexcept
{
    TiltedPhoques::SwapCall(acCalls.pFlameHandAim, RealFlameHandAim, &HookFlameHandAim);
    TiltedPhoques::SwapCall(acCalls.pBeamHandAim, RealBeamHandAim, &HookBeamHandAim);
}
#endif

#ifdef SKYRIMVR
// Returned as a pointer: whatever the game leaves in RAX is passed back to its caller.
TP_THIS_FUNCTION(TAddImpact, void*, Projectile, TESObjectREFR* apHit, const NiPoint3& acWhere, const NiPoint3& acVelocity, void* apCollidable, int32_t aShape, uint32_t aFlags);
static TAddImpact* RealAddImpact = nullptr;

//! The base Projectile::AddImpact (SE 43012); every projectile kind's own impact ends in it.
constexpr uint32_t kAddImpactId = 43012;
//! Where the collision filter sits in Havok's collidable.
constexpr size_t kCollidableFilterOffset = 0x2C;
//! The collision layer, in the filter's low seven bits.
constexpr uint32_t kLayerMask = 0x7F;

/**
 * Read the collision layer of what a projectile hit.
 *
 * @param apCollidable Havok's collidable hit, or null.
 * @return The layer; 0 when there is no collidable, or its filter cannot be read.
 */
static uint32_t LayerOf(const void* apCollidable) noexcept
{
    const auto* pFilter = apCollidable ? static_cast<const uint8_t*>(apCollidable) + kCollidableFilterOffset : nullptr;
    if (!pFilter || !ReadableMemory::IsReadable(pFilter, sizeof(uint32_t)))
        return 0;
    return *reinterpret_cast<const uint32_t*>(pFilter) & kLayerMask;
}

/**
 * Tell the sync audit where a projectile hit, then let the game make the impact.
 * The game may call it off the main thread, so the audit only copies what it needs under its lock.
 *
 * @param apThis The projectile.
 * @param apHit The reference hit, or null for the ground.
 * @param acWhere The impact point.
 * @param acVelocity The projectile's velocity.
 * @param apCollidable Havok's collidable hit, or null.
 * @param aShape The game's own sixth argument, passed on.
 * @param aFlags The game's own seventh argument, passed on.
 * @return What the game's impact returns.
 */
static void* TP_MAKE_THISCALL(HookAddImpact, Projectile, TESObjectREFR* apHit, const NiPoint3& acWhere, const NiPoint3& acVelocity, void* apCollidable, int32_t aShape,
                             uint32_t aFlags)
{
    ImpactAudit::NoteLanded(apThis, apThis->baseForm, apHit ? apHit->formID : 0, acWhere, LayerOf(apCollidable));
    return TiltedPhoques::ThisCall(RealAddImpact, apThis, apHit, acWhere, acVelocity, apCollidable, aShape, aFlags);
}

/**
 * Hook where projectiles hit, for the sync audit, unless the function is not the expected one.
 */
static void HookImpacts() noexcept
{
    const VersionDbPtr<uint8_t> addImpact(kAddImpactId);
    uint8_t* pFunction = addImpact.Get();
    // mov r11, rsp; push rbp, rsi, rdi, r12, r13, r14, r15.
    if (!PatchCheck::Is(pFunction, {0x4C, 0x8B, 0xDC, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57}))
    {
        spdlog::warn("Projectile: {} is not the impact function ({}); the sync audit will not see where projectiles land", fmt::ptr(pFunction), PatchCheck::Bytes(pFunction, 14));
        return;
    }
    RealAddImpact = reinterpret_cast<TAddImpact*>(pFunction);
    TP_HOOK(&RealAddImpact, HookAddImpact);
    ImpactAudit::NoteHooked();
}
#endif

/**
 * Give another player's copy its owner's held-spell aim, on VR and on flat, by swapping the game's calls to the actor's aim in the flame's and the beam's updates.
 * On VR the calls that turn this player's own spell to its hand are swapped too, so its aim travels with its pose.
 * Nothing is swapped unless every call is the expected one.
 */
static void HookHeldSpellAim() noexcept
{
    const CopyAimCalls cCalls = FindCopyAimCalls();
    if (!AreCopyAimCalls(cCalls))
    {
        SayUnexpectedCopyAimCalls(cCalls);
        return;
    }
#ifdef SKYRIMVR
    const HandAimCalls cHandCalls = FindHandAimCalls();
    if (!AreHandAimCalls(cHandCalls))
        return;
#endif
    TiltedPhoques::SwapCall(cCalls.pFlameHeading, RealFlameHeading, &HookFlameHeading);
    TiltedPhoques::SwapCall(cCalls.pFlamePitch, RealFlamePitch, &HookFlamePitch);
    TiltedPhoques::SwapCall(cCalls.pBeamHeading, RealBeamHeading, &HookBeamHeading);
    TiltedPhoques::SwapCall(cCalls.pBeamPitch, RealBeamPitch, &HookBeamPitch);
#ifdef SKYRIMVR
    SwapHandAimCalls(cHandCalls);
#endif
}

BSPointerHandle<Projectile>* TP_MAKE_THISCALL(HookLaunch, BSPointerHandle<Projectile>, Projectile::LaunchData& arData)
{
    // sync concentration spells through spell cast sync, the rest through projectile sync
    if (arData.pSpell)
    {
        if (auto* pSpell = Cast<SpellItem>(arData.pSpell))
        {
            if (pSpell->eCastingType == MagicSystem::CastingType::CONCENTRATION)
            {
                return TiltedPhoques::ThisCall(RealLaunch, apThis, arData);
            }
        }
    }

    if (arData.pShooter)
    {
        Actor* pActor = Cast<Actor>(arData.pShooter);
        if (pActor)
        {
            ActorExtension* pExtendedActor = pActor->GetExtension();
            // Null for most creatures.
            if (pExtendedActor && pExtendedActor->IsRemote())
            {
#ifdef SKYRIMVR
                // The owner syncs this projectile, so the local copy must go.
                // VR's LaunchSpell does not null-check the result, so launch it and delete it on the main thread.
                auto* pResult = TiltedPhoques::ThisCall(RealLaunch, apThis, arData);
                if (pResult && pResult->handle.iBits && entt::locator<World>::has_value())
                {
                    World::Get().GetRunner().Queue(
                        [handle = pResult->handle.iBits]()
                        {
                            if (TESObjectREFR* pObject = TESObjectREFR::GetByHandle(handle))
                            {
                                pObject->Disable();
                                pObject->Delete();
                            }
                        });
                }
                return pResult;
#else
                apThis->handle.iBits = 0;
                return apThis;
#endif
            }
        }
    }

    ProjectileLaunchedEvent Event{};
    Event.Origin = arData.Origin;
    Event.ProjectileBaseID = ValidFormId(arData.pProjectileBase);
    Event.ShooterID = ValidFormId(arData.pShooter);
    Event.WeaponID = ValidFormId(arData.pFromWeapon);
    Event.AmmoID = ValidFormId(arData.pFromAmmo);
    Event.ZAngle = arData.fZAngle;
    Event.XAngle = arData.fXAngle;
    Event.YAngle = arData.fYAngle;
    Event.ParentCellID = ValidFormId(arData.pParentCell);
    Event.SpellID = ValidFormId(arData.pSpell);

    // TEMPORARY: logs which ids resolved, for the first ten launches and every spell launch.
    // Tools/VR/session-report.py reads these lines.
    static uint32_t s_launchesLogged = 0;
    if (s_launchesLogged < 10 || Event.SpellID != 0)
    {
        ++s_launchesLogged;
        spdlog::info("Projectile launch: shooter {:X}, base {:X}, weapon {:X}, ammo {:X}, cell {:X}, spell {:X}", Event.ShooterID, Event.ProjectileBaseID,
                     Event.WeaponID, Event.AmmoID, Event.ParentCellID, Event.SpellID);
    }
    LogMadeAtRunTime(Event.ProjectileBaseID, Event.SpellID);
    Event.CastingSource = arData.eCastingSource;
    Event.UnkBool1 = arData.bUnkBool1;
    Event.Area = arData.iArea;
    Event.Power = arData.fPower;
    Event.Scale = arData.fScale;
    Event.AlwaysHit = arData.bAlwaysHit;
    Event.NoDamageOutsideCombat = arData.bNoDamageOutsideCombat;
    Event.AutoAim = arData.bAutoAim;
    Event.UnkBool2 = arData.bUnkBool2;
    Event.DeferInitialization = arData.bDeferInitialization;
    Event.ForceConeOfFire = arData.bForceConeOfFire;

    auto result = TiltedPhoques::ThisCall(RealLaunch, apThis, arData);

    TP_ASSERT(result, "No projectile handle returned.");

    TESObjectREFR* pObject = TESObjectREFR::GetByHandle(result->handle.iBits);
    Projectile* pProjectile = Cast<Projectile>(pObject);

    TP_ASSERT(pProjectile, "No projectile found.");
    // Nothing was launched, so there is nothing to send.
    if (!pProjectile)
        return result;

    Event.Power = pProjectile->fPower;
    // A copy the mod has no extension for (most creatures) can launch here too; its impact says so, and the server names it.
    ImpactAudit::NoteLaunched(pProjectile, pProjectile->baseForm, Event.ShooterID, Event.Origin, true);

    // Projectiles can launch before the World exists (main menu scene).
    if (entt::locator<World>::has_value())
        World::Get().GetRunner().Trigger(Event);

    return result;
}

static TiltedPhoques::Initializer s_projectileHooks(
    []()
    {
        POINTER_SKYRIMSE(TLaunch, s_launch, 44108, 42928);

        RealLaunch = s_launch.Get();

        TP_HOOK(&RealLaunch, HookLaunch);

        HookHeldSpellAim();
#ifdef SKYRIMVR
        HookImpacts();
#endif

        // A null projectile handle read from the stack here crashes the game; the stub re-reads it and returns false.
        // SE 33672 / VR 0x554980 reads it at +0x397 ([rsp+0x58], 0x158 frame); AE 34452 at +0x374 ([rsp+0x50], 0x138 frame).
        // The read is exactly the five bytes a jump needs, and nothing branches into them.
#ifdef SKYRIMVR
        VersionDbPtr<uint8_t> hookLoc(33672);
        constexpr uint32_t cHandleRead = 0x397;
        constexpr uint32_t cHandleSlot = 0x58;
        constexpr uint32_t cFrameSize = 0x158;
#else
        VersionDbPtr<uint8_t> hookLoc(34452);
        constexpr uint32_t cHandleRead = 0x374;
        constexpr uint32_t cHandleSlot = 0x50;
        constexpr uint32_t cFrameSize = 0x138;
#endif

        // mov rbx, [rsp+slot], which the stub replicates.
        uint8_t* pHandleRead = PatchCheck::At(hookLoc.Get(), cHandleRead);
        if (!PatchCheck::Is(pHandleRead, {0x48, 0x8B, 0x5C, 0x24, static_cast<uint8_t>(cHandleSlot)}))
        {
            spdlog::error("Projectile: {} is not the handle read ({}), leaving it alone; a null projectile handle crashes the game",
                          fmt::ptr(pHandleRead), PatchCheck::Bytes(pHandleRead, 5));
            return;
        }

        struct C : TiltedPhoques::CodeGenerator
        {
            C(uint8_t* apLoc, uint32_t aHandleRead, uint32_t aHandleSlot, uint32_t aFrameSize)
            {
                // replicate
                mov(rbx, ptr[rsp + aHandleSlot]);

                // nullptr check
                cmp(rbx, 0);
                jz("exit");
                // jump back
                jmp_S(apLoc + aHandleRead + 5);

                L("exit");
                // return false; scratch space from the registers
                mov(al, 0);
                add(rsp, aFrameSize);
                pop(r15);
                pop(r14);
                pop(r13);
                pop(r12);
                pop(rdi);
                pop(rsi);
                pop(rbx);
                pop(rbp);
                ret();
            }
        } gen(hookLoc.Get(), cHandleRead, cHandleSlot, cFrameSize);
        TiltedPhoques::Jump(hookLoc.Get() + cHandleRead, gen.getCode());
    });
