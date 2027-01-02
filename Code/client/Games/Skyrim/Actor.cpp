#include <Games/References.h>
#include <atomic>
#include <intrin.h>
#include <Games/Skyrim/EquipManager.h>
#include <AI/AIProcess.h>
#include <AI/DialogueItem.h>
#include <Misc/MiddleProcess.h>
#include <Misc/GameVM.h>
#include <DefaultObjectManager.h>
#include <Forms/TESNPC.h>
#include <Forms/TESFaction.h>
#include <Forms/TESQuest.h>
#include <Components/TESActorBaseData.h>
#include <ExtraData/ExtraFactionChanges.h>
#include <ExtraData/ExtraLeveledCreature.h>
#include <Games/Memory.h>
#include <Combat/CombatController.h>
#include <CrashHandler.h>
#include <Copies/CopyBlow.h>
#include <Copies/FrameStartKills.h>
#include <Copies/NpcHitDiag.h>
#include <Copies/RecentModelChanges.h>
#include <Copies/SceneLines.h>

#include <Events/HealthChangeEvent.h>
#include <Events/InventoryChangeEvent.h>
#include <Events/MountEvent.h>
#include <Events/DialogueEvent.h>
#include <Games/Misc/MenuTopicManager.h>
#include <Events/HitEvent.h>
#include <Audit/SpeechAudit.h>
#include <Services/ActorValueService.h>
#include <Games/Skyrim/VR/PoseKeepDiag.h>
#ifdef SKYRIMVR
#include <Games/Skyrim/VR/VRBodySync.h>
#endif
#include <Events/RemoveSpellEvent.h>
#include <Events/DroppedItemEvents.h>

#include <Games/TES.h>
#include <World.h>
#include <Services/CharacterService.h>
#include <Services/PapyrusService.h>

#include <Forms/ActorValueInfo.h>
#include <Forms/TESRace.h>

#include <Effects/ValueModifierEffect.h>
#include <Forms/MagicItem.h>

#include <Games/Skyrim/Misc/InventoryEntry.h>
#include <Games/Skyrim/ExtraData/ExtraCount.h>
#include <Games/Misc/ActorKnowledge.h>
#include <Copies/InventoryCompare.h>

#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraSoul.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/AlchemyItem.h>
#include <Forms/TESObjectCELL.h>

#include <Structs/Skyrim/AnimationGraphDescriptor_BHR_Master.h>

#include <Games/Overrides.h>
#include <Games/Skyrim/BSAnimationGraphManager.h>
#include <Havok/hkbStateMachine.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Havok/bhkCharacterController.h>
#include <Forms/TESLevItem.h>
#include <Forms/BGSOutfit.h>
#include <Forms/TESObjectARMO.h>

#include <ModCompat/BehaviorVar.h>
#include <Helpers/PerfScope.h>
#include <Services/PvpProjectiles.h>
#include <Services/PvpRules.h>
#include <Helpers/FiniteVector.h>
#include <Helpers/ModuleImage.h>

namespace
{
void QueueActorInventoryChange(Actor* apActor, InventoryChangeEvent aEvent, TESObjectREFR* apTransferReference = nullptr)
{
    auto ownershipToken = Utils::GetLocalOwnershipToken(apActor->formID);
    if (!ownershipToken && apTransferReference == PlayerCharacter::Get())
        ownershipToken = Utils::GetRemoteOwnershipToken(apActor->formID);

    if (!ownershipToken)
        return;

    aEvent.ServerId = ownershipToken->ServerId;
    aEvent.OwnershipEpoch = ownershipToken->OwnershipEpoch;
    World::Get().GetRunner().Trigger(std::move(aEvent));
}
}

#ifdef SAVE_STUFF

#include <Games/Skyrim/SaveLoad.h>
#include "Actor.h"

void Actor::Save_Reversed(const uint32_t aChangeFlags, Buffer::Writer& aWriter)
{
    BGSSaveFormBuffer buffer;

    Save(&buffer);

    AIProcess* pProcess = currentProcess;
    const int32_t handlerId = pProcess != nullptr ? pProcess->handlerId : -1;

    aWriter.WriteBytes((uint8_t*)&handlerId, 4); // TODO: is this needed ?
    aWriter.WriteBytes((uint8_t*)&flags1, 4);

    //     if (!handlerId
    //         && (uint8_t)AIProcess::GetBoolInSubStructure(pProcess))
    //     {
    //         Actor::SaveSkinFar(this);
    //     }

    TESObjectREFR::Save_Reversed(aChangeFlags, aWriter);

    if (pProcess)
        ; // Skyrim saves the process manager state, but we don't give a shit so skip !

    aWriter.WriteBytes((uint8_t*)&unk194, 4);
    aWriter.WriteBytes((uint8_t*)&headTrackingUpdateDelay, 4);
    aWriter.WriteBytes((uint8_t*)&unk9C, 4);
    // We skip 0x180 as it's not something we care about, some timer related data

    aWriter.WriteBytes((uint8_t*)&unk98, 4);
    // skip A8 - related to timers
    // skip AC - related to timers as well
    aWriter.WriteBytes((uint8_t*)&unkB0, 4);
    // skip E4 - never seen this used
    // skip E8 - same as E4
    aWriter.WriteBytes((uint8_t*)&unk84, 4);
    aWriter.WriteBytes((uint8_t*)&unkA4, 4);
    // skip baseForm->weight
    // skip 12C

    // Save actor state sub_6F0FB0
}

#endif

TP_THIS_FUNCTION(TRemoveSpell, bool, Actor, MagicItem*);
TP_THIS_FUNCTION(TCharacterConstructor, Actor*, Actor);
TP_THIS_FUNCTION(TCharacterConstructor2, Actor*, Actor, uint8_t aUnk);
TP_THIS_FUNCTION(TCharacterDestructor, Actor*, Actor);
TP_THIS_FUNCTION(TAddInventoryItem, void, Actor, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner);
TP_THIS_FUNCTION(TPickUpObject, void*, Actor, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2);
TP_THIS_FUNCTION(TDropObject, void*, Actor, void* apResult, TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation);
TP_THIS_FUNCTION(TSetPosition, char, Actor, NiPoint3& acPosition);
TP_THIS_FUNCTION(TActorProcess, char, Actor, float aValue);

using TGetLocation = TESForm*(TESForm*);
static TGetLocation* FUNC_GetActorLocation;

TCharacterConstructor* RealCharacterConstructor;
TCharacterConstructor2* RealCharacterConstructor2;
TCharacterDestructor* RealCharacterDestructor;

static TRemoveSpell* RealRemoveSpell = nullptr;
static TAddInventoryItem* RealAddInventoryItem = nullptr;
static TPickUpObject* RealPickUpObject = nullptr;
static TDropObject* RealDropObject = nullptr;
static TSetPosition* RealSetPosition = nullptr;
static TActorProcess* RealActorProcess = nullptr;

float Actor::GetSpeed() noexcept
{
    static BSFixedString speedSampledStr("SpeedSampled");
    float speed = 0.f;
    animationGraphHolder.GetVariableFloat(&speedSampledStr, &speed);

    return speed;
}

void Actor::SetSpeed(float aSpeed) noexcept
{
    static BSFixedString speedSampledStr("SpeedSampled");
    animationGraphHolder.SetVariableFloat(&speedSampledStr, aSpeed);
}

TESNPC* Actor::GetLeveledPick() const noexcept
{
    const auto* pExtra = static_cast<ExtraLeveledCreature*>(extraData.GetByType(ExtraDataType::LeveledCreature));
    TESActorBase* pTemplate = pExtra ? pExtra->templateBase : nullptr;
    if (!pTemplate || pTemplate->formType != FormType::Npc || pTemplate->IsTemporary())
        return nullptr;

    return static_cast<TESNPC*>(pTemplate);
}

uint16_t Actor::GetLevel() const noexcept
{
    TP_THIS_FUNCTION(TGetLevel, uint16_t, const Actor);
    POINTER_SKYRIMSE(TGetLevel, s_getLevel, 37334, 36344);
    return TiltedPhoques::ThisCall(s_getLevel, this);
}

namespace
{
// Character's vtable and the game's own SetPosition in it, read before any SKSE plugin can patch the slot.
// PLANCK 0.7 and later patch that slot and leave an actor out of its active ragdolls for seconds after each call.
// Copies are moved every frame, so through the patched slot they would never get a ragdoll in the physics world.
void* const* s_characterVtable = nullptr;
void* s_gameSetPosition = nullptr;

#ifdef SKYRIMVR
constexpr size_t kSetPositionSlot = 0xAB;
// TESForm::Save, which writes the form flags a load restores.
constexpr size_t kSaveSlot = 0xE;

using TCharacterSave = void(TESForm*, BGSSaveFormBuffer*);
TCharacterSave* s_realCharacterSave = nullptr;

/**
 * Get the line an NPC has now, as its process keeps it (the game reads it at 0x1406586d0).
 *
 * @param apActor The NPC.
 * @return The line, or null when it has none.
 */
DialogueItem* GetCurrentLine(const Actor* apActor) noexcept
{
    constexpr size_t cCurrentLine = 0x360;

    const uint8_t* const pHigh = apActor->GetHighProcessData();
    return pHigh ? *reinterpret_cast<DialogueItem* const*>(pHigh + cCurrentLine) : nullptr;
}

/**
 * Write a copy to the save with its waiting line marked as over.
 * A copy runs no AI, so a line its own scene starts can wait here for minutes.
 * Saved like that, the NPC says it after the load, or the game crashes when it does not find the line's record.
 * In the running game the line waits on as before.
 *
 * @param apCopy The copy.
 * @param apBuffer The save's buffer for it.
 */
void SaveCopyWithoutWaitingLine(Actor* apCopy, BGSSaveFormBuffer* apBuffer)
{
    DialogueItem* const pLine = GetCurrentLine(apCopy);
    if (!pLine || !pLine->currentResponse)
    {
        s_realCharacterSave(apCopy, apBuffer);
        return;
    }

    // Held, so that the line is still there to be put back.
    _InterlockedIncrement(&pLine->refCount);
    void* const pResponse = std::exchange(pLine->currentResponse, nullptr);
    s_realCharacterSave(apCopy, apBuffer);
    pLine->currentResponse = pResponse;
    _InterlockedDecrement(&pLine->refCount);
    spdlog::info("SaveGuard: {:X}, run by another game, had a line waiting; written to the save as over", apCopy->formID);
}

// A hidden reference goes into the save as enabled, so a save made while connected keeps that reference for a game without the connection.
// The flag is taken off for the write only: nothing loads or moves.
void HookCharacterSave(TESForm* apThis, BGSSaveFormBuffer* apBuffer)
{
    auto* pActor = Cast<Actor>(apThis);
    const ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
    const bool cHidden = pExtension && pExtension->IsHiddenHere() && apThis->IsDisabled();
    if (cHidden)
        apThis->flags &= ~TESForm::DISABLED;

    if (pExtension && pExtension->IsRemote())
        SaveCopyWithoutWaitingLine(pActor, apBuffer);
    else
        s_realCharacterSave(apThis, apBuffer);

    if (cHidden)
    {
        apThis->flags |= TESForm::DISABLED;
        spdlog::info("SaveGuard: reference {:X}, hidden here, written to the save as enabled", apThis->formID);
    }
}

TiltedPhoques::Initializer s_gameSetPositionCapture(
    []()
    {
        VersionDbPtr<void*> vtable(261397);
        if (auto* pVtable = reinterpret_cast<void* const*>(vtable.Get()))
        {
            s_characterVtable = pVtable;
            s_gameSetPosition = pVtable[kSetPositionSlot];

            // The slot and not the function: a plugin that detours the function then finds it as the game has it.
            auto* const pSlot = const_cast<void**>(&pVtable[kSaveSlot]);
            DWORD oldProtect = 0;
            if (*pSlot && VirtualProtect(pSlot, sizeof(void*), PAGE_READWRITE, &oldProtect))
            {
                s_realCharacterSave = reinterpret_cast<TCharacterSave*>(*pSlot);
                *pSlot = reinterpret_cast<void*>(&HookCharacterSave);
                VirtualProtect(pSlot, sizeof(void*), oldProtect, &oldProtect);
            }
        }
        if (!s_realCharacterSave)
            spdlog::error("SaveGuard: Character's vtable not found; another player's follower is shown on this game's own reference");
    });

// Once: whether a plugin replaced Character::SetPosition, and which one.
void LogSetPositionOwner() noexcept
{
    static bool s_logged = false;
    if (s_logged || !s_characterVtable)
        return;
    s_logged = true;

    void* pCurrent = s_characterVtable[kSetPositionSlot];
    if (pCurrent == s_gameSetPosition)
    {
        spdlog::info("ForcePosition: Character::SetPosition is the game's own; copies are moved with it");
        return;
    }
    spdlog::info("ForcePosition: Character::SetPosition is replaced by {}; copies are moved with the game's own instead", ModuleImage::NameOf(pCurrent));
}

// Moves a Character with the game's own SetPosition, which a plugin watching for teleports does not see.
// Returns false for any other kind of actor, which the caller then moves through the virtual.
bool MoveWithGameSetPosition(Actor* apActor, const NiPoint3& acPosition, const bool aUpdateController) noexcept
{
    if (!s_gameSetPosition || *reinterpret_cast<void* const* const*>(apActor) != s_characterVtable)
        return false;
    LogSetPositionOwner();
    TP_THIS_FUNCTION(TGameSetPosition, void, Actor, const NiPoint3&, bool);
    reinterpret_cast<TGameSetPosition*>(s_gameSetPosition)(apActor, acPosition, aUpdateController);
    return true;
}

#endif
} // namespace

void Actor::ForcePosition(const NiPoint3& acPosition) noexcept
{
    ScopedReferencesOverride recursionGuard;

    // GetExtension() returns null for an actor this client did not allocate; see HookActorProcess.
    const ActorExtension* pExtension = GetExtension();
    bool updateController = true;
    if (pExtension && pExtension->IsRemote() && currentProcess)
    {
        if (auto* pController = currentProcess->GetCharController())
        {
            // A newly created controller may be positioned before ActorProcess.
            // Both SetPositionImpl and the following velocity reset need a step.
            updateController = pController->UpdateStepTiming();
        }
    }

    // TEMPORARY (PoseKeepDiag): how often another player's copy has its 3D moved at once.
    if (pExtension && pExtension->IsRemotePlayer())
        PoseKeepDiag::NotePlaced(formID, !updateController);

    // With no usable step yet, update the reference and 3D now.
    // Interpolation catches the controller up once physics timing becomes available.
#ifdef SKYRIMVR
    // A copy is moved with the game's own SetPosition, which a plugin watching for teleports does not see.
    if (pExtension && pExtension->IsRemote() && MoveWithGameSetPosition(this, acPosition, updateController))
        return;
#endif
    SetPosition(acPosition, updateController);
}

void Actor::QueueUpdate() noexcept
{
    auto* pSetting = INISettingCollection::Get()->GetSetting("bUseFaceGenPreprocessedHeads:General");
    const auto originalValue = pSetting->data;
    pSetting->data = 0;

    TP_THIS_FUNCTION(TQueueUpdate, void, Actor, bool);
    POINTER_SKYRIMSE(TQueueUpdate, QueueUpdate, 40255, 39181);

    RecentModelChanges::Note(this, RecentModelChanges::Kind::Rebuilt);
    TiltedPhoques::ThisCall(QueueUpdate, this, true);

    pSetting->data = originalValue;
}

GamePtr<Actor> Actor::Create(TESNPC* apBaseForm) noexcept
{
    auto pActor = New();
    // Prevent saving
    pActor->SetSkipSaveFlag(true);
    pActor->GetExtension()->SetRemote(true);

    const auto pPlayer = static_cast<Actor*>(GetById(0x14));
    auto pCell = pPlayer->parentCell;
    const auto pWorldSpace = pPlayer->GetWorldSpace();

    pActor->SetLevelMod(4);
    pActor->MarkChanged(0x40000000);
    pActor->SetParentCell(pCell);
    pActor->SetObjectReference(apBaseForm);

    auto position = pPlayer->position;
    auto rotation = pPlayer->rotation;

    if (pCell && !(pCell->cellFlags & 1))
        pCell = nullptr;

    ModManager::Get()->Spawn(position, rotation, pCell, pWorldSpace, pActor);

    pActor->ForcePosition(position);

    pActor->GetMagicCaster(MagicSystem::CastingSource::LEFT_HAND);
    pActor->GetMagicCaster(MagicSystem::CastingSource::RIGHT_HAND);
    pActor->GetMagicCaster(MagicSystem::CastingSource::OTHER);

    pActor->flags &= 0xFFDFFFFF;

    return pActor;
}

GamePtr<Actor> Actor::Spawn(uint32_t aBaseFormId) noexcept
{
    TESNPC* pNpc = Cast<TESNPC>(TESForm::GetById(aBaseFormId));
    return Actor::Create(pNpc);
}

void Actor::SetLevelMod(uint32_t aLevel) noexcept
{
    TP_THIS_FUNCTION(TActorSetLevelMod, void, ExtraDataList, uint32_t);
    POINTER_SKYRIMSE(TActorSetLevelMod, realSetLevelMod, 11806, 11806);

    const auto pExtraDataList = &extraData;

    TiltedPhoques::ThisCall(realSetLevelMod, pExtraDataList, aLevel);
}

ActorExtension* Actor::GetExtension() noexcept
{
    if (AsExActor())
    {
        return static_cast<ActorExtension*>(AsExActor());
    }

    if (AsExPlayerCharacter())
    {
        return static_cast<ActorExtension*>(AsExPlayerCharacter());
    }

    return nullptr;
}

ExActor* Actor::AsExActor() noexcept
{
    if (formType == Type && this != PlayerCharacter::Get())
        return static_cast<ExActor*>(this);

    return nullptr;
}

ExPlayerCharacter* Actor::AsExPlayerCharacter() noexcept
{
    if (this == PlayerCharacter::Get())
        return static_cast<ExPlayerCharacter*>(this);

    return nullptr;
}

extern thread_local bool g_forceAnimation;

/**
 * Draw or sheathe this actor's weapon with its animation, even on a copy whose actions come from its owner.
 * A draw asked during a sheathe that was only asked for keeps the weapon drawn, with no animation.
 *
 * @param aDraw True to draw, false to sheathe.
 */
void Actor::SetWeaponDrawnEx(bool aDraw) noexcept
{
    spdlog::debug("Setting weapon drawn: {:X}:{}, current state: {}", formID, aDraw, actorState.IsWeaponDrawn());

    // A copy's own AI asks to sheathe, which its graph never plays: the sword stays in the hand and the graph stays drawn.
    // Reset to sheathed and drawn again from there, the game refuses the draw and the state stays at wantToDraw for good.
    if (aDraw && actorState.GetWeaponState() == ActorState::WeaponState::WantToSheathe)
    {
        actorState.CancelAskedSheathe();
        return;
    }

    if (actorState.IsWeaponDrawn() == aDraw)
    {
        actorState.SetWeaponDrawn(!aDraw);

        spdlog::debug("Setting weapon drawn after update: {:X}:{}, current state: {}", formID, aDraw, actorState.IsWeaponDrawn());
    }

    RecentModelChanges::Note(this, RecentModelChanges::Kind::WeaponDrawn);
    g_forceAnimation = true;
    SetWeaponDrawn(aDraw);
    g_forceAnimation = false;
}

static thread_local bool s_execInitPackage = false;

void Actor::SetPackage(TESPackage* apPackage) noexcept
{
    s_execInitPackage = true;
    PutCreatedPackage(apPackage);
    s_execInitPackage = false;
}

void Actor::SetPlayerRespawnMode(bool aSet) noexcept
{
    SetEssentialEx(aSet);
    // Makes the player go in an unrecoverable bleedout state
    SetNoBleedoutRecovery(aSet);

    if (formID != 0x14)
    {
        auto pPlayerFaction = Cast<TESFaction>(TESForm::GetById(0xDB1));
        SetFactionRank(pPlayerFaction, 1);
    }
}

void Actor::SetEssentialEx(bool aSet) noexcept
{
    SetEssential(aSet);
    TESNPC* pBase = Cast<TESNPC>(baseForm);
    if (pBase)
        pBase->actorData.SetEssential(aSet);
}

void Actor::SetNoBleedoutRecovery(bool aSet) noexcept
{
    TP_THIS_FUNCTION(TSetNoBleedoutRecovery, void, Actor, bool);
    POINTER_SKYRIMSE(TSetNoBleedoutRecovery, s_setNoBleedoutRecovery, 38533, 38533);
    TiltedPhoques::ThisCall(s_setNoBleedoutRecovery, this, aSet);
}

void Actor::DispelAllSpells(bool aNow) noexcept
{
    magicTarget.DispelAllSpells(aNow);
}

bool Actor::IsInCombat() const noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsInCombat);
    return s_pIsInCombat(this);
}

Actor* Actor::GetCombatTarget() const noexcept
{
    PAPYRUS_FUNCTION(Actor*, Actor, GetCombatTarget);
    return s_pGetCombatTarget(this);
}

// Re-aim an actor at whoever just hit it, without dropping it out of combat to do so.
// An actor already fighting has a combat controller, which is simply pointed at the new target.
// Only an actor with no combat at all is started, so nothing is ever stopped first.
// StopCombat() then StartCombat() is not safe on VR: the Papyrus start can fail and leave the actor out of combat.
void Actor::StartCombatEx(Actor* apTarget) noexcept
{
    if (GetCombatTarget() == apTarget)
        return;

    if (pCombatController)
    {
        SetCombatTargetEx(apTarget);
        return;
    }

    StartCombat(apTarget);
}

void Actor::SetCombatTargetEx(Actor* apTarget) noexcept
{
    if (pCombatController)
        pCombatController->SetTarget(apTarget);
}

void Actor::StartCombat(Actor* apTarget) noexcept
{
    PAPYRUS_FUNCTION(void, Actor, StartCombat, Actor*);
    s_pStartCombat(this, apTarget);
}

void Actor::StopCombat() noexcept
{
    PAPYRUS_FUNCTION(void, Actor, StopCombat);
    s_pStopCombat(this);
}

bool Actor::IsHostileToActor(Actor* apActor) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsHostileToActor, Actor*);
    return apActor && s_pIsHostileToActor(this, apActor);
}

bool Actor::RemoveSpell(MagicItem* apSpell) noexcept
{
    if (!apSpell)
    {
        spdlog::error(__FUNCTION__ ": apSpell is null");
        return false;
    }
    // spdlog::info(__FUNCTION__ ": removing: {} from actor: {}", apSpell->formID, formID);
    return TiltedPhoques::ThisCall(RealRemoveSpell, this, apSpell);
}

bool Actor::HasPerk(uint32_t aPerkFormId) const noexcept
{
    return GetPerkRank(aPerkFormId) != 0;
}

uint8_t Actor::GetPerkRank(uint32_t aPerkFormId) const noexcept
{
    BGSPerk* pPerk = Cast<BGSPerk>(TESForm::GetById(aPerkFormId));
    if (!pPerk)
        return 0;

    TP_THIS_FUNCTION(TGetPerkRank, uint8_t, const Actor, BGSPerk*);
    POINTER_SKYRIMSE(TGetPerkRank, getPerkRank, 37698, 36690);

    return TiltedPhoques::ThisCall(getPerkRank, this, pPerk);
}

bool TP_MAKE_THISCALL(HookRemoveSpell, Actor, MagicItem* apSpell)
{
    bool result = TiltedPhoques::ThisCall(RealRemoveSpell, apThis, apSpell);
    const ActorExtension* pExtension = apThis->GetExtension();
    if (pExtension && pExtension->IsLocalPlayer() && result)
    {
        //spdlog::info(__FUNCTION__ ": spell: {}, ID: {} from local player", apSpell->GetName() , apSpell->formID);
       RemoveSpellEvent removalEvent;

        removalEvent.TargetId = apThis->formID;
        removalEvent.SpellId = apSpell->formID;
        World::Get().GetRunner().Trigger(removalEvent);
    }

    return result;
}

Actor* TP_MAKE_THISCALL(HookCharacterConstructor, Actor)
{
    TP_EMPTY_HOOK_PLACEHOLDER;

    TiltedPhoques::ThisCall(RealCharacterConstructor, apThis);

    return apThis;
}

Actor* TP_MAKE_THISCALL(HookCharacterConstructor2, Actor, uint8_t aUnk)
{
    TP_EMPTY_HOOK_PLACEHOLDER;

    TiltedPhoques::ThisCall(RealCharacterConstructor2, apThis, aUnk);

    return apThis;
}

Actor* TP_MAKE_THISCALL(HookCharacterDestructor, Actor)
{
    TP_EMPTY_HOOK_PLACEHOLDER;

    auto pExtension = apThis->GetExtension();

    if (pExtension)
    {
        pExtension->~ActorExtension();
    }

    TiltedPhoques::ThisCall(RealCharacterDestructor, apThis);

    return apThis;
}

GamePtr<Actor> Actor::New() noexcept
{
    auto* const pActor = Memory::Allocate<Actor>();

    TiltedPhoques::ThisCall(RealCharacterConstructor, pActor);

    return {pActor};
}

void Actor::InterruptCast(bool abRefund) noexcept
{
    TP_THIS_FUNCTION(TInterruptCast, void, Actor, bool abRefund);

    POINTER_SKYRIMSE(TInterruptCast, s_interruptCast, 38757, 37808);

    TiltedPhoques::ThisCall(s_interruptCast, this, abRefund);
}

TESForm* Actor::GetEquippedWeapon(uint32_t aSlotId) const noexcept
{
    if (currentProcess && currentProcess->middleProcess)
    {
        auto pMiddleProcess = currentProcess->middleProcess;

        if (aSlotId == 0 && pMiddleProcess->leftEquippedObject)
            return pMiddleProcess->leftEquippedObject->pObject;

        else if (aSlotId == 1 && pMiddleProcess->rightEquippedObject)
            return pMiddleProcess->rightEquippedObject->pObject;
    }

    return nullptr;
}

TESForm* Actor::GetEquippedAmmo() const noexcept
{
    if (currentProcess && currentProcess->middleProcess && currentProcess->middleProcess->ammoEquippedObject)
    {
        // TODO: rtti cast to check if is ammo object? or actually, just call AIProcess::GetCurrentAmmo()
        return currentProcess->middleProcess->ammoEquippedObject->pObject;
    }

    return nullptr;
}

bool Actor::IsWearingBodyPiece() const noexcept
{
#ifdef SKYRIMVR
    // GetArmorInSlot has no VR address, so the answer comes from the container entries.
    // Wearing body armour means an armour flagged as a body piece with a worn extra on one of its stacks.
    // Cheap enough for the once-a-second naked-NPC check.
    const ExtraContainerChanges::Data* pChanges = GetContainerChanges();
    if (!pChanges || !pChanges->entries)
        return true; // nothing to look at, and re-equipping blindly is worse than leaving it

    for (ExtraContainerChanges::Entry* pEntry : *pChanges->entries)
    {
        if (!pEntry || !pEntry->form || !pEntry->dataList)
            continue;

        const TESObjectARMO* pArmor = Cast<TESObjectARMO>(pEntry->form);
        if (!pArmor || !pArmor->IsBodyPiece())
            continue;

        for (ExtraDataList* pList : *pEntry->dataList)
        {
            if (pList && (pList->Contains(ExtraDataType::Worn) || pList->Contains(ExtraDataType::WornLeft)))
                return true;
        }
    }

    return false;
#endif
    return GetContainerChanges()->GetArmor(32) != nullptr;
}

bool Actor::ShouldWearBodyPiece() const noexcept
{
    TESNPC* pBase = Cast<TESNPC>(baseForm);
    if (!pBase)
        return false;

    BGSOutfit* pDefaultOutfit = pBase->defaultOutfit;
    if (!pDefaultOutfit)
        return false;

    for (auto* pItem : pDefaultOutfit->outfitItems)
    {
        TESObjectARMO* pArmor = nullptr;

        if (pItem->formType == FormType::Armor)
            pArmor = Cast<TESObjectARMO>(pItem);
        else if (pItem->formType == FormType::LeveledItem)
        {
            TESLevItem* pLevItem = Cast<TESLevItem>(pItem);
            if (!pLevItem || !pLevItem->pLeveledListA || !pLevItem->pLeveledListA->pForm)
                continue;

            pArmor = Cast<TESObjectARMO>(pLevItem->pLeveledListA->pForm);
        }
        else
            continue;

        if (!pArmor)
            continue;

        if (pArmor->IsBodyPiece()) 
            return true;
    }

    return false;
}

// Get owner of a summon or raised corpse
Actor* Actor::GetCommandingActor() const noexcept
{
    if (currentProcess && currentProcess->middleProcess && currentProcess->middleProcess->commandingActor)
    {
        auto handle = currentProcess->middleProcess->commandingActor.handle;
        auto* pOwner = Cast<Actor>(TESObjectREFR::GetByHandle(handle.iBits));
        return pOwner;
    }

    return nullptr;
}

// Get owner of a summon or raised corpse
void Actor::SetCommandingActor(BSPointerHandle<TESObjectREFR> aCommandingActor) noexcept
{
    if (currentProcess && currentProcess->middleProcess)
    {
        currentProcess->middleProcess->commandingActor = aCommandingActor;
        flags2 |= ActorFlags::IS_COMMANDED_ACTOR;
    }
}

/**
 * Whether a spell is raising this body: dead, and already commanded by the one who raised it.
 * The game counts a raised body dead for its first moments.
 * A raise starts only in the game that runs the body (MagicTarget::IsRaiseOnCopy), so a copy is being raised only when this game ran it as the raise began.
 * A copy of another player's summon is commanded by this game's own mark (ActorExtension::CommandedAsSummonCopy), which says nothing of a raise.
 *
 * @return True while the body is dead and commanded by a spell.
 */
bool Actor::IsBeingRaised() const noexcept
{
    const ActorExtension* pExtension = const_cast<Actor*>(this)->GetExtension();
    const bool cCommandedBySpell = IsCommandedActor() && !(pExtension && pExtension->CommandedAsSummonCopy);
    return cCommandedBySpell && IsDead();
}

bool Actor::IsPlayerSummon() const noexcept
{
    const Actor* pCommandingActor = GetCommandingActor();
    return pCommandingActor && pCommandingActor->formID == 0x14;
}

TESForm* Actor::GetCurrentLocation()
{
    // we use the safe function which also
    // checks the form type
    return FUNC_GetActorLocation(this);
}

Factions Actor::GetFactions() const noexcept
{
    Factions result;

    auto& modSystem = World::Get().GetModSystem();

    auto* pNpc = Cast<TESNPC>(baseForm);
    if (pNpc)
    {
        auto& factions = pNpc->actorData.factions;

        for (auto i = 0u; i < factions.length; ++i)
        {
            Faction faction;

            modSystem.GetServerModId(factions[i].faction->formID, faction.Id);
            faction.Rank = factions[i].rank;

            result.NpcFactions.push_back(faction);
        }
    }

    auto* pChanges = Cast<ExtraFactionChanges>(extraData.GetByType(ExtraDataType::Faction));
    if (pChanges)
    {
        for (auto i = 0u; i < pChanges->entries.length; ++i)
        {
            Faction faction;

            modSystem.GetServerModId(pChanges->entries[i].faction->formID, faction.Id);
            faction.Rank = pChanges->entries[i].rank;

            result.ExtraFactions.push_back(faction);
        }
    }

    return result;
}

bool Actor::IsPlayerFollower() const noexcept
{
    if (!IsPlayerTeammate() || IsTemporary())
        return false;

    constexpr uint32_t cCurrentFollowerFaction = 0x5C84E;

    // A rank below zero is not a member: followers' own records list the faction at -1 until they are recruited.
    if (const auto* pChanges = Cast<ExtraFactionChanges>(extraData.GetByType(ExtraDataType::Faction)))
    {
        for (auto i = 0u; i < pChanges->entries.length; ++i)
        {
            const auto& cEntry = pChanges->entries[i];
            if (cEntry.faction && cEntry.faction->formID == cCurrentFollowerFaction)
                return cEntry.rank >= 0;
        }
    }

    if (const auto* pNpc = Cast<TESNPC>(baseForm))
    {
        const auto& cFactions = pNpc->actorData.factions;
        for (auto i = 0u; i < cFactions.length; ++i)
        {
            if (cFactions[i].faction && cFactions[i].faction->formID == cCurrentFollowerFaction)
                return cFactions[i].rank >= 0;
        }
    }

    return false;
}

ActorValues Actor::GetEssentialActorValues() const noexcept
{
    ActorValues actorValues;

    int essentialValues[] = {ActorValueInfo::kHealth, ActorValueInfo::kStamina, ActorValueInfo::kMagicka};
    for (auto i : essentialValues)
    {
        float value = actorValueOwner.GetValue(i);
        actorValues.ActorValuesList.insert({i, value});
        float maxValue = actorValueOwner.GetPermanentValue(i);
        actorValues.ActorMaxValuesList.insert({i, maxValue});
    }

    return actorValues;
}

float Actor::GetActorValue(uint32_t aId) const noexcept
{
    return actorValueOwner.GetValue(aId);
}

float Actor::GetActorPermanentValue(uint32_t aId) const noexcept
{
    return actorValueOwner.GetPermanentValue(aId);
}

void Actor::SetActorValue(uint32_t aId, float aValue) noexcept
{
    actorValueOwner.SetValue(aId, aValue);
}

void Actor::ForceActorValue(ActorValueOwner::ForceMode aMode, uint32_t aId, float aValue) noexcept
{
    float initialValue = aMode == ActorValueOwner::ForceMode::PERMANENT 
                         ? GetActorPermanentValue(aId)
                         : GetActorValue(aId);

    if (aValue == initialValue)
        return;

    actorValueOwner.ForceCurrent(aMode, aId, aValue - initialValue);
}

Inventory Actor::GetActorInventory() const noexcept
{
    Inventory inventory = GetInventory();

    inventory.CurrentMagicEquipment = GetMagicEquipment();

    return inventory;
}

MagicEquipment Actor::GetMagicEquipment() const noexcept
{
    MagicEquipment equipment;

    auto& modSystem = World::Get().GetModSystem();

    uint32_t mainId = magicItems[0] ? magicItems[0]->formID : 0;
    modSystem.GetServerModId(mainId, equipment.LeftHandSpell);

    uint32_t secondaryId = magicItems[1] ? magicItems[1]->formID : 0;
    modSystem.GetServerModId(secondaryId, equipment.RightHandSpell);

    uint32_t shoutId = equippedShout ? equippedShout->formID : 0;
    modSystem.GetServerModId(shoutId, equipment.Shout);

    return equipment;
}

Inventory Actor::GetEquipment() const noexcept
{
    Inventory inventory = GetInventory();
    inventory.RemoveByFilter([](const auto& entry) { return !entry.IsWorn(); });
    inventory.CurrentMagicEquipment = GetMagicEquipment();
    return inventory;
}

int32_t Actor::GetGoldAmount() const noexcept
{
    TP_THIS_FUNCTION(TGetGoldAmount, int32_t, const Actor);
    POINTER_SKYRIMSE(TGetGoldAmount, s_getGoldAmount, 37527, 36527);
    if (!s_getGoldAmount.Get())
        return 0;
    return TiltedPhoques::ThisCall(s_getGoldAmount, this);
}

/**
 * Give this actor the items of an inventory, worn ones worn, and its spells in hand; an NPC keeps its quest items as well.
 * The items are left alone when the actor already has exactly these.
 * An NPC's worn items are equipped as the game equips them, a weapon in hand that stays is left there, and the game equips nothing of its own meanwhile.
 * A player's copy gets its worn items marked worn, and its hands from InventoryService::ApplyHandEquipment.
 *
 * @param acInventory The items to have.
 */
void Actor::SetActorInventory(const Inventory& acInventory) noexcept
{
    PerfCounterScope perfScope(PerfCounter::kInventoryApply);
    spdlog::debug("Setting inventory for actor {:X}", formID);

    // The UnEquipAll() that used to be here is redundant,
    // as RemoveAllItems() unequips every item if needed.
    // Placing this UnEquipAll() here seems to trigger a Skyrim bug/race.

    Inventory currentInventory = GetActorInventory();

    // An NPC often carries here just what its owner's game has, a fixed outfit.
    // Setting it means taking every item off and putting it back, about 17 ms a copy: 26 copies arriving after a load took 436 ms in one frame.
    static uint32_t s_unchanged = 0;
    static uint32_t s_applied = 0;
    static std::chrono::steady_clock::time_point s_nextSaid{};
    const bool cUnchanged = HoldsSameItems(currentInventory, acInventory);
    ++(cUnchanged ? s_unchanged : s_applied);
    if (const auto cNow = std::chrono::steady_clock::now(); cNow >= s_nextSaid)
    {
        s_nextSaid = cNow + std::chrono::seconds(30);
        spdlog::info("InventoryApply: {} of {} copies' inventories already held their owner's items and were not set again", s_unchanged, s_unchanged + s_applied);
        s_unchanged = 0;
        s_applied = 0;
    }

    if (!cUnchanged)
    {
        RecentModelChanges::Note(this, RecentModelChanges::Kind::ItemsChanged);
        const ActorExtension* pSelfExtension = this->GetExtension();
        const bool cIsNpc = pSelfExtension && !pSelfExtension->IsPlayer();
        std::optional<ScopedNpcInventoryOverride> npcInventory;
        if (cIsNpc)
            npcInventory.emplace();
        if (cIsNpc && currentInventory.ContainsQuestItems())
            SetInventoryRetainingQuestItems(currentInventory, acInventory, cIsNpc);
        else
            SetInventory(acInventory, cIsNpc);
    }

    SetMagicEquipment(acInventory.CurrentMagicEquipment);
}

/**
 * Find the spell or shout an actor's owner has equipped on it.
 * One made at run time over there, or from a mod missing here, does not exist in this game and is logged.
 *
 * @param acId Its id as sent.
 * @param acActor The actor, for the log.
 * @param acpWhat What it is, for the log.
 * @return The spell or shout, or null when this game does not have it.
 */
static TESForm* FindSentMagic(const GameId& acId, const Actor& acActor, const char* acpWhat) noexcept
{
    TESForm* pMagic = TESForm::GetById(World::Get().GetModSystem().GetGameId(acId));
    if (!pMagic)
        spdlog::warn("Actor {:X}: its {} {:X}:{:X} is not in this game and is left out", acActor.formID, acpWhat, acId.ModId, acId.BaseId);
    return pMagic;
}

void Actor::SetMagicEquipment(const MagicEquipment& acEquipment) noexcept
{
    auto* pEquipManager = EquipManager::Get();

    if (acEquipment.LeftHandSpell)
        if (TESForm* pSpell = FindSentMagic(acEquipment.LeftHandSpell, *this, "left hand spell"))
            pEquipManager->EquipSpell(this, pSpell, 0);

    if (acEquipment.RightHandSpell)
        if (TESForm* pSpell = FindSentMagic(acEquipment.RightHandSpell, *this, "right hand spell"))
            pEquipManager->EquipSpell(this, pSpell, 1);

    if (acEquipment.Shout)
        if (TESForm* pShout = FindSentMagic(acEquipment.Shout, *this, "shout"))
            pEquipManager->EquipShout(this, pShout);
}

void Actor::SetActorValues(const ActorValues& acActorValues) noexcept
{
    for (auto& value : acActorValues.ActorMaxValuesList)
        ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, value.first, value.second);

    for (auto& value : acActorValues.ActorValuesList)
        ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, value.first, value.second);
}

void Actor::SetFactions(const Factions& acFactions) noexcept
{
    RemoveFromAllFactions();

    auto& modSystem = World::Get().GetModSystem();

    for (auto& entry : acFactions.NpcFactions)
    {
        auto pForm = GetById(modSystem.GetGameId(entry.Id));
        auto pFaction = Cast<TESFaction>(pForm);
        if (pFaction)
        {
            SetFactionRank(pFaction, entry.Rank);
        }
    }

    for (auto& entry : acFactions.ExtraFactions)
    {
        auto pForm = GetById(modSystem.GetGameId(entry.Id));
        auto pFaction = Cast<TESFaction>(pForm);
        if (pFaction)
        {
            SetFactionRank(pFaction, entry.Rank);
        }
    }
}

void Actor::SetFactionRank(const TESFaction* apFaction, int8_t aRank) noexcept
{
    TP_THIS_FUNCTION(TSetFactionRankInternal, void, Actor, const TESFaction*, int8_t);

    POINTER_SKYRIMSE(TSetFactionRankInternal, s_setFactionRankInternal, 37677, 37677);

    TiltedPhoques::ThisCall(s_setFactionRankInternal, this, apFaction, aRank);
}

void Actor::SetPlayerTeammate(bool aSet) noexcept
{
    TP_THIS_FUNCTION(TSetPlayerTeammate, void, Actor, bool aSet, bool abCanDoFavor);
    POINTER_SKYRIMSE(TSetPlayerTeammate, setPlayerTeammate, 37717, 37717);
    return TiltedPhoques::ThisCall(setPlayerTeammate, this, aSet, true);
}

void Actor::UnEquipAll() noexcept
{
    EquipManager::Get()->UnequipAll(this);

    // Taken from skyrim's code shouts can be two form types apparently
    if (equippedShout && ((int)equippedShout->formType - 41) <= 1)
    {
        EquipManager::Get()->UnEquipShout(this, equippedShout);
        equippedShout = nullptr;
    }
}

void Actor::RemoveFromAllFactions() noexcept
{
    PAPYRUS_FUNCTION(void, Actor, RemoveFromAllFactions);

    s_pRemoveFromAllFactions(this);
}

TP_THIS_FUNCTION(TInitiateMountPackage, bool, Actor, Actor* apMount);
static TInitiateMountPackage* RealInitiateMountPackage = nullptr;

bool Actor::InitiateMountPackage(Actor* apMount) noexcept
{
    if (!RealInitiateMountPackage)
        return false;
    return TiltedPhoques::ThisCall(RealInitiateMountPackage, this, apMount);
}

void Actor::GenerateMagicCasters() noexcept
{
    using CS = MagicSystem::CastingSource;

    for (int i = 0; i < 4; i++)
    {
        if (casters[i] == nullptr)
            casters[i] = Cast<ActorMagicCaster>(GetMagicCaster(static_cast<CS>(i)));
    }
}

/**
 * Check whether this actor is dead, or dies at the start of the next frame from a kill asked for here (IsAboutToDie).
 *
 * @return True for both, so code that runs after Kill in the same update finds it dead.
 */
bool Actor::IsDead() const noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsDead);

    return IsAboutToDie() || s_pIsDead(this);
}

/**
 * Tell whether this actor knows a spell, power, ability or disease, as the game's own HasSpell answers.
 *
 * @param apSpell The spell form; may be null.
 * @return True when the actor has it; false when not, for null, or when the game's function is missing.
 */
bool Actor::HasSpell(TESForm* apSpell) const noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, HasSpell, TESForm*);
    return apSpell && s_pHasSpell(this, apSpell);
}

/**
 * Give this actor a spell, power, ability or disease the way scripts do, with the game's own notice to the player.
 *
 * @param apSpell The spell form; may be null.
 * @return True when the game added it; false when not, for null, or when the game's function is missing.
 */
bool Actor::AddSpell(TESForm* apSpell) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, AddSpell, TESForm*, bool);
    constexpr bool cTellPlayer = true;
    return apSpell && s_pAddSpell(this, apSpell, cTellPlayer);
}

bool Actor::HasLoadedProcess() const noexcept
{
    return currentProcess && currentProcess->middleProcess;
}

const uint8_t* Actor::GetHighProcessData() const noexcept
{
    return currentProcess ? reinterpret_cast<const uint8_t*>(currentProcess->highProcess) : nullptr;
}

// TESRace: BGSKeywordForm at +0x70 (keywords +0x78, count +0x80).
static bool RaceHasKeyword(const TESRace* apRace, const uint32_t aKeywordId) noexcept
{
    constexpr uint8_t cRaceFormType = 14;
    constexpr uint8_t cKeywordFormType = 4;

    const TESForm* pRace = reinterpret_cast<const TESForm*>(apRace);
    if (!pRace || static_cast<uint8_t>(pRace->formType) != cRaceFormType)
        return false;

    const auto* ppKeywords = *reinterpret_cast<TESForm** const*>(reinterpret_cast<const uint8_t*>(pRace) + 0x78);
    const uint32_t count = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(pRace) + 0x80);
    if (!ppKeywords || count > 256)
        return false;

    for (uint32_t i = 0; i < count; ++i)
    {
        const TESForm* pKeyword = ppKeywords[i];
        if (pKeyword && static_cast<uint8_t>(pKeyword->formType) == cKeywordFormType && pKeyword->formID == aKeywordId)
            return true;
    }

    return false;
}

bool Actor::IsDragon() const noexcept
{
    const ActorExtension* pExtension = const_cast<Actor*>(this)->GetExtension();
    if (BehaviorVar::IsDragon(pExtension->GraphDescriptorHash))
        return true;

    // A modded dragon behavior is only recognized after the actor is sent to the server, which then gives it too small a range.
    // The race keyword ActorTypeDragon is known right away.
    constexpr uint32_t cActorTypeDragon = 0x35D59;
    return RaceHasKeyword(race, cActorTypeDragon);
}

bool Actor::IsSaveGuarded() noexcept
{
#ifdef SKYRIMVR
    return s_realCharacterSave != nullptr;
#else
    return false;
#endif
}

bool Actor::IsPersonRace(const TESRace* apRace) noexcept
{
    constexpr uint32_t cActorTypeNPC = 0x13794;
    return RaceHasKeyword(apRace, cActorTypeNPC);
}

/**
 * Tell whether a race is a vampire's: the game's vampire races carry the Vampire keyword.
 *
 * @param apRace The race; may be null.
 * @return True for a vampire race; false for any other or none.
 */
bool Actor::IsVampireRace(const TESRace* apRace) noexcept
{
    // Skyrim.esm's Vampire keyword.
    constexpr uint32_t cVampireKeyword = 0xA82BB;
    return RaceHasKeyword(apRace, cVampireKeyword);
}

#ifdef SKYRIMVR
// The copy Kill is killing on its owner's word, on this thread: the game's "may this attacker kill it?" then says yes.
// The game lets only its own player kill a protected NPC, and never an essential one; the owner's game decided already.
thread_local const Actor* t_killedOnOwnersWord = nullptr;

// Actor::CanBeKilledBy (SE 36247, VR 0x1405D9520), asked by KillImpl and by the damage functions.
TP_THIS_FUNCTION(TCanBeKilledBy, bool, Actor, Actor* apAttacker);
static TCanBeKilledBy* RealCanBeKilledBy = nullptr;

bool TP_MAKE_THISCALL(HookCanBeKilledBy, Actor, Actor* apAttacker)
{
    if (apThis && apThis == t_killedOnOwnersWord)
        return true;
    return TiltedPhoques::ThisCall(RealCanBeKilledBy, apThis, apAttacker);
}
#endif

/**
 * Check whether Kill is killing this copy now, on this thread, as its owner's game said it died.
 *
 * @return True inside that call; always false on flat, which does not mark it.
 */
bool Actor::IsDyingOnOwnersWord() const noexcept
{
#ifdef SKYRIMVR
    return t_killedOnOwnersWord == this;
#else
    return false;
#endif
}

/**
 * Have this actor die; never a player.
 * On VR it dies at the start of the next frame, on the main thread (FrameStartKills); IsDead already says so.
 *
 * @param apKiller Its killer, or null; a protected NPC this game owns dies only with this game's player as the killer.
 */
void Actor::Kill(Actor* apKiller) noexcept
{
    if (GetExtension()->IsPlayer())
        return;
#ifdef SKYRIMVR
    FrameStartKills::Queue(this, apKiller);
#else
    KillNow(apKiller, GetExtension()->IsRemote());
#endif
}

/**
 * Check whether a kill asked for here (Kill) is still to be carried out, at the start of the next frame.
 *
 * @return True until the game has killed it, or the kill is called off.
 */
bool Actor::IsAboutToDie() const noexcept
{
    const ActorExtension* pExtension = const_cast<Actor*>(this)->GetExtension();
    return pExtension && pExtension->KillQueued;
}

/**
 * Note how a kill went: the kills in a row this actor lived through, and a line in the log.
 *
 * @param apActor The actor killed.
 * @param aOnOwnersWord Whether it died as a copy.
 */
static void NoteKill(Actor* apActor, const bool aOnOwnersWord) noexcept
{
    ActorExtension* pExtension = apActor->GetExtension();
    const bool cDead = apActor->IsDead();
    pExtension->RefusedKills = cDead ? 0 : pExtension->RefusedKills + 1;
    const char* cpBody = apActor->GetNiNode() ? "" : ", with no 3D";
    if (aOnOwnersWord)
        spdlog::info("Death sync: remote actor {:X} set dead by its owner (now dead: {}){}", apActor->formID, cDead, cpBody);
    else
        spdlog::info("Death sync: actor {:X} of this game killed (now dead: {}){}", apActor->formID, cDead, cpBody);
}

/**
 * Kill this actor here and now; on VR only for the main thread (Kill).
 *
 * @param apKiller Its killer, or null.
 * @param aOnOwnersWord Whether it dies as a copy: even when protected or essential, since its owner's game decided.
 */
void Actor::KillNow(Actor* apKiller, const bool aOnOwnersWord) noexcept
{
    RecentModelChanges::Note(this, RecentModelChanges::Kind::Killed);

    // Remote actors only play animations sent by their owner (HookPerformAction).
    // The death animation and ragdoll have to go through here, or the body dies standing up.
    if (aOnOwnersWord)
        g_forceAnimation = true;

#ifdef SKYRIMVR
    // A copy dies on its owner's word even when protected or essential (see HookCanBeKilledBy).
    const Actor* pKilledBefore = t_killedOnOwnersWord;
    if (aOnOwnersWord)
        t_killedOnOwnersWord = this;

    // Call KillImpl (SE 36872) by address rather than through the virtual, whose VR slot is unverified.
    TP_THIS_FUNCTION(TKillImpl, void, Actor, Actor* apAttacker, float aDamage, bool aSendEvent, bool aRagdollInstant);
    POINTER_SKYRIMSE(TKillImpl, s_killImpl, 0, 36872);
    TiltedPhoques::ThisCall(s_killImpl, this, apKiller, 100.f, true, true);

    t_killedOnOwnersWord = pKilledBefore;
#else
    // TODO: these args are kind of bogus of course
    KillImpl(apKiller, 100.f, true, true);
#endif

    if (aOnOwnersWord)
        g_forceAnimation = false;
    // Only now, so that no other thread finds it neither about to die nor dead.
    GetExtension()->KillQueued = false;
    NoteKill(this, aOnOwnersWord);

    // Papyrus kill will not go through if it is queued by a kill move
    /*
    PAPYRUS_FUNCTION(void, Actor, Kill, void*);
    s_pKill(this, NULL);
    */
}

bool Actor::PlayIdle(TESIdleForm* apIdle) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, PlayIdle, TESIdleForm*);
    return s_pPlayIdle(this, apIdle);
}

/**
 * Bring a dead actor back to life where it lies, with its inventory and its 3D kept.
 * The game's own Resurrect is called with its 3D attached, on flat and VR alike.
 * No Reset follows: it unloads the actor, and a copy unloaded that way is removed, announced again and comes back dead, over and over.
 * A body a spell is raising (IsBeingRaised) is left to its spell: the game's Resurrect ends every spell on the body, and a raise that ends turns it to ash.
 * Such a body only gets the health a revival would give, if it has none: a copy's health follows its owner's only as that changes.
 * A copy resurrected here is then watched until its revival lasts (ActorValueService::WatchCopyRevival).
 */
void Actor::Respawn() noexcept
{
    if (IsBeingRaised())
    {
        if (GetActorValue(ActorValueInfo::kHealth) <= 0.f)
            ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, GetActorPermanentValue(ActorValueInfo::kHealth));
        spdlog::info("Revive: {:X} is raised by a spell; not resurrected, as that would end the spell and turn it to ash (health now {:.0f})", formID,
                     GetActorValue(ActorValueInfo::kHealth));
        return;
    }

    RecentModelChanges::Note(this, RecentModelChanges::Kind::Revived);
    // Resurrect(resetInventory, attach3D): Anniversary Edition 37321 on flat, SE 36331 for VR (VRAddressOverrides.h).
    TP_THIS_FUNCTION(TResurrect, void, Actor, bool aResetInventory, bool aAttach3D);
    POINTER_SKYRIMSE(TResurrect, s_resurrect, 37321, 36331);
    constexpr bool cResetInventory = false;
    constexpr bool cAttach3D = true;
    TiltedPhoques::ThisCall(s_resurrect, this, cResetInventory, cAttach3D);
    if (const ActorExtension* pExtension = GetExtension(); pExtension && pExtension->IsRemote())
        ActorValueService::WatchCopyRevival(formID);
}

bool Actor::IsVampireLord() const noexcept
{
    return race && race->formID == cVampireLordRaceId;
}

/**
 * Tell whether this actor is a werewolf now, in beast form.
 *
 * @return True while it wears the werewolf race.
 */
bool Actor::IsWerewolf() const noexcept
{
    return race && race->formID == cWerewolfRaceId;
}

extern thread_local bool g_forceAnimation;

void Actor::FixVampireLordModel() noexcept
{
    TESBoundObject* pLordArmor = Cast<TESBoundObject>(TESForm::GetById(0x2011a84));
    if (!pLordArmor)
        return;

    {
        ScopedInventoryOverride _;
        AddObjectToContainer(pLordArmor, nullptr, 1, nullptr);
    }

    EquipManager::Get()->Equip(this, pLordArmor, nullptr, 1, nullptr, false, true, false, false);

    g_forceAnimation = true;

    BSFixedString str("isLevitating");
    uint32_t isLevitating = GetAnimationVariableInt(&str);
    spdlog::critical("isLevitating {}", isLevitating);

    // By default, a loaded vampire lord is not levitating.
    if (isLevitating)
    {
        BSFixedString levitation("LevitationToggle");
        SendAnimationEvent(&levitation);
    }

    // TODO: weapon draw code does not seem to take care of this
    //BSFixedString weapEquip("WeapEquip");
    //SendAnimationEvent(&weapEquip);

    g_forceAnimation = false;
}

char TP_MAKE_THISCALL(HookSetPosition, Actor, NiPoint3& aPosition)
{
    const auto pExtension = apThis ? apThis->GetExtension() : nullptr;
    const auto bIsRemote = pExtension && pExtension->IsRemote();

    // A remote corpse moves with its own ragdoll (see HookActorProcess).
    if (bIsRemote && !apThis->actorState.IsDeadOrDying() && !ScopedReferencesOverride::IsOverriden())
        return 1;

    // Don't interfere with non actor references, or the player, or if we are calling our self
    if (apThis->formType != Actor::Type || apThis == PlayerCharacter::Get() || ScopedReferencesOverride::IsOverriden())
        return TiltedPhoques::ThisCall(RealSetPosition, apThis, aPosition);

    ScopedReferencesOverride recursionGuard;

    // It just works TM
#ifdef SKYRIMVR
    // The game's own move, as for copies: through the patched slot, PLANCK 0.7 and later would stop simulating the actor.
    // The game moves every loaded actor this way about once a frame.
    if (MoveWithGameSetPosition(apThis, aPosition, false))
        return 1;
#endif
    apThis->SetPosition(aPosition, false);

    return 1;
}

TP_THIS_FUNCTION(TSpawnActorInWorld, bool, Actor);
static TSpawnActorInWorld* RealSpawnActorInWorld = nullptr;

// TODO: this isn't SpawnActorInWorld, this is TESObjectREFR::UpdateReference3D()
bool TP_MAKE_THISCALL(HookSpawnActorInWorld, Actor)
{
    const auto* pNpc = Cast<TESNPC>(apThis->baseForm);

    // A copy this client deleted while the game still held handles on it stays in its cell, marked deleted.
    // The game would build its 3D again when the cell loads, leaving an untracked frozen copy of a player, so it gets no 3D.
    if (apThis->IsTemporary() && apThis->IsDeleted())
    {
        if (pNpc)
            spdlog::info("DeletedCopy: {:X} ({}) is marked deleted; its 3D is not built again", apThis->formID, pNpc->fullName.value);
        else
            spdlog::info("DeletedCopy: {:X} is marked deleted; its 3D is not built again", apThis->formID);
        return false;
    }

    if (pNpc)
    {
        spdlog::info("Spawn Actor: {:X}, and NPC {}", apThis->formID, pNpc->fullName.value);
    }

    return TiltedPhoques::ThisCall(RealSpawnActorInWorld, apThis);
}

TP_THIS_FUNCTION(TDamageActor, bool, Actor, float aDamage, Actor* apHitter, bool aKillMove);
static TDamageActor* RealDamageActor = nullptr;

// The spell whose effect is doing its damage right now, or 0.
// On another player's copy that is the hit sent to their game; on this player, from their copy, it is only seen.
static thread_local uint32_t s_damagingSpell = 0;

TP_THIS_FUNCTION(THitTarget, void, Actor, Actor* apTarget, void* apProjectile, bool aIsOffhand);
static THitTarget* RealHitTarget = nullptr;

/**
 * The game's whole hit: sound, blood, damage, crime and reaction. Two hits are let go before any of it:
 * - one another player's copy lands here on a friendly NPC (CopyBlow);
 * - in VR, a swing of this player's that lands on the other player's sword, which is a clash and not a hit on them.
 * PLANCK counts a copy's weapon as part of the copy, so a swing into it arrives here as a hit on the body.
 * The clash keeps its own sound, sparks and buzz, and a hit on the body goes through.
 *
 * @param apThis Who strikes.
 * @param apTarget Who is struck.
 * @param apProjectile The arrow or bolt that struck; null for a melee hit.
 * @param aIsOffhand Whether the left hand struck.
 */
void TP_MAKE_THISCALL(HookHitTarget, Actor, Actor* apTarget, void* apProjectile, bool aIsOffhand)
{
    if (CopyBlow::IsLeftOut(apThis, apTarget))
        return;

#ifdef SKYRIMVR
    if (apThis == PlayerCharacter::Get() && !apProjectile && apTarget)
    {
        const ActorExtension* pTarget = apTarget->GetExtension();
        if (pTarget && pTarget->IsRemotePlayer())
        {
            // PLANCK stores where the hit landed in the player (+0x6BC) right before it calls this.
            const auto* pLastHit = reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(apThis) + 0x6BC);
            const glm::vec3 cPoint{pLastHit[0], pLastHit[1], pLastHit[2]};
            if (VRBodySync::IsWeaponTouchAt(cPoint) || VRBodySync::IsBladeStoppedAt(apTarget->formID, cPoint))
            {
                spdlog::info("PvP: a swing into remote player {:X}'s weapon is a clash; the game's hit on him is cancelled", apTarget->formID);
                return;
            }
        }
    }
#endif
    TiltedPhoques::ThisCall(RealHitTarget, apThis, apTarget, apProjectile, aIsOffhand);
}

/**
 * Whether a hit lands on an NPC copy whose owner's game has said it died, and which lies dead here too.
 * A copy dead here alone, while its owner has it alive, still takes the hit: it goes to the owner, whose word then kills it.
 *
 * @param apActor The actor hit.
 * @param apExtension Its extension.
 * @return True for another game's NPC dead both here and at its owner.
 */
static bool IsDeadNpcCopy(Actor* apActor, const ActorExtension* apExtension) noexcept
{
    return apExtension->IsRemote() && !apExtension->IsPlayer() && apExtension->DeadAtOwner && apActor->IsDead();
}

/**
 * Log that this player's hit on a dead NPC copy was let go, once for each body in turn: a swing lands several times a second.
 * Hits arrive on job threads, so the last body logged is kept in an atomic.
 *
 * @param aFormId The body hit.
 */
static void LogHitOnDeadCopy(const uint32_t aFormId) noexcept
{
    static std::atomic<uint32_t> s_lastLogged{0};
    if (s_lastLogged.exchange(aFormId) != aFormId)
        spdlog::info("Death sync: a hit on NPC copy {:X}, which its owner already has dead, was let go; the body keeps no health", aFormId);
}

// TODO: this is flawed, since it does not account for invulnerable actors
bool TP_MAKE_THISCALL(HookDamageActor, Actor, float aDamage, Actor* apHitter, bool aKillMove)
{
    if (apHitter)
        World::Get().GetRunner().Trigger(HitEvent(apHitter->formID, apThis->formID));

    const auto* pExHittee = apThis->GetExtension();

    // Against a party, enemies last longer and hit harder, by how many of its players are near this one.
    // The longer life is dealt as less damage from this player, so no actor value changes and none of it reaches a save.
    // Each game scales only its own player's hits on NPCs and NPCs' hits on its own player; hits between players, and between NPCs, followers included, stay as they are.
    if (const uint32_t cPlayersNearby = World::Get().GetPartyService().GetPlayersNearby(); cPlayersNearby > 1 && apHitter)
    {
        const auto* pExScaledHitter = apHitter->GetExtension();
        if (pExScaledHitter->IsLocalPlayer() && !pExHittee->IsPlayer())
            aDamage /= GameplayFormulas::PartyEnemyHealth(cPlayersNearby);
        else if (pExHittee->IsLocalPlayer() && !pExScaledHitter->IsPlayer())
            aDamage *= GameplayFormulas::PartyEnemyDamage(cPlayersNearby);
    }

    // Every hit of this player on another player, by weapon or by spell, is as strong as an NPC's hit on a player, with half of what the difficulty adds.
    const ActorExtension* pExPlayerHitter = apHitter ? apHitter->GetExtension() : nullptr;
    const bool cOnOtherPlayer = pExHittee->IsRemotePlayer() && pExPlayerHitter && pExPlayerHitter->IsLocalPlayer();
    float realDamage = GameplayFormulas::CalculateRealDamage(apThis, aDamage, aKillMove, cOnOtherPlayer);

    float currentHealth = apThis->GetActorValue(ActorValueInfo::kHealth);
    bool wouldKill = (currentHealth - realDamage) <= 0.f;

    if (pExHittee->IsLocalPlayer())
    {
        // Another player's hit here, a replayed arrow included, counts only between players who may fight.
        {
            const ActorExtension* pHitterExtension = apHitter ? apHitter->GetExtension() : nullptr;
            if (pHitterExtension && pHitterExtension->IsRemotePlayer() && !PvpRules::IsAllowedWithCopy(apHitter))
                return false;
        }

        // Another player's copy hitting this player here.
        // Their arrows are replayed here, and the replayed arrow's hit decides (the defender's own copy).
        // Their melee and spells are their game's report; their weapon body touching this player here is not a hit, and their spell's effect here is only seen.
        // Summed per second, because a concentration spell hits each frame and a resting blade touches each second.
        if (const ActorExtension* pHitterExtension = apHitter ? apHitter->GetExtension() : nullptr; pHitterExtension && pHitterExtension->IsRemotePlayer())
        {
            const bool cRanged = !s_damagingSpell && PvpProjectiles::Recent(apHitter->formID, glm::distance(glm::vec3(apHitter->position), glm::vec3(apThis->position)));
            static float s_damage[2]{};
            static uint32_t s_hits[2]{};
            static std::chrono::steady_clock::time_point s_since[2]{std::chrono::steady_clock::now(), std::chrono::steady_clock::now()};
            const size_t cKind = cRanged ? 1 : 0;
            s_damage[cKind] += realDamage;
            ++s_hits[cKind];
            if (const auto cNow = std::chrono::steady_clock::now(); cNow - s_since[cKind] >= std::chrono::seconds(1))
            {
                spdlog::info("PvP: player copy {:X} hit this player here: {} hit(s), {:.0f} damage since the last such line {} ms ago; {}", apHitter->formID, s_hits[cKind],
                             s_damage[cKind], std::chrono::duration_cast<std::chrono::milliseconds>(cNow - s_since[cKind]).count(),
                             cRanged ? "taken, its projectile decides here" : "not taken, melee and spells are its own game's report");
                s_damage[cKind] = 0.f;
                s_hits[cKind] = 0;
                s_since[cKind] = cNow;
            }
            if (!cRanged)
                return false;

            // This game decides that the arrow hit, and its shooter's game says how hard: the copy has none of its owner's skill or perks.
            if (const float cReported = realDamage > 0.f ? PvpProjectiles::ArrowHitHere(apHitter->formID, realDamage) : 0.f; cReported > 0.f)
            {
                spdlog::info("PvP: an arrow from copy {:X} takes {:.0f}, its shooter's number; {:.0f} here", apHitter->formID, cReported, realDamage);
                aDamage *= cReported / realDamage;
                realDamage = cReported;
            }
        }

        // TEMPORARY (NpcHitDiag): whether NPCs' hits reach this player.
        if (const ActorExtension* pExNpcHitter = apHitter ? apHitter->GetExtension() : nullptr; pExNpcHitter && !pExNpcHitter->IsPlayer())
            NpcHitDiag::NoteHitOnPlayer(apHitter->formID, realDamage);

        World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, -realDamage));
        return TiltedPhoques::ThisCall(RealDamageActor, apThis, aDamage, apHitter, aKillMove);
    }
    else if (pExHittee->IsRemotePlayer())
    {
        // A VR player never plays an attack animation, so only this game knows that this sword hit that body.
        // With PvP on, the hit is sent as a health change, which the other side applies to its own player (floored at zero).
        // Only this player's own hits are sent: the other game already handles what its own NPCs do, so forwarding those doubles them.
        const ActorExtension* pPvpHitterExtension = apHitter ? apHitter->GetExtension() : nullptr;
        if (PvpRules::IsAllowedWithCopy(apThis) && realDamage > 0.f && pPvpHitterExtension && pPvpHitterExtension->IsLocalPlayer())
        {
#ifdef SKYRIMVR
            // The other player's sword is a body in this world (VRBodySync), and PLANCK counts a swing into any such body as a hit.
            // PLANCK stores where the hit landed in the player (+0x6BC, its VR offset) right before this runs.
            // A hit where his weapon body was just touched landed on the weapon, so it is not sent.
            // A spell's hit is no swing: that point is then an older swing's.
            const auto* pLastHit = reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(apHitter) + 0x6BC);
            if (!s_damagingSpell && VRBodySync::IsWeaponTouchAt(glm::vec3{pLastHit[0], pLastHit[1], pLastHit[2]}))
            {
                spdlog::info("PvP: a hit of {:.0f} on remote player {:X}'s weapon, not on {:X}; not sent", realDamage, apThis->formID, apThis->formID);
                return false;
            }
            // The blade stop: the blade that landed it is drawn resting on his, so on neither screen does it reach him.
            if (!s_damagingSpell && VRBodySync::IsBladeStoppedAt(apThis->formID, glm::vec3{pLastHit[0], pLastHit[1], pLastHit[2]}))
            {
                spdlog::info("PvP: a hit of {:.0f} on remote player {:X} by a blade resting on his; not sent", realDamage, apThis->formID);
                return false;
            }
#endif
            if (realDamage >= 1.f)
                spdlog::info("PvP: hit remote player {:X} for {:.0f}", apThis->formID, realDamage);

            // Summed per second, because a beam hits each frame.
            if (s_damagingSpell)
            {
                static float s_damage = 0.f;
                static uint32_t s_hits = 0;
                static std::chrono::steady_clock::time_point s_since = std::chrono::steady_clock::now();
                s_damage += realDamage;
                ++s_hits;
                if (const auto cNow = std::chrono::steady_clock::now(); cNow - s_since >= std::chrono::seconds(1))
                {
                    spdlog::info("PvP: spell {:X} hits on remote player {:X}: {} hit(s), {:.0f} damage in {} ms", s_damagingSpell, apThis->formID, s_hits, s_damage,
                                 std::chrono::duration_cast<std::chrono::milliseconds>(cNow - s_since).count());
                    s_damage = 0.f;
                    s_hits = 0;
                    s_since = cNow;
                }
            }

            World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, -realDamage, s_damagingSpell != 0));
        }

        // Never "killed", or the game would put the copy down here on its stale health while the real player is fine.
        // The owner's game decides, and a respawn replaces the copy.
        if (wouldKill)
            spdlog::info("Remote player {:X} copy would have been downed by a local hit; left standing", apThis->formID);
        return false;
    }

    if (apHitter)
    {
        const auto* pExHitter = apHitter->GetExtension();
        if (pExHitter->IsLocalPlayer())
        {
            // A body its owner already has dead takes no more of this player's hits.
            // Kept at 1 health below, a dead body would stand up again.
            if (IsDeadNpcCopy(apThis, pExHittee))
            {
                LogHitOnDeadCopy(apThis->formID);
                return false;
            }
            World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, -realDamage));
            // This player's killing blow on an NPC copy goes to its owner's game, whose death word then kills the copy.
            // Killed here while its owner's actor lived on, the copy lay dead where it fell while the real one fought on.
            if (wouldKill && pExHittee->IsRemote())
            {
                apThis->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 1.f);
                spdlog::info("Death sync: this player's blow on NPC copy {:X} sent to its owner; the copy is kept at 1 health until its owner says it died", apThis->formID);
                // A protected NPC dies only by its own game's player, so its owner's game only puts it down.
                // This game asks for it instead, and kills it once it owns it, with this player as the killer.
                // Hits arrive on job threads, and the claim reads the world, so it runs with the world's update.
                if (apThis->IsProtected() && !apThis->IsEssential())
                    World::Get().GetRunner().Queue([cFormId = apThis->formID] { World::Get().GetCharacterService().ClaimForKillingBlow(cFormId); });
                return false;
            }
            return TiltedPhoques::ThisCall(RealDamageActor, apThis, aDamage, apHitter, aKillMove);
        }
        if (pExHitter->IsRemotePlayer())
        {
            return wouldKill;
        }
    }

    if (pExHittee->IsLocal())
    {
        World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, -realDamage));
        return TiltedPhoques::ThisCall(RealDamageActor, apThis, aDamage, apHitter, aKillMove);
    }
    else
    {
        return wouldKill;
    }
}

TP_THIS_FUNCTION(TApplyActorEffect, void, ActiveEffect, Actor* apTarget, float aEffectValue, unsigned int unk1);
static TApplyActorEffect* RealApplyActorEffect = nullptr;

void TP_MAKE_THISCALL(HookApplyActorEffect, ActiveEffect, Actor* apTarget, float aEffectValue, unsigned int unk1)
{
    // A copy's effect is not applied while this player has no cell, as while a jail sentence moves them out.
    // Applying it checks the effect's conditions, and one that asks the player's region reads a cell that is not there.
    // A copy's values come from its owner, so nothing is lost.
    if (apTarget && apTarget->GetExtension() && apTarget->GetExtension()->IsRemote())
    {
        const PlayerCharacter* pPlayer = PlayerCharacter::Get();
        if (pPlayer && !pPlayer->parentCell)
        {
            static std::atomic<uint32_t> s_skipped{0};
            static std::atomic<int64_t> s_nextSaid{0};
            const uint32_t cSkipped = ++s_skipped;
            const int64_t cNow = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            if (int64_t next = s_nextSaid.load(); cNow >= next && s_nextSaid.compare_exchange_strong(next, cNow + 10))
                spdlog::info("ApplyEffect: an effect on copy {:X} not applied while this player has no cell ({} so far)", apTarget->formID, cSkipped);
            return;
        }
    }

    const auto* pValueModEffect = Cast<ValueModifierEffect>(apThis);

    if (pValueModEffect)
    {
        if (pValueModEffect->actorValueIndex == ActorValueInfo::kHealth && aEffectValue > 0.0f)
        {
            if (apTarget && apTarget->GetExtension())
            {
                const auto pExTarget = apTarget->GetExtension();
                if (pExTarget->IsLocal())
                {
                    World::Get().GetRunner().Trigger(HealthChangeEvent(apTarget->formID, aEffectValue));
                    return TiltedPhoques::ThisCall(RealApplyActorEffect, apThis, apTarget, aEffectValue, unk1);
                }
                return;
            }
        }
    }

    s_damagingSpell = MagicTarget::IsCast(apThis->pSpell) ? apThis->pSpell->formID : 0;
    TiltedPhoques::ThisCall(RealApplyActorEffect, apThis, apTarget, aEffectValue, unk1);
    s_damagingSpell = 0;
}

TP_THIS_FUNCTION(TRegenAttributes, void*, Actor, int aId, float regenValue);
static TRegenAttributes* RealRegenAttributes = nullptr;

void* TP_MAKE_THISCALL(HookRegenAttributes, Actor, int aId, float aRegenValue)
{
    if (aId != ActorValueInfo::kHealth)
    {
        return TiltedPhoques::ThisCall(RealRegenAttributes, apThis, aId, aRegenValue);
    }

    const auto* pExTarget = apThis->GetExtension();
    if (pExTarget->IsRemote())
    {
        return 0;
    }

    World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, aRegenValue));
    return TiltedPhoques::ThisCall(RealRegenAttributes, apThis, aId, aRegenValue);
}

void TP_MAKE_THISCALL(HookAddInventoryItem, Actor, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner)
{
    if (!ScopedInventoryOverride::IsOverriden())
    {
        Inventory::Entry item{};
        TESObjectREFR::GetServerItemId(*apItem, item.BaseId, item.BrewedPotion);
        item.Count = aCount;

        if (apExtraData)
            apThis->GetItemFromExtraData(item, apExtraData);

        QueueActorInventoryChange(apThis, InventoryChangeEvent(apThis->formID, std::move(item)), apOldOwner);
    }

    TiltedPhoques::ThisCall(RealAddInventoryItem, apThis, apItem, apExtraData, aCount, apOldOwner);
}

void* TP_MAKE_THISCALL(HookPickUpObject, Actor, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2)
{
    if (!ScopedInventoryOverride::IsOverriden())
    {
        Inventory::Entry item{};
        TESObjectREFR::GetServerItemId(*apObject->baseForm, item.BaseId, item.BrewedPotion);
        item.Count = aCount;

        if (apObject->GetExtraDataList())
            apThis->GetItemFromExtraData(item, apObject->GetExtraDataList());

        // This is here so that objects that are picked up on both clients, aka non temps, are synced through activation sync.
        // The inventory change event should always be sent to the server, otherwise the server inventory won't be updated.
        bool shouldUpdateClients = apObject->IsTemporary() && !ScopedActivateOverride::IsOverriden();

        QueueActorInventoryChange(apThis, InventoryChangeEvent(apThis->formID, std::move(item), false, shouldUpdateClients));
    }

    return TiltedPhoques::ThisCall(RealPickUpObject, apThis, apObject, aCount, aUnk1, aUnk2);
}

void Actor::PickUpObject(TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2) noexcept
{
    TiltedPhoques::ThisCall(RealPickUpObject, this, apObject, aCount, aUnk1, aUnk2);
}

void* TP_MAKE_THISCALL(HookDropObject, Actor, void* apResult, TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation)
{
    Inventory::Entry item{};
    TESObjectREFR::GetServerItemId(*apObject, item.BaseId, item.BrewedPotion);
    item.Count = -aCount;

    if (apExtraData)
        apThis->GetItemFromExtraData(item, apExtraData);

    // Our own placing of another player's item comes through here with the override held.
    // That is not a drop by this player, and announcing it would send every placed item straight back as a new drop.
    const bool cOwnDrop = !ScopedInventoryOverride::IsOverriden() && apThis == PlayerCharacter::Get();
    Inventory::Entry dropped = item;

    // Out of a dead body another player's game runs, next to this player: a hand took it, and that game's body loses it too.
    if (const auto cTaken = !ScopedInventoryOverride::IsOverriden() ? Utils::GetBodyTakeToken(apThis, apLocation) : std::nullopt)
    {
        spdlog::info("BodyTake: {:X} x{} dropped off {:X}, a body another game runs; its owner's body loses it too", apObject->formID, aCount, apThis->formID);
        InventoryChangeEvent event(apThis->formID, std::move(item), true);
        event.ServerId = cTaken->ServerId;
        event.OwnershipEpoch = cTaken->OwnershipEpoch;
        World::Get().GetRunner().Trigger(std::move(event));
    }
    else
        QueueActorInventoryChange(apThis, InventoryChangeEvent(apThis->formID, std::move(item), true));

    ScopedInventoryOverride _;

    void* pResult = TiltedPhoques::ThisCall(RealDropObject, apThis, apResult, apObject, apExtraData, aCount, apLocation, apRotation);

    // The reference exists now, and the other players need where it lies, not where the player stands.
    if (cOwnDrop && apResult)
    {
        const auto* pHandle = static_cast<const BSPointerHandle<TESObjectREFR>*>(apResult);
        if (TESObjectREFR* pDropped = TESObjectREFR::GetByHandle(pHandle->handle.iBits))
            World::Get().GetRunner().Trigger(ItemDroppedEvent{pDropped->formID, dropped});
    }

    return pResult;
}

void Actor::DropOrPickUpObject(const Inventory::Entry& arEntry, NiPoint3* apLocation, NiPoint3* apRotation) noexcept
{
    ExtraDataList* pExtraData = GetExtraDataFromItem(arEntry);

    const BrewedItem cBrew(arEntry.BrewedPotion);
    TESBoundObject* pObject = Cast<TESBoundObject>(GetGameItem(arEntry.BaseId, cBrew));
    if (!pObject)
    {
        spdlog::warn("Object to drop not found, {:X}:{:X}.", arEntry.BaseId.ModId, arEntry.BaseId.BaseId);
        return;
    }

    if (arEntry.Count < 0)
    {
        RecentModelChanges::Note(this, RecentModelChanges::Kind::ItemsChanged);
        DropObject(pObject, pExtraData, -arEntry.Count, apLocation, apRotation);
    }
    // TODO: pick up
}

void Actor::DropObject(TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation) noexcept
{
    spdlog::debug("Dropping object, form id: {:X}, count: {}, actor: {:X}", apObject->formID, aCount, formID);
    BSPointerHandle<TESObjectREFR> result{};
    TiltedPhoques::ThisCall(RealDropObject, this, &result, apObject, apExtraData, aCount, apLocation, apRotation);
}

TP_THIS_FUNCTION(TUpdateDetectionState, void, ActorKnowledge, void*);
static TUpdateDetectionState* RealUpdateDetectionState = nullptr;

void TP_MAKE_THISCALL(HookUpdateDetectionState, ActorKnowledge, void* apState)
{
    auto pOwner = TESObjectREFR::GetByHandle(apThis->hOwner);
    auto pTarget = TESObjectREFR::GetByHandle(apThis->hTarget);

    if (pOwner && pTarget)
    {
        auto pOwnerActor = Cast<Actor>(pOwner);
        auto pTargetActor = Cast<Actor>(pTarget);
        if (pOwnerActor && pTargetActor)
        {
            const ActorExtension* pOwnerExtension = pOwnerActor->GetExtension();
            const ActorExtension* pTargetExtension = pTargetActor->GetExtension();
            if (pOwnerExtension && pTargetExtension && pOwnerExtension->IsRemotePlayer() && pTargetExtension->IsLocalPlayer())
            {
                spdlog::debug("Cancelling detection from remote player to local player, owner: {:X}, target: {:X}", pOwner->formID, pTarget->formID);
                return;
            }
        }
    }

    return TiltedPhoques::ThisCall(RealUpdateDetectionState, apThis, apState);
}

// The game hands the line over in a smart pointer of its own, which this function releases.
// The last argument is a flag for the speech call.
TP_THIS_FUNCTION(TProcessResponse, uint64_t, AIProcess, DialogueItem** appLine, Actor* apTalkingActor, Actor* apTalkedToActor, bool aSpeechFlag);
static TProcessResponse* RealProcessResponse = nullptr;

/**
 * Mark a line that has lost its record as over, so the game tidies it up instead of reading the record.
 * A save made while an NPC has a line stores that line, and the load leaves the record empty when it does not find it.
 * The game then crashed at SkyrimVR.exe+0x66dedd at each load of that save.
 *
 * @param apLine The line the NPC is about to say.
 * @param apTalkingActor The NPC.
 */
static void EndLineWithoutRecord(DialogueItem* apLine, const Actor* apTalkingActor)
{
    if (!apLine || apLine->topicInfo || !apLine->currentResponse)
        return;

    apLine->currentResponse = nullptr;
    spdlog::warn("Dialogue: {:X} had a line without its record, ended it (topic {:X})", apTalkingActor ? apTalkingActor->formID : 0, apLine->topic ? apLine->topic->formID : 0);
}

/**
 * Say the next response of an NPC's line. Another player's body never talks here.
 *
 * @param appLine The line.
 * @param apTalkingActor The NPC.
 * @param apTalkedToActor The one it talks to, may be null.
 * @param aSpeechFlag Passed on to the game unread.
 * @return The game's own answer, or 0 for another player's body.
 */
uint64_t TP_MAKE_THISCALL(HookProcessResponse, AIProcess, DialogueItem** appLine, Actor* apTalkingActor, Actor* apTalkedToActor, bool aSpeechFlag)
{
    if (apTalkingActor)
    {
        const ActorExtension* pTalkingExtension = apTalkingActor->GetExtension();
        if (pTalkingExtension && pTalkingExtension->IsRemotePlayer())
        {
            // Released here, as the game's function would; its only caller still holds the line itself, so this is never the last reference.
            _InterlockedDecrement(&(*appLine)->refCount);
            return 0;
        }
    }

    EndLineWithoutRecord(*appLine, apTalkingActor);
    return TiltedPhoques::ThisCall(RealProcessResponse, apThis, appLine, apTalkingActor, apTalkedToActor, aSpeechFlag);
}

bool TP_MAKE_THISCALL(HookInitiateMountPackage, Actor, Actor* apMount)
{
    // Same as HookActorProcess: an actor with no extension is not one of ours.
    const ActorExtension* pExtension = apThis->GetExtension();
    if (apMount && pExtension && pExtension->IsLocal())
        World::Get().GetRunner().Trigger(MountEvent(apThis->formID, apMount->formID));

    return TiltedPhoques::ThisCall(RealInitiateMountPackage, apThis, apMount);
}

TP_THIS_FUNCTION(TUnequipObject, void, Actor, void* apUnk1, TESBoundObject* apObject, int32_t aUnk2, void* apUnk3);
static TUnequipObject* RealUnequipObject = nullptr;

void TP_MAKE_THISCALL(HookUnequipObject, Actor, void* apUnk1, TESBoundObject* apObject, int32_t aUnk2, void* apUnk3)
{
    TiltedPhoques::ThisCall(RealUnequipObject, apThis, apUnk1, apObject, aUnk2, apUnk3);
}

// Returns a float in xmm0, 0 when nothing was played. Callers check it for -1.0 (lip file failed to load).
TP_THIS_FUNCTION(TSpeakSoundFunction, float, Actor, const char* apName, uint32_t* a3, uint32_t a4, uint32_t a5, uint32_t a6, uint64_t a7, uint64_t a8, uint64_t a9, bool a10, uint64_t a11, bool a12, bool a13, bool a14);
static TSpeakSoundFunction* RealSpeakSoundFunction = nullptr;

float TP_MAKE_THISCALL(HookSpeakSoundFunction, Actor, const char* apName, uint32_t* a3, uint32_t a4, uint32_t a5, uint32_t a6, uint64_t a7, uint64_t a8, uint64_t a9, bool a10, uint64_t a11, bool a12, bool a13, bool a14)
{
    spdlog::debug("a3: {:X}, a4: {}, a5: {}, a6: {}, a7: {}, a8: {:X}, a9: {:X}, a10: {}, a11: {:X}, a12: {}, a13: {}, a14: {}", (uint64_t)a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);

    // The player having the conversation may not own this NPC.
    // Ambient speech still comes only from the actor's simulation owner.
    const ActorExtension* pSpeakerExtension = apThis->GetExtension();
    const bool cIsPlayerDialogue = MenuTopicManager::IsPlayerDialogueSpeaker(apThis);
    const bool cShouldSync = (pSpeakerExtension && pSpeakerExtension->IsLocal()) || cIsPlayerDialogue;

    // Lines from a scene let other clients that play the same scene skip them, unless their copy is stuck in an earlier
    // phase. Menu dialogue always plays.
    BGSScene* pScene = cIsPlayerDialogue ? nullptr : apThis->GetCurrentScene();
    uint32_t sceneId = 0;
    uint32_t scenePhase = 0;
    if (pScene && pScene->isPlaying)
    {
        sceneId = pScene->formID;
        scenePhase = pScene->currentPhaseIndex;
    }

    // The sync audit hears the lines this game starts and sends, and a copy's lines in a scene of its own; a copy's own bark is never sent, so it is not heard.
    // Lines replayed from another game start in StartLine.
    if (cShouldSync || (sceneId && pSpeakerExtension && pSpeakerExtension->IsRemote()))
        SpeechAudit::NoteLine(apThis->formID, apName, SpeechAudit::kPlayed);

    if (cShouldSync)
        World::Get().GetRunner().Trigger(DialogueEvent(apThis->formID, apName, sceneId, scenePhase));
    // A copy speaking in a scene shows the scene runs here too, so lines of it from the speakers' owners are left to it.
    else if (sceneId && pSpeakerExtension && pSpeakerExtension->IsRemote())
        SceneLines::NoteCopyLine(sceneId);

    return TiltedPhoques::ThisCall(RealSpeakSoundFunction, apThis, apName, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);
}

float Actor::SpeakSound(const char* pFile, uint32_t* apSoundHandle)
{
    uint32_t handle[3]{};
    handle[0] = -1;
    const float cAnswer = TiltedPhoques::ThisCall(RealSpeakSoundFunction, this, pFile, handle, 0, 0x32, 0, 0, 0, 0, 0, 0, 0, 1, 1);
    if (apSoundHandle)
        std::memcpy(apSoundHandle, handle, sizeof(handle));
    return cAnswer;
}

/**
 * Skips the AI of an actor another game drives, so its copy here only does what its owner sends.
 * On VR this is the actor's AI update (VRAddressOverrides.h, id 37356): packages, what it notices, the fights it starts.
 *
 * @param apThis The actor the game updates.
 * @param aDeltaTime The time step.
 * @return The game's own answer, or 0 when the AI was skipped (the VR function returns nothing, and its callers read nothing).
 */
char TP_MAKE_THISCALL(HookActorProcess, Actor, float aDeltaTime)
{
    // Remote actors are driven by their owner, so their AI doesn't run here. A remote corpse still updates, or its ragdoll never falls.
    // The character controller's timestep is kept valid while the AI is skipped (upstream #901).
    // A controller created during the skip would otherwise have a zero step and glide after a collision.
    // On VR the game's Actor::Update, which steps the controller, runs apart from the AI update and is not skipped.
    //
    // GetExtension() returns null for anything this client did not allocate as an ExActor, and this hook sees every actor.
    // An actor we do not extend is not remote, so it takes the normal path.
    //
    // Bleeding out is the game's recoverable downed state, so it is processed here like a dying body, or the NPC never gets up.
    // So is an NPC copy knocked to the floor: its get-up runs here, once its ragdoll has come to rest.
    const ActorExtension* pExtension = apThis->GetExtension();
    const bool cKnockedNpc = pExtension && !pExtension->IsRemotePlayer() && apThis->actorState.IsKnockedDown();

    const bool cDrivenElsewhere = pExtension && pExtension->IsRemote() && !apThis->actorState.IsDeadOrDying() && !apThis->actorState.IsBleedingOut() && !cKnockedNpc;
    if (cDrivenElsewhere)
    {
#ifndef SKYRIMVR
        if (apThis->currentProcess)
        {
            if (auto* pController = apThis->currentProcess->GetCharController())
                pController->UpdateStepTiming(aDeltaTime);
        }
#endif
        return 0;
    }

    return TiltedPhoques::ThisCall(RealActorProcess, apThis, aDeltaTime);
}

TP_THIS_FUNCTION(TAddDeathItems, void, Actor);
static TAddDeathItems* RealAddDeathItems = nullptr;

/**
 * Give a dying actor its base's death items, only in the game that runs it and never to a summon.
 * The game itself skips only raised corpses. A summon vanishes when it dies, so its items (a flame atronach's fire salts) would reach the server and the other players for a body nobody can loot.
 * Covered by live-summon-death-items.
 */
void TP_MAKE_THISCALL(HookAddDeathItems, Actor)
{
    // Same as HookActorProcess: the engine hands this every dying actor, including ones with no extension.
    const ActorExtension* pExtension = apThis->GetExtension();
    if (pExtension && pExtension->IsRemote())
        return;

    if (apThis->IsCommandedActor())
        return;

    TiltedPhoques::ThisCall(RealAddDeathItems, apThis);
}

TP_THIS_FUNCTION(TIsFleeing, bool, Actor);
static TIsFleeing* RealIsFleeing = nullptr;

bool TP_MAKE_THISCALL(HookIsFleeing, Actor)
{
    // TODO: Player or RemotePlayer? Can players be in fleeing mode in skyrim?
    // TODO: investigate why the flee flag is set at all on remote players sometimes.
    const ActorExtension* pFleeingExtension = apThis->GetExtension();
    if (pFleeingExtension && pFleeingExtension->IsPlayer())
        return false;
    
    return TiltedPhoques::ThisCall(RealIsFleeing, apThis);
}

// The crime alarm (Actor::StealAlarm, SE 36427) walks every actor that might have witnessed the offence.
// It reads each one's flags at Actor+0xE8, and can crash at +0x12D9 on a null actor in the game's own list.
// This happens while connected, with actors just handed to the other player or deleted here as temporaries.
//
// The alarm is allowed to fail rather than end the session. The hit lands either way; only that crime report is lost, and it is logged.
//
// MSVC will not allow __try in a function that needs C++ unwinding, so the call sits alone in here.
TP_THIS_FUNCTION(TStealAlarm, void, Actor, TESObjectREFR*, TESForm*, int32_t, int32_t, TESForm*, bool);
static TStealAlarm* RealStealAlarm = nullptr;

static bool CallStealAlarm(Actor* apThis, TESObjectREFR* apRef, TESForm* apObject, int32_t aNum, int32_t aTotal, TESForm* apOwner, bool aAllowWarning) noexcept
{
    __try
    {
        TiltedPhoques::ThisCall(RealStealAlarm, apThis, apRef, apObject, aNum, aTotal, apOwner, aAllowWarning);
        return true;
    }
    __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        return false;
    }
}

/**
 * The game's Actor::StealAlarm, kept from ending the session, and not run where it would fine this player for another game's actor.
 * The game bills its own player for a theft by its player or by an actor marked as its follower, so a copy with that mark costs this player a fine.
 * A copy's own game sees the same theft and bills its own player for it.
 * A theft by any other copy is reported as usual: the guards and shopkeepers this game runs react to it.
 *
 * @param apThis The offender.
 * @param apRef The object's reference.
 * @param apObject The object's base form.
 * @param aNum How many were taken.
 * @param aTotal Their value.
 * @param apOwner Who owns it.
 * @param aAllowWarning Whether a witness may warn first.
 */
void TP_MAKE_THISCALL(HookStealAlarm, Actor, TESObjectREFR* apRef, TESForm* apObject, int32_t aNum, int32_t aTotal, TESForm* apOwner, bool aAllowWarning)
{
    const ActorExtension* pOffender = apThis ? apThis->GetExtension() : nullptr;
    const bool cByCopy = pOffender && pOffender->IsRemote();
    const bool cByMarkedFollower = apThis && apThis->IsPlayerTeammate();
    const bool cWouldFineThisPlayer = cByCopy && cByMarkedFollower;
    // TEMPORARY: who is named for a theft and by which code, to find why one player was fined for what the other did.
    spdlog::info("TheftDiag: theft by {:X} ({}{}) of {} x {:X} (reference {:X}), value {}, owned by {:X}, reported from {}{}", apThis ? apThis->formID : 0,
                 cByCopy ? "another game's" : "this game's", cByMarkedFollower ? ", marked as this player's follower" : "", aNum, apObject ? apObject->formID : 0,
                 apRef ? apRef->formID : 0, aTotal, apOwner ? apOwner->formID : 0, ModuleImage::Where(_ReturnAddress()), cWouldFineThisPlayer ? "; not reported here" : "");
    if (cWouldFineThisPlayer)
        return;

    CrashGuard::Enter();
    const bool cSurvived = CallStealAlarm(apThis, apRef, apObject, aNum, aTotal, apOwner, aAllowWarning);
    CrashGuard::Leave();

    if (!cSurvived)
        spdlog::warn("Crime alarm walked a null actor and was skipped: offender {:X}, witness {:X}, object {:X}, count {} of {}. The blow still landed, the crime was not reported.",
                     apThis ? apThis->formID : 0, apRef ? apRef->formID : 0, apObject ? apObject->formID : 0, aNum, aTotal);
}

#ifdef SKYRIMVR
// Whether a second has passed since this said true last. The game's movement jobs run on several threads.
static bool SecondPassed(std::atomic<uint64_t>& aNext) noexcept
{
    const uint64_t cNow = GetTickCount64();
    uint64_t next = aNext.load(std::memory_order_relaxed);
    return cNow >= next && aNext.compare_exchange_strong(next, cNow + 1000);
}

// NiPoint3::GetPolarAngle (VR 0x140C97030) wraps its angle into range in a loop that a NaN never leaves, so an infinite vector would hang the game for good.
constexpr uintptr_t kGetPolarAngle = 0xC97030;
using TGetPolarAngle = float(const NiPoint3*);
static TGetPolarAngle* RealGetPolarAngle = nullptr;

static float HookGetPolarAngle(const NiPoint3* apThis)
{
    if (std::isfinite(apThis->x) && std::isfinite(apThis->y))
        return RealGetPolarAngle(apThis);

    static std::atomic<uint64_t> s_next{0};
    if (SecondPassed(s_next))
        spdlog::warn("NonFinite: the angle of ({}, {}) asked for at {:X}; 0 given, as the game would never answer", apThis->x, apThis->y,
                     reinterpret_cast<uintptr_t>(_ReturnAddress()));
    return 0.f;
}

// A movement planner's target. Kinds 2 and 3 are a place in the world.
struct MovementTarget
{
    int32_t Kind;
    NiPoint3 Position;
};

// The direction from an actor to its movement target (VR 0x141189710).
constexpr uintptr_t kMovementDirection = 0x1189710;
using TMovementDirection = void(const MovementTarget*, const NiPoint3*, const NiPoint3*, float, NiPoint3*);
static TMovementDirection* RealMovementDirection = nullptr;

static void HookMovementDirection(const MovementTarget* apTarget, const NiPoint3* apPosition, const NiPoint3* apAngles, float aHeight, NiPoint3* apDirection)
{
    const bool cPlace = apTarget->Kind == 2 || apTarget->Kind == 3;
    if (!cPlace || (IsFiniteVector(apTarget->Position) && IsFiniteVector(*apPosition)))
    {
        RealMovementDirection(apTarget, apPosition, apAngles, aHeight, apDirection);
        return;
    }

    // What the game answers for a target it cannot use: no turn.
    apDirection->x = 0.f;
    apDirection->y = 0.f;
    apDirection->z = apAngles->z;

    static std::atomic<uint64_t> s_next{0};
    if (SecondPassed(s_next))
        spdlog::warn("NonFinite: a movement target at ({}) for the actor at ({}), facing ({:.2f}, {:.2f}), not followed", apTarget->Position, *apPosition, apAngles->x, apAngles->z);
}

static void HookNonFiniteGuards() noexcept
{
    const auto cExe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));

    if (const auto cPolarAngle = cExe + kGetPolarAngle; *reinterpret_cast<const uint32_t*>(cPolarAngle) == 0x58EC8348)
    {
        RealGetPolarAngle = reinterpret_cast<TGetPolarAngle*>(cPolarAngle);
        TP_HOOK(&RealGetPolarAngle, HookGetPolarAngle);
    }
    else
        spdlog::error("Actor: GetPolarAngle is not the expected code; an infinite vector can hang the game there");

    if (const auto cDirection = cExe + kMovementDirection; *reinterpret_cast<const uint32_t*>(cDirection) == 0x245C8948)
    {
        RealMovementDirection = reinterpret_cast<TMovementDirection*>(cDirection);
        TP_HOOK(&RealMovementDirection, HookMovementDirection);
    }
    else
        spdlog::error("Actor: the movement direction function is not the expected code; an infinite target is not caught there");
}
#endif

static TiltedPhoques::Initializer s_actorHooks(
    []()
    {
        POINTER_SKYRIMSE(TActorProcess, s_actorProcess, 37356, 37356);
        POINTER_SKYRIMSE(TSetPosition, s_setPosition, 19790, 19790);
        POINTER_SKYRIMSE(TRemoveSpell, s_removeSpell, 38717, 37772);
        POINTER_SKYRIMSE(TCharacterConstructor, s_characterCtor, 40245, 40245);
        POINTER_SKYRIMSE(TCharacterConstructor2, s_characterCtor2, 40246, 40246);
        POINTER_SKYRIMSE(TCharacterDestructor, s_characterDtor, 37175, 37175);
        POINTER_SKYRIMSE(TGetLocation, s_GetActorLocation, 19812, 19385);
        POINTER_SKYRIMSE(TSpawnActorInWorld, s_SpawnActorInWorld, 19742, 19742);
        POINTER_SKYRIMSE(TDamageActor, s_damageActor, 37335, 36345);
        POINTER_SKYRIMSE(TApplyActorEffect, s_applyActorEffect, 35086, 35086);
        // SE 37513 is Actor::RestoreActorValue (VR 0x1406296b0), checked in the VR disassembly.
        // SE 36452 is TESObjectREFR::GetSubmergeLevel (this, float, TESObjectCELL*), not a regen function.
        POINTER_SKYRIMSE(TRegenAttributes, s_regenAttributes, 37448, 37513);
        POINTER_SKYRIMSE(TAddInventoryItem, s_addInventoryItem, 37525, 36525);
        POINTER_SKYRIMSE(TPickUpObject, s_pickUpObject, 37521, 37521);
        POINTER_SKYRIMSE(TDropObject, s_dropObject, 40454, 40454);
        POINTER_SKYRIMSE(TUpdateDetectionState, s_updateDetectionState, 42704, 42704);
        POINTER_SKYRIMSE(TProcessResponse, s_processResponse, 39643, 39643);
        POINTER_SKYRIMSE(TInitiateMountPackage, s_initiateMountPackage, 37905, 37905);
        POINTER_SKYRIMSE(TUnequipObject, s_unequipObject, 37975, 37975);
        POINTER_SKYRIMSE(TSpeakSoundFunction, s_speakSoundFunction, 37542, 37542);
        POINTER_SKYRIMSE(TAddDeathItems, addDeathItems, 37198, 36218);
        POINTER_SKYRIMSE(TIsFleeing, isFleeing, 37577, 37577);
#ifdef SKYRIMVR
        POINTER_SKYRIMSE(TStealAlarm, s_stealAlarm, 36427, 36427);
        RealStealAlarm = s_stealAlarm.Get();
        if (RealStealAlarm)
        {
            TP_HOOK(&RealStealAlarm, HookStealAlarm);
        }
        else
            spdlog::warn("Crime alarm guard off: SE 36427 did not resolve");
#endif

        RealActorProcess = s_actorProcess.Get();
        RealSetPosition = s_setPosition.Get();
        RealRemoveSpell = s_removeSpell.Get();
        FUNC_GetActorLocation = s_GetActorLocation.Get();
        RealCharacterConstructor = s_characterCtor.Get();
        RealCharacterConstructor2 = s_characterCtor2.Get();
        RealSpawnActorInWorld = s_SpawnActorInWorld.Get();
        RealDamageActor = s_damageActor.Get();
        // Character::HitTarget, the same function PLANCK calls for a melee hit (VR 0x631AF0).
        POINTER_SKYRIMSE(THitTarget, s_hitTarget, 38627, 37673);
        RealHitTarget = s_hitTarget.Get();
#ifdef SKYRIMVR
        POINTER_SKYRIMSE(TCanBeKilledBy, s_canBeKilledBy, 0, 36247);
        RealCanBeKilledBy = s_canBeKilledBy.Get();
#endif
        RealApplyActorEffect = s_applyActorEffect.Get();
        RealRegenAttributes = s_regenAttributes.Get();
        RealAddInventoryItem = s_addInventoryItem.Get();
        RealPickUpObject = s_pickUpObject.Get();
        RealDropObject = s_dropObject.Get();
        RealUpdateDetectionState = s_updateDetectionState.Get();
        RealProcessResponse = s_processResponse.Get();
        RealInitiateMountPackage = s_initiateMountPackage.Get();
        RealUnequipObject = s_unequipObject.Get();
        RealSpeakSoundFunction = s_speakSoundFunction.Get();
        RealAddDeathItems = addDeathItems.Get();
        RealIsFleeing = isFleeing.Get();

        TP_HOOK(&RealActorProcess, HookActorProcess);
        TP_HOOK(&RealSetPosition, HookSetPosition);
        TP_HOOK(&RealRemoveSpell, HookRemoveSpell);
        TP_HOOK(&RealCharacterConstructor, HookCharacterConstructor);
        TP_HOOK(&RealCharacterConstructor2, HookCharacterConstructor2);
        TP_HOOK(&RealSpawnActorInWorld, HookSpawnActorInWorld);
        TP_HOOK(&RealDamageActor, HookDamageActor);
        TP_HOOK(&RealHitTarget, HookHitTarget);
#ifdef SKYRIMVR
        TP_HOOK(&RealCanBeKilledBy, HookCanBeKilledBy);
        HookNonFiniteGuards();
#endif
        TP_HOOK(&RealApplyActorEffect, HookApplyActorEffect);
        TP_HOOK(&RealRegenAttributes, HookRegenAttributes);
        TP_HOOK(&RealAddInventoryItem, HookAddInventoryItem);
        TP_HOOK(&RealPickUpObject, HookPickUpObject);
        TP_HOOK(&RealDropObject, HookDropObject);
        TP_HOOK(&RealUpdateDetectionState, HookUpdateDetectionState);
        TP_HOOK(&RealProcessResponse, HookProcessResponse);
        TP_HOOK(&RealInitiateMountPackage, HookInitiateMountPackage);
        TP_HOOK(&RealUnequipObject, HookUnequipObject);
        TP_HOOK(&RealSpeakSoundFunction, HookSpeakSoundFunction);
        TP_HOOK(&RealAddDeathItems, HookAddDeathItems);
        TP_HOOK(&RealIsFleeing, HookIsFleeing);
    });
