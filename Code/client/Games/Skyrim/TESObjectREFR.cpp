#include <TiltedOnlinePCH.h>
#include <map>
#include <Games/ListUnlink.h>

#include <atomic>

#include <Games/References.h>
#include <Games/Overrides.h>
#include <LeveledListRepair.h>

#include <World.h>
#include <Services/PapyrusService.h>
#include <Services/TradeAskService.h>
#include <Events/ActivateEvent.h>
#include <Events/InventoryChangeEvent.h>
#include <Events/DroppedItemEvents.h>
#include <PlayerCharacter.h>
#include <Interface/Menus/ContainerMenuRefresh.h>
#include <Copies/RecentModelChanges.h>
#include <Events/ScriptAnimationEvent.h>
#include <Events/LockChangeEvent.h>
#include <Events/ReferenceEnableEvent.h>

#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraSoul.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <ExtraData/ExtraWorn.h>
#include <ExtraData/ExtraWornLeft.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/AlchemyItem.h>
#include <EquipManager.h>
#include <DefaultObjectManager.h>
#include <BSAnimationGraphManager.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Havok/hkbVariableValueSet.h>
#include <Havok/hkbStateMachine.h>
#include <Forms/TESObjectCELL.h>
#include <AI/AIProcess.h>
#include <Misc/InventoryEntry.h>
#include <Misc/MiddleProcess.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESActorBase.h>

#include <Structs/AnimationGraphDescriptorManager.h>
#include <Structs/AnimationVariables.h>

extern const AnimationGraphDescriptor* BehaviorVarPatch(BSAnimationGraphManager* pManager, Actor* pActor);

namespace
{
void QueueReferenceInventoryChange(TESObjectREFR* apReference, InventoryChangeEvent aEvent, TESObjectREFR* apTransferReference)
{
    if (const auto* pActor = Cast<Actor>(apReference))
    {
        auto ownershipToken = Utils::GetLocalOwnershipToken(pActor->formID);
        if (!ownershipToken && apTransferReference == PlayerCharacter::Get())
            ownershipToken = Utils::GetRemoteOwnershipToken(pActor->formID);

        if (!ownershipToken)
            return;

        aEvent.ServerId = ownershipToken->ServerId;
        aEvent.OwnershipEpoch = ownershipToken->OwnershipEpoch;
    }

    World::Get().GetRunner().Trigger(std::move(aEvent));
}

// The synced variable indices are only valid for the behavior project they came from.
// An actor can change project (a leveled actor rolled again as another creature), so they are taken again when it does.
void UpdateGraphDescriptorHash(Actor* apActor, BSAnimationGraphManager* apManager, int aForceIndex) noexcept
{
    auto* pExtension = apActor->GetExtension();
    const uint64_t cProjectKey = apManager->GetProjectKey(aForceIndex);
    if (pExtension->GraphDescriptorHash != 0 && pExtension->GraphDescriptorProjectKey == cProjectKey)
        return;

    const auto cPreviousHash = pExtension->GraphDescriptorHash;
    pExtension->GraphDescriptorHash = apManager->GetDescriptorKey(aForceIndex);
    pExtension->GraphDescriptorProjectKey = cProjectKey;

    if (cPreviousHash != 0)
        spdlog::info("Animation graph project of actor {:X} changed, graph descriptor {} -> {}", apActor->formID, cPreviousHash, pExtension->GraphDescriptorHash);
}
}

TP_THIS_FUNCTION(TActivate, bool, TESObjectREFR, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* apObjectToGet, int32_t aCount, char aDefaultProcessing);
TP_THIS_FUNCTION(TAddInventoryItem, void, TESObjectREFR, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner);
TP_THIS_FUNCTION(
    TRemoveInventoryItem, BSPointerHandle<TESObjectREFR>*, TESObjectREFR, BSPointerHandle<TESObjectREFR>* apResult, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc, const NiPoint3* apRotate);
TP_THIS_FUNCTION(TPlayAnimationAndWait, bool, void, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apAnimation, BSFixedString* apEventName);
TP_THIS_FUNCTION(TPlayAnimation, bool, void, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apEventName);
TP_THIS_FUNCTION(TRotate, void, TESObjectREFR, float aAngle);
TP_THIS_FUNCTION(TLockChange, void, TESObjectREFR);
TP_THIS_FUNCTION(TSetLeveledCreature, void, TESObjectREFR, TESActorBase* apOriginalBase, TESActorBase* apTemplateBase);

static TActivate* RealActivate = nullptr;
static TAddInventoryItem* RealAddInventoryItem = nullptr;
static TRemoveInventoryItem* RealRemoveInventoryItem = nullptr;
static TPlayAnimationAndWait* RealPlayAnimationAndWait = nullptr;
static TPlayAnimation* RealPlayAnimation = nullptr;
static TRotate* RealRotateX = nullptr;
static TRotate* RealRotateY = nullptr;
static TRotate* RealRotateZ = nullptr;
static TLockChange* RealLockChange = nullptr;
static TSetLeveledCreature* RealSetLeveledCreature = nullptr;

#ifdef SAVE_STUFF

#include <Games/Skyrim/SaveLoad.h>

void TESObjectREFR::Save_Reversed(const uint32_t aChangeFlags, Buffer::Writer& aWriter)
{
    TESForm::Save_Reversed(aChangeFlags, aWriter);

    if (aChangeFlags & CHANGE_REFR_BASEOBJECT)
    {
        // save baseForm->formID;
        // we don't because each player has it's own form id system
    }

    if (aChangeFlags & CHANGE_REFR_SCALE)
    {
        // So skyrim does some weird conversion shit here, we are going to do the same for now
        float fScale = scale;
        fScale /= 100.f;
        aWriter.WriteBytes((uint8_t*)&fScale, 4);
    }

    // So skyrim
    uint32_t extraFlags = 0xA6021C40;
    if (formType == Character)
        extraFlags = 0xA6061840;

    if (aChangeFlags & extraFlags)
    {
        // We have flags to save
    }

    if (aChangeFlags & (CHANGE_REFR_INVENTORY | CHANGE_REFR_LEVELED_INVENTORY))
    {
    }

    if (aChangeFlags & CHANGE_REFR_ANIMATION)
    {
        // do something with animations
        // get extradata 0x41
    }
}

#endif

TESObjectREFR* TESObjectREFR::GetByHandle(uint32_t aHandle) noexcept
{
    TESObjectREFR* pResult = nullptr;

    using TGetRefrByHandle = void(uint32_t & aHandle, TESObjectREFR * &apResult);

    POINTER_SKYRIMSE(TGetRefrByHandle, s_getRefrByHandle, 17201, 12204);

    s_getRefrByHandle.Get()(aHandle, pResult);

    if (pResult)
        pResult->handleRefObject.DecRefHandle();

    return pResult;
}

BSPointerHandle<TESObjectREFR> TESObjectREFR::GetHandle() const noexcept
{
    TP_THIS_FUNCTION(TGetHandle, BSPointerHandle<TESObjectREFR>, const TESObjectREFR, BSPointerHandle<TESObjectREFR>* apResult);
    POINTER_SKYRIMSE(TGetHandle, s_getHandle, 19846, 19846);

    BSPointerHandle<TESObjectREFR> result{};
    TiltedPhoques::ThisCall(s_getHandle, this, &result);

    return result;
}

uint32_t* TESObjectREFR::GetNullHandle() noexcept
{
    POINTER_SKYRIMSE(uint32_t, s_nullHandle, 400312, 400312);

    return s_nullHandle.Get();
}

void TESObjectREFR::SetRotation(float aX, float aY, float aZ) noexcept
{
    TiltedPhoques::ThisCall(RealRotateX, this, aX);
    TiltedPhoques::ThisCall(RealRotateY, this, aY);
    TiltedPhoques::ThisCall(RealRotateZ, this, aZ);
}

void TESObjectREFR::SetLeveledCreature(TESActorBase* apOriginalBase, TESActorBase* apTemplateA) noexcept
{
    TP_THIS_FUNCTION(TSetLeveledCreature, void, TESObjectREFR, TESActorBase*, TESActorBase*);
    // The VR address is in VRAddressOverrides under AE id 20231 (VR 0x1402b8f10, SE 0x1402a77a0, SE id 19826).
    // The null check stays: an unresolved id would otherwise be called as address zero.
    POINTER_SKYRIMSE(TSetLeveledCreature, s_SetLeveledCreature, 20231, 20231);
    if (!s_SetLeveledCreature.Get())
    {
        static bool s_said = false;
        if (!s_said)
        {
            s_said = true;
            spdlog::warn("SetLeveledCreature did not resolve; levelled creature reconciliation cannot run");
        }
        return;
    }
    TiltedPhoques::ThisCall(s_SetLeveledCreature, this, apOriginalBase, apTemplateA);
}

using TiltedPhoques::Serialization;

void TESObjectREFR::SaveAnimationVariables(AnimationVariables& aVariables) const noexcept
{
    BSAnimationGraphManager* pManager = nullptr;
    if (!animationGraphHolder.GetBSAnimationGraph(&pManager))
        return;
    {
        BSScopedLock<BSRecursiveLock> _{pManager->lock};

        {
            auto* pActor = Cast<Actor>(this);
            if (!pActor)
            {
                pManager->Release();
                return;
            }

            // The player always reads graph 0, so the check uses the index actually read, not the manager's own.
            const bool cIsPlayer = pActor->formID == 0x14;
            const uint32_t cGraphIndex = pManager->ResolveGraphIndex(cIsPlayer ? 0 : -1);

            if (cGraphIndex >= pManager->animationGraphs.size)
            {
                pManager->Release();
                return;
            }

            const BShkbAnimationGraph* pGraph = pManager->animationGraphs.Get(cGraphIndex);

            if (!pGraph)
            {
                pManager->Release();
                return;
            }

            if (!pGraph->behaviorGraph || !pGraph->behaviorGraph->stateMachine || !pGraph->behaviorGraph->stateMachine->name)
            {
                pManager->Release();
                return;
            }

            // Force third person graph to be used on player
            UpdateGraphDescriptorHash(pActor, pManager, pActor->formID == 0x14 ? 0 : -1);
            auto* pExtendedActor = pActor->GetExtension();

            auto pDescriptor = AnimationGraphDescriptorManager::Get().GetDescriptor(pExtendedActor->GraphDescriptorHash);

            // Modded behavior check if descriptor wasn't found
            if (!pDescriptor)
                pDescriptor = BehaviorVarPatch(pManager, pActor);

            if (!pDescriptor)
            {
                pManager->Release();
                return;
            }

            const auto* pVariableSet = pGraph->behaviorGraph->animationVariables;

            if (!pVariableSet)
            {
                pManager->Release();
                return;
            }

            aVariables.Booleans.assign(pDescriptor->BooleanLookUpTable.size(), false);
            aVariables.Floats.assign(pDescriptor->FloatLookupTable.size(), 0.f);
            aVariables.Integers.assign(pDescriptor->IntegerLookupTable.size(), 0);

            for (size_t i = 0; i < pDescriptor->BooleanLookUpTable.size(); ++i)
            {
                const auto idx = pDescriptor->BooleanLookUpTable[i];

                if (pVariableSet->size > idx && pVariableSet->data[idx] != 0)
                    aVariables.Booleans[i] = true;
            }

            for (size_t i = 0; i < pDescriptor->FloatLookupTable.size(); ++i)
            {
                const auto idx = pDescriptor->FloatLookupTable[i];

                if (pVariableSet->size > idx)
                    aVariables.Floats[i] = *reinterpret_cast<float*>(&pVariableSet->data[idx]);
            }

            for (size_t i = 0; i < pDescriptor->IntegerLookupTable.size(); ++i)
            {
                const auto idx = pDescriptor->IntegerLookupTable[i];

                if (pVariableSet->size > idx)
                    aVariables.Integers[i] = *reinterpret_cast<uint32_t*>(&pVariableSet->data[idx]);
            }
        }

        pManager->Release();
    }
}

void TESObjectREFR::LoadAnimationVariables(const AnimationVariables& aVariables) const noexcept
{
    BSAnimationGraphManager* pManager = nullptr;
    if (animationGraphHolder.GetBSAnimationGraph(&pManager))
    {
        BSScopedLock<BSRecursiveLock> _{pManager->lock};

        // The receiving half resolves the index the same way as the sending half.
        if (const uint32_t index = pManager->ResolveGraphIndex(); index < pManager->animationGraphs.size)
        {
            const auto* pGraph = pManager->animationGraphs.Get(index);

            if (!pGraph)
            {
                pManager->Release();
                return;
            }

            if (!pGraph->behaviorGraph || !pGraph->behaviorGraph->stateMachine || !pGraph->behaviorGraph->stateMachine->name)
            {
                pManager->Release();
                return;
            }

            auto* pActor = Cast<Actor>(this);
            if (!pActor)
            {
                pManager->Release();
                return;
            }

            UpdateGraphDescriptorHash(pActor, pManager, -1);
            auto* pExtendedActor = pActor->GetExtension();

            auto pDescriptor = AnimationGraphDescriptorManager::Get().GetDescriptor(pExtendedActor->GraphDescriptorHash);

            // Modded behavior check if descriptor wasn't found
            if (!pDescriptor)
                pDescriptor = BehaviorVarPatch(pManager, pActor);

            if (!pDescriptor)
            {
                pManager->Release();
                return;
            }

            const auto* pBehaviorGraph = pGraph->behaviorGraph;
            const auto* pVariableSet = pBehaviorGraph->animationVariables;

            if (!pVariableSet)
            {
                pManager->Release();
                return;
            }

            // A sender whose list is not as long as ours has another behaviour mod, or none: only the original graph's slots mean the same there.
            // An empty or short list (a damaged message, a sender without a descriptor) leaves the slots it does not have as they are.
            const auto cApplied = [](const size_t acSent, const size_t acOurs, const uint32_t acShared) { return acSent == acOurs ? acOurs : std::min({static_cast<size_t>(acShared), acOurs, acSent}); };
            const size_t cBooleans = cApplied(aVariables.Booleans.size(), pDescriptor->BooleanLookUpTable.size(), pDescriptor->SharedBooleans);
            const size_t cFloats = cApplied(aVariables.Floats.size(), pDescriptor->FloatLookupTable.size(), pDescriptor->SharedFloats);
            const size_t cIntegers = cApplied(aVariables.Integers.size(), pDescriptor->IntegerLookupTable.size(), pDescriptor->SharedIntegers);

            // Never write into a variable whose word is an index: a wrong descriptor would make a synced value an index Havok follows later.
            for (size_t i = 0; i < cBooleans; ++i)
            {
                const auto idx = pDescriptor->BooleanLookUpTable[i];

                if (pVariableSet->size > idx && pBehaviorGraph->IsWordVariable(idx))
                {
                    pVariableSet->data[idx] = aVariables.Booleans.size() > i ? aVariables.Booleans[i] : false;
                }
            }

            for (size_t i = 0; i < cFloats; ++i)
            {
                const auto idx = pDescriptor->FloatLookupTable[i];

                if (pVariableSet->size > idx && pBehaviorGraph->IsWordVariable(idx))
                    *reinterpret_cast<float*>(&pVariableSet->data[idx]) = aVariables.Floats.size() > i ? aVariables.Floats[i] : 0.f;
            }

            for (size_t i = 0; i < cIntegers; ++i)
            {
                const auto idx = pDescriptor->IntegerLookupTable[i];

                if (pVariableSet->size > idx && pBehaviorGraph->IsWordVariable(idx))
                    *reinterpret_cast<uint32_t*>(&pVariableSet->data[idx]) = aVariables.Integers.size() > i ? aVariables.Integers[i] : 0;
            }
        }

        pManager->Release();
    }
}

uint32_t TESObjectREFR::GetCellId() const noexcept
{
    if (!parentCell)
        return 0;

    const auto* pWorldSpace = parentCell->worldspace;

    return pWorldSpace != nullptr ? pWorldSpace->formID : parentCell->formID;
}

TESWorldSpace* TESObjectREFR::GetWorldSpace() const noexcept
{
    auto* pParentCell = GetParentCellEx();
    if (pParentCell && !(pParentCell->cellFlags & 1))
        return pParentCell->worldspace;

    return nullptr;
}

ExtraDataList* TESObjectREFR::GetExtraDataList() noexcept
{
    return &extraData;
}

// TEMPORARY: see RecentModelChanges.
static void NoteActorChange(const TESObjectREFR* apReference, const RecentModelChanges::Kind aKind) noexcept
{
    if (apReference->formType == FormType::Character)
        RecentModelChanges::Note(static_cast<const Actor*>(apReference), aKind);
}

/**
 * Mark an actor as switched off by our own code, or clear the mark as our code switches it on again.
 * A copy that is off without the mark was switched off by the game itself, such as by a script on its base (CharacterService).
 *
 * @param apReference The reference; anything but an actor is left as it is.
 * @param aOff True as our code switches it off, false as it switches it on.
 */
static void MarkOffByOurCode(const TESObjectREFR* apReference, const bool aOff) noexcept
{
    if (apReference->formType != FormType::Character)
        return;
    if (ActorExtension* pExtension = const_cast<Actor*>(static_cast<const Actor*>(apReference))->GetExtension())
        pExtension->OffByOurCode = aOff;
}

// Delete() should only be used on temporaries
void TESObjectREFR::Delete() const noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, Delete);

    NoteActorChange(this, RecentModelChanges::Kind::Deleted);
    s_pDelete(this);
}

// The game's own disable, not Papyrus's: that one queues a task in the script engine, and a save made before it runs keeps it.
// Loaded later, the task names a form id the game may have given to something else since, as it does a temporary copy's.
void TESObjectREFR::Disable() const noexcept
{
    NoteActorChange(this, RecentModelChanges::Kind::Disable);
    MarkOffByOurCode(this, true);
    const_cast<TESObjectREFR*>(this)->DisableImpl();
}

void TESObjectREFR::SetMotionType(const int32_t aMotionType) const noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, SetMotionType, int, bool);

    // Activation stays allowed: a held item still has to be takeable.
    s_pSetMotionType(this, aMotionType, true);
}

// Skyrim: MoveTo() can fail, causing the object to be deleted
void TESObjectREFR::MoveTo(TESObjectCELL* apCell, const NiPoint3& acPosition) const noexcept
{
    ScopedReferencesOverride recursionGuard;

    TP_THIS_FUNCTION(TInternalMoveTo, bool, const TESObjectREFR, uint32_t*&, TESObjectCELL*, TESWorldSpace*, const NiPoint3&, const NiPoint3&);

    POINTER_SKYRIMSE(TInternalMoveTo, s_internalMoveTo, 56626, 56227);

    // Without its 3D a move frees nothing, and copies waiting for theirs are moved every frame (RunSpawnUpdates).
    if (const_cast<TESObjectREFR*>(this)->GetNiNode())
        NoteActorChange(this, RecentModelChanges::Kind::Moved);
    TiltedPhoques::ThisCall(s_internalMoveTo, this, GetNullHandle(), apCell, apCell->worldspace, acPosition, rotation);
}

void TESObjectREFR::SetPositionInPlace(const NiPoint3& acPosition) noexcept
{
    // TESObjectREFR::SetPosition (SE 19363, AE 19790), the function Actor.cpp hooks for actors.
    TP_THIS_FUNCTION(TSetPosition, char, TESObjectREFR, NiPoint3&);
    POINTER_SKYRIMSE(TSetPosition, s_setPosition, 19790, 19790);
    NiPoint3 position = acPosition;
    TiltedPhoques::ThisCall(s_setPosition, this, position);
}

void TESObjectREFR::PayGold(int32_t aAmount) noexcept
{
    ScopedInventoryOverride _;
    PayGoldToContainer(nullptr, aAmount);
}

void TESObjectREFR::PayGoldToContainer(TESObjectREFR* pContainer, int32_t aAmount) noexcept
{
    TP_THIS_FUNCTION(TPayGoldToContainer, void, TESObjectREFR, TESObjectREFR*, int32_t);
    POINTER_SKYRIMSE(TPayGoldToContainer, s_payGoldToContainer, 37511, 37511);
    TiltedPhoques::ThisCall(s_payGoldToContainer, this, pContainer, aAmount);
}

Lock* TESObjectREFR::GetLock() const noexcept
{
    TP_THIS_FUNCTION(TGetLock, Lock*, const TESObjectREFR);
    POINTER_SKYRIMSE(TGetLock, realGetLock, 20223, 19818);

    return TiltedPhoques::ThisCall(realGetLock, this);
}

Lock* TESObjectREFR::CreateLock() noexcept
{
    TP_THIS_FUNCTION(TCreateLock, Lock*, TESObjectREFR);
    POINTER_SKYRIMSE(TCreateLock, realCreateLock, 20221, 20221);

    return TiltedPhoques::ThisCall(realCreateLock, this);
}

void TESObjectREFR::LockChange() noexcept
{
    TiltedPhoques::ThisCall(RealLockChange, this);
}

const float TESObjectREFR::GetHeight() noexcept
{
    auto boundMax = GetBoundMax();
    return boundMax.z - GetBoundMin().z;
}

TESObjectREFR::OpenState TESObjectREFR::GetOpenState() noexcept
{
    using ObjectReference = TESObjectREFR;

    // Missing, it answers kNone (PapyrusLookup), and the door is synced without its open state.
    PAPYRUS_FUNCTION(OpenState, ObjectReference, GetOpenState);

    return s_pGetOpenState(this);
}

void TESObjectREFR::SetOpen(bool aOpen) noexcept
{
    using ObjectReference = TESObjectREFR;

    // Papyrus SetOpen: the door opens or closes by itself, with no actor using it.
    PAPYRUS_FUNCTION(void, ObjectReference, SetOpen, bool);

    s_pSetOpen(this, aOpen);
}

bool TESObjectREFR::IsActivationBlocked() noexcept
{
    using ObjectReference = TESObjectREFR;

    // Papyrus IsActivationBlocked: a script (BlockActivation) takes the activations, and the game's own does not happen.
    // Missing, it answers false.
    PAPYRUS_FUNCTION(bool, ObjectReference, IsActivationBlocked);

    return s_pIsActivationBlocked(this);
}

ExtraContainerChanges::Data* TESObjectREFR::GetContainerChanges() const noexcept
{
    TP_THIS_FUNCTION(TGetContainterChanges, ExtraContainerChanges::Data*, const TESObjectREFR);

    POINTER_SKYRIMSE(TGetContainterChanges, s_getContainerChangs, 16040, 15802);

    return TiltedPhoques::ThisCall(s_getContainerChangs, this);
}

/** One stack of an item: one of its lists, or its loose copies. */
struct MatchingStack
{
    ExtraDataList* pList = nullptr; // null for the loose copies
    int32_t Available = 0;          // how many copies the stack holds
};

namespace
{
// The base container's count of an item, made positive as the game reads it.
int32_t BaseCount(const TESContainer* apBase, const TESForm* apItem) noexcept
{
    int32_t count = 0;
    if (apBase)
    {
        for (uint32_t i = 0; i < apBase->count; ++i)
        {
            const TESContainer::Entry* pBaseEntry = apBase->entries[i];
            if (pBaseEntry && pBaseEntry->form == apItem)
                count += static_cast<int32_t>(pBaseEntry->count);
        }
    }
    return std::abs(count);
}

// A list's count as the game reads it: its ExtraCount, or 1.
int32_t ListCount(const ExtraDataList* apList) noexcept
{
    const auto* pCount = Cast<ExtraCount>(apList->GetByType(ExtraDataType::Count));
    return pCount ? pCount->count : 1;
}

bool HoldsList(const ExtraContainerChanges::Entry* apEntry, const ExtraDataList* apList) noexcept
{
    if (!apEntry || !apEntry->dataList)
        return false;
    for (const ExtraDataList* pList : *apEntry->dataList)
        if (pList == apList)
            return true;
    return false;
}

// An actor's hands and ammunition point at extra data lists.
// A hand still naming a list, or extra data, that one of our removals freed is read there by the game and other plugins at the next equip.
constexpr const char* kHandNames[] = {"left hand", "right hand", "ammunition"};

// The slots of the hands in an actor's AI process; false for a reference without one.
bool GetHandSlots(TESObjectREFR* apRef, InventoryEntry** (&aSlots)[3]) noexcept
{
    Actor* pActor = Cast<Actor>(apRef);
    MiddleProcess* pMiddle = pActor && pActor->currentProcess ? pActor->currentProcess->middleProcess : nullptr;
    if (!pMiddle)
        return false;
    aSlots[0] = &pMiddle->leftEquippedObject;
    aSlots[1] = &pMiddle->rightEquippedObject;
    aSlots[2] = &pMiddle->ammoEquippedObject;
    return true;
}

// Hands this client emptied, by actor form id, as (item, left hand).
// Only a player copy's are taken, at its owner's next hand items (TakeEmptiedHands); an NPC's stay noted.
TiltedPhoques::Map<uint32_t, Vector<std::pair<TESForm*, bool>>> s_emptiedHands;

// The hand is emptied, as an unequip leaves it.
// A hand left holding its item with no extra data list is not safe: the game reads that list with no null check, for a hand holding a light and in an equip.
// The hand's entry is not freed, as that needs the game's own destructor; it is small.
void EmptyHand(TESObjectREFR* apRef, InventoryEntry** appSlot, const size_t aHand, const char* acpWhen) noexcept
{
    const InventoryEntry* pEntry = *appSlot;
    const Actor* pActor = Cast<Actor>(apRef);
    spdlog::info("HandWatch: {:X} (dead: {}) pointed its {} ({:X}) at extra data {}; the hand is emptied", apRef->formID, pActor && pActor->IsDead(), kHandNames[aHand],
                 pEntry->pObject ? pEntry->pObject->formID : 0, acpWhen);
    // The ammunition is no hand item.
    if (aHand < 2 && pEntry->pObject)
        s_emptiedHands[apRef->formID].push_back({pEntry->pObject, aHand == 0});
    *appSlot = nullptr;
}

// The lists an item's change entries hold, by address.
Vector<const ExtraDataList*> ItemLists(const ExtraContainerChanges::Data* apChanges, const TESForm* apItem) noexcept
{
    Vector<const ExtraDataList*> lists;
    if (!apChanges || !apChanges->entries)
        return lists;
    for (const ExtraContainerChanges::Entry* pEntry : *apChanges->entries)
        if (pEntry && pEntry->form == apItem && pEntry->dataList)
            for (const ExtraDataList* pList : *pEntry->dataList)
                if (pList)
                    lists.push_back(pList);
    return lists;
}

// The lists a hand names now, by address, from its own list nodes.
Vector<const ExtraDataList*> HandLists(const InventoryEntry* apHand) noexcept
{
    Vector<const ExtraDataList*> lists;
    if (!apHand || !apHand->pExtraLists)
        return lists;
    for (const ExtraDataList* pList : *apHand->pExtraLists)
    {
        // A hand holds a list or two; the bound keeps a broken list from running on.
        if (lists.size() >= 8)
            break;
        if (pList)
            lists.push_back(pList);
    }
    return lists;
}

// One of our removals is watched: a hand it left naming a list it took from the item is emptied after it.
// A hand names lists of its item, or lists the game made for the hand alone, which the removal never takes.
// The game sets anew a hand whose item list it removes (measured on the rig), so this only acts when it did not.
// A hand's list container is its own, never an item entry's (the rig never saw one shared), so its nodes are walked by address.
// The lists a hand names are never read, as they may be freed.
class HandWatch
{
public:
    // Before the removal of apItem: its lists and the hands, by address.
    HandWatch(TESObjectREFR* apRef, const TESForm* apItem) noexcept
        : m_pRef(apRef)
        , m_pItem(apItem)
        , m_itemLists(ItemLists(apRef->GetContainerChanges(), apItem))
    {
        InventoryEntry** slots[3];
        if (m_itemLists.empty() || !GetHandSlots(apRef, slots))
            return;
        for (size_t i = 0; i < std::size(slots); ++i)
        {
            m_hands[i].pEntry = *slots[i];
            m_hands[i].pLists = m_hands[i].pEntry ? m_hands[i].pEntry->pExtraLists : nullptr;
        }
    }

    // After the removal: a hand the game left as it was, still naming a list the removal took, is emptied.
    void EmptyRemovedHands() noexcept
    {
        const Vector<const ExtraDataList*> cTaken = TakenLists();
        InventoryEntry** slots[3];
        if (cTaken.empty() || !GetHandSlots(m_pRef, slots))
            return;
        for (size_t i = 0; i < std::size(slots); ++i)
        {
            const Hand& hand = m_hands[i];
            // The game set this hand anew, or it pointed at nothing.
            if (!hand.pLists || *slots[i] != hand.pEntry || hand.pEntry->pExtraLists != hand.pLists)
                continue;
            const Vector<const ExtraDataList*> cNamed = HandLists(hand.pEntry);
            const auto cTakenList = [&cTaken](const ExtraDataList* apList) { return std::find(cTaken.begin(), cTaken.end(), apList) != cTaken.end(); };
            if (std::any_of(cNamed.begin(), cNamed.end(), cTakenList))
                EmptyHand(m_pRef, slots[i], i, "the removal took, after a removal");
        }
    }

private:
    struct Hand
    {
        InventoryEntry* pEntry = nullptr;
        GameList<ExtraDataList>* pLists = nullptr;
    };

    // The item's lists from before the removal that none of its change entries holds now.
    Vector<const ExtraDataList*> TakenLists() const noexcept
    {
        const Vector<const ExtraDataList*> cNow = ItemLists(m_pRef->GetContainerChanges(), m_pItem);
        Vector<const ExtraDataList*> taken;
        for (const ExtraDataList* pList : m_itemLists)
            if (std::find(cNow.begin(), cNow.end(), pList) == cNow.end())
                taken.push_back(pList);
        return taken;
    }

    TESObjectREFR* m_pRef;
    const TESForm* m_pItem;
    Vector<const ExtraDataList*> m_itemLists;
    Hand m_hands[3];
};

/**
 * Count every copy an inventory holds, whatever its extra data.
 *
 * @param acInventory The inventory.
 * @return The sum of its entries' counts.
 */
int64_t TotalCount(const Inventory& acInventory) noexcept
{
    int64_t total = 0;
    for (const Inventory::Entry& cEntry : acInventory.Entries)
        total += cEntry.Count;
    return total;
}

/**
 * Count the copies of every stack in an inventory that merges with an entry: the entry's whole group.
 *
 * @param acInventory The inventory.
 * @param acEntry The entry whose group is counted.
 * @return The group's copies.
 */
int64_t GroupCount(const Inventory& acInventory, const Inventory::Entry& acEntry) noexcept
{
    int64_t total = 0;
    for (const Inventory::Entry& cEntry : acInventory.Entries)
    {
        if (cEntry.CanBeMerged(acEntry))
            total += cEntry.Count;
    }
    return total;
}

/**
 * Tell whether an earlier stack of an inventory merges with the stack at an index, so their group was already handled.
 *
 * @param acInventory The inventory.
 * @param aIndex The stack's index.
 * @return True when a stack before it is of the same group.
 */
bool IsGroupSeen(const Inventory& acInventory, const size_t aIndex) noexcept
{
    for (size_t i = 0; i < aIndex; ++i)
    {
        if (acInventory.Entries[i].CanBeMerged(acInventory.Entries[aIndex]))
            return true;
    }
    return false;
}

// Removals one call of RemoveMatchingItems may make beyond one per list of the item.
constexpr size_t kMatchingRemovalSpare = 4;

/**
 * Count an item's loose copies: those of the base container and the change entry that no extra data list holds.
 * A list the game dropped (no data) holds no copy.
 *
 * @param apBase The reference's base container; null for none.
 * @param apEntry The item's change entry; null for none.
 * @param apItem The item.
 * @return How many loose copies there are; 0 or less for none.
 */
int32_t LooseCount(const TESContainer* apBase, const ExtraContainerChanges::Entry* apEntry, const TESForm* apItem) noexcept
{
    int32_t loose = BaseCount(apBase, apItem) + (apEntry ? apEntry->count : 0);
    if (apEntry && apEntry->dataList)
    {
        for (const ExtraDataList* pList : *apEntry->dataList)
        {
            // A list the game used up and left behind counts zero or less: it holds nothing.
            if (pList && pList->data)
                loose -= std::max(ListCount(pList), 0);
        }
    }
    return loose;
}

/**
 * Take a list the game used up out of its item's lists, when a removal of all it held left it there, counting zero or less.
 * Left in place it would stand for an item again at the next emptying, and a pile of gold would go coin by coin.
 * Nothing is freed, so code walking the lists at that moment goes on safely (ListUnlink). A worn list is left to the game.
 *
 * @param apAfter The item's entry after the removal, or null.
 * @param apList The list the removal named, or null.
 */
void DropSpentList(const ExtraContainerChanges::Entry* apAfter, const ExtraDataList* apList) noexcept
{
    if (!apList || !HoldsList(apAfter, apList) || ListCount(apList) > 0 || apList->Contains(ExtraDataType::Worn) || apList->Contains(ExtraDataType::WornLeft))
        return;
    ListUnlink::Unlink(apAfter->dataList->entry, apList);
}

/**
 * Find one stack of an item that matches an entry's extra data: one of the item's lists, or its loose copies for an entry with no extra data.
 *
 * @param apRef The reference whose inventory is searched.
 * @param apItem The item.
 * @param acEntry The entry the stack must match; its count is not compared.
 * @return The stack, or nothing when none matches.
 */
std::optional<MatchingStack> FindMatchingStack(TESObjectREFR* apRef, TESBoundObject* apItem, const Inventory::Entry& acEntry) noexcept
{
    const ExtraContainerChanges::Entry* pEntry = ExtraContainerChanges::FindEntry(apRef->GetContainerChanges(), apItem);
    if (pEntry && pEntry->dataList)
    {
        for (ExtraDataList* pList : *pEntry->dataList)
        {
            // A list the game used up and left behind counts zero or less: it holds nothing to match.
            if (!pList || !pList->data || ListCount(pList) <= 0)
                continue;
            Inventory::Entry listed{};
            TESObjectREFR::GetItemFromExtraData(listed, pList);
            if (listed.IsExtraDataEquals(acEntry))
                return MatchingStack{pList, ListCount(pList)};
        }
    }

    const int32_t cLoose = LooseCount(apRef->GetContainer(), pEntry, apItem);
    if (acEntry.ContainsExtraData() || cLoose <= 0)
        return std::nullopt;
    return MatchingStack{nullptr, cLoose};
}

/**
 * Find the weapons an actor already holds just as an inventory about to be set has them: the same item in the same hand, with the same extra data.
 * They are to stay in hand: while other game jobs run, the game queues what taking a weapon off leaves to do.
 * That queued job empties the hand if it finds the same weapon there, so a weapon taken off and put back in one go can be lost.
 *
 * @param apRef The actor; any other reference holds none.
 * @param acWanted The inventory about to be set, which must outlive the result.
 * @return The weapons; none when the hands are empty or hold something else.
 */
Vector<TESObjectREFR::KeptWeapon> FindWeaponsToKeep(TESObjectREFR* apRef, const Inventory& acWanted) noexcept
{
    Vector<TESObjectREFR::KeptWeapon> kept;
    const Actor* pActor = Cast<Actor>(apRef);
    if (!pActor)
        return kept;
    for (const Inventory::Entry& entry : acWanted.Entries)
    {
        if (!entry.IsWorn() || entry.Count != 1)
            continue;
        auto* pItem = Cast<TESBoundObject>(TESObjectREFR::GetGameItem(entry.BaseId, BrewedItem(entry.BrewedPotion)));
        const uint32_t cHand = entry.ExtraWorn ? 1 : 0;
        if (!pItem || pItem->formType != FormType::Weapon || pActor->GetEquippedWeapon(cHand) != pItem)
            continue;
        const std::optional<MatchingStack> cHeld = FindMatchingStack(apRef, pItem, entry);
        if (cHeld && cHeld->pList)
            kept.push_back(TESObjectREFR::KeptWeapon{&entry, pItem, cHeld->pList});
    }
    return kept;
}

/**
 * Tell whether an actor still wears the weapon it was to keep for an entry, once its other items are gone.
 *
 * @param apRef The actor.
 * @param acKept The weapons it was to keep.
 * @param acEntry The entry, one of the inventory the weapons were looked for in.
 * @return True when it does, so the entry must not be added.
 */
bool KeepsWeaponFor(const TESObjectREFR* apRef, const Vector<TESObjectREFR::KeptWeapon>& acKept, const Inventory::Entry& acEntry) noexcept
{
    const auto cKept = std::find_if(acKept.begin(), acKept.end(), [&acEntry](const TESObjectREFR::KeptWeapon& acWeapon) { return acWeapon.pWanted == &acEntry; });
    if (cKept == acKept.end() || !HoldsList(ExtraContainerChanges::FindEntry(apRef->GetContainerChanges(), cKept->pItem), cKept->pList))
        return false;
    return cKept->pList->Contains(ExtraDataType::Worn) || cKept->pList->Contains(ExtraDataType::WornLeft);
}

} // namespace

Vector<std::pair<TESForm*, bool>> TESObjectREFR::TakeEmptiedHands(uint32_t aFormId) noexcept
{
    Vector<std::pair<TESForm*, bool>> emptied;
    if (const auto it = s_emptiedHands.find(aFormId); it != s_emptiedHands.end())
    {
        emptied = std::move(it->second);
        s_emptiedHands.erase(it);
    }
    return emptied;
}

// The game removes an item's extra data lists one at a time, and a removal does nothing once the item's count is used up.
// So each item gets at least the count its lists hold, and a list counting 0 or less, which holds no item as the game counts it, is set to 1.
void TESObjectREFR::MatchCountsToExtraData() noexcept
{
    ExtraContainerChanges::Data* pChanges = GetContainerChanges();
    if (!pChanges || !pChanges->entries)
        return;

    const TESContainer* pBaseContainer = GetContainer();
    for (ExtraContainerChanges::Entry* pEntry : *pChanges->entries)
    {
        if (!pEntry || !pEntry->form || !pEntry->dataList)
            continue;

        int32_t inLists = 0;
        for (ExtraDataList* pList : *pEntry->dataList)
        {
            // A list without extra data is dropped by the game, not removed.
            if (!pList || !pList->data)
                continue;

            if (auto* pCount = Cast<ExtraCount>(pList->GetByType(ExtraDataType::Count)); pCount && pCount->count <= 0)
            {
                spdlog::warn("RemoveAllItems: {:X} holds item {:X} with extra data counting {}; counted 1 so that it can be removed", formID, pEntry->form->formID,
                             pCount->count);
                pCount->count = 1;
            }
            inLists += ListCount(pList);
        }

        const int32_t cCount = BaseCount(pBaseContainer, pEntry->form) + pEntry->count;
        if (inLists > cCount)
        {
            spdlog::info("RemoveAllItems: {:X} holds {} of item {:X} in extra data but counts {}; counted {} so that removing them ends", formID, inLists,
                         pEntry->form->formID, cCount, inLists);
            pEntry->count += inLists - cCount;
        }
    }
}

namespace
{
/** One removal of an emptying: an item, the list it goes with, and how many. */
struct ItemRemoval
{
    TESBoundObject* pItem = nullptr;
    //! The item's list that goes; null to take loose copies.
    ExtraDataList* pList = nullptr;
    int32_t Count = 0;
    //! How many the inventory held before it.
    int32_t CountBefore = 0;
};

//! An item's list, by address: an address alone may be another item's list later, once the first is freed.
using ItemList = std::pair<const TESForm*, const ExtraDataList*>;

/** What an emptying's removals left as it was: it stays, and the others still go. */
struct EmptyingNotes
{
    Vector<const TESForm*> StuckItems;
    Vector<ItemList> StuckLists;
};

/**
 * Tell whether a list of notes holds one.
 *
 * @param acNotes The notes.
 * @param acWanted The one looked for.
 * @return True when it does.
 */
template <class T> bool Noted(const Vector<T>& acNotes, const T& acWanted) noexcept
{
    return std::find(acNotes.begin(), acNotes.end(), acWanted) != acNotes.end();
}

/**
 * Find what to remove next of one changed item: one of its lists, else its loose copies.
 *
 * @param apBase The base container, or null.
 * @param acEntry The item's entry among the changes.
 * @param apItem The item.
 * @param acNotes What the emptying learned so far.
 * @return The removal; none when nothing of it is left to take.
 */
std::optional<ItemRemoval> NextRemovalOf(const TESContainer* apBase, const ExtraContainerChanges::Entry& acEntry, TESBoundObject* apItem, const EmptyingNotes& acNotes) noexcept
{
    const int32_t cTotal = BaseCount(apBase, apItem) + acEntry.count;
    if (acEntry.dataList)
    {
        for (ExtraDataList* pList : *acEntry.dataList)
        {
            // A worn list used up by an earlier removal of this emptying counts zero or less, and stays: it holds nothing more.
            const bool cHoldsItems = pList && pList->data && ListCount(pList) > 0;
            if (cHoldsItems && !Noted(acNotes.StuckLists, ItemList{apItem, pList}))
                return ItemRemoval{apItem, pList, ListCount(pList), cTotal};
        }
    }
    const int32_t cLoose = LooseCount(apBase, &acEntry, apItem);
    return cLoose > 0 ? std::optional<ItemRemoval>(ItemRemoval{apItem, nullptr, cLoose, cTotal}) : std::nullopt;
}

/**
 * Find what to remove next from an inventory: first its changed items, then those of the base container it never changed.
 * Leveled lists given to a copy as items are among the changes, and go as the items do; one in the base container is no item, as the game rolls it when the reference is made.
 *
 * @param apBase The base container, or null.
 * @param apChanges The inventory changes, or null.
 * @param acNotes What the emptying learned so far.
 * @return The removal; none when the inventory is empty but for what stays.
 */
std::optional<ItemRemoval> NextRemoval(const TESContainer* apBase, const ExtraContainerChanges::Data* apChanges, const EmptyingNotes& acNotes) noexcept
{
    if (apChanges && apChanges->entries)
    {
        for (const ExtraContainerChanges::Entry* pEntry : *apChanges->entries)
        {
            TESBoundObject* pItem = pEntry ? Cast<TESBoundObject>(pEntry->form) : nullptr;
            if (!pItem || Noted<const TESForm*>(acNotes.StuckItems, pItem) || ExtraContainerChanges::FindEntry(apChanges, pItem) != pEntry)
                continue;
            if (const std::optional<ItemRemoval> cNext = NextRemovalOf(apBase, *pEntry, pItem, acNotes))
                return cNext;
        }
    }
    for (uint32_t i = 0; apBase && i < apBase->count; ++i)
    {
        const TESContainer::Entry* pBaseEntry = apBase->entries[i];
        TESForm* pForm = pBaseEntry ? pBaseEntry->form : nullptr;
        TESBoundObject* pItem = pForm && pForm->formType != FormType::LeveledItem ? Cast<TESBoundObject>(pForm) : nullptr;
        if (!pItem || Noted<const TESForm*>(acNotes.StuckItems, pItem) || ExtraContainerChanges::FindEntry(apChanges, pItem))
            continue;
        if (const int32_t cCount = BaseCount(apBase, pItem); cCount > 0)
            return ItemRemoval{pItem, nullptr, cCount, cCount};
    }
    return std::nullopt;
}

/**
 * Count the removals an emptying may need: two for each item and each list, one for each item of the base container, and room for lists an unequip splits off.
 *
 * @param apBase The base container, or null.
 * @param apChanges The inventory changes, or null.
 * @return How many it is given.
 */
size_t RemovalsFor(const TESContainer* apBase, const ExtraContainerChanges::Data* apChanges) noexcept
{
    size_t removals = 16;
    if (apChanges && apChanges->entries)
    {
        for (const ExtraContainerChanges::Entry* pEntry : *apChanges->entries)
        {
            removals += 2;
            if (pEntry && pEntry->dataList)
                for (const ExtraDataList* pList : *pEntry->dataList)
                    removals += pList ? 2 : 0;
        }
    }
    return removals + (apBase ? apBase->count : 0);
}

/**
 * Note a removal that changed nothing: its list, or its item, stays.
 *
 * @param aHolder The holder's form id, for the log.
 * @param acRemoval The removal.
 * @param aCountAfter How many the inventory holds after it.
 * @param aNotes What the emptying learned so far.
 */
void NoteUnchanged(const uint32_t aHolder, const ItemRemoval& acRemoval, const int32_t aCountAfter, EmptyingNotes& aNotes) noexcept
{
    spdlog::warn("RemoveAllItems: {:X} kept item {:X} (count {}) after removing {} {}; it stays, the other items still go", aHolder, acRemoval.pItem->formID,
                 aCountAfter, acRemoval.Count, acRemoval.pList ? "with one of its lists" : "loose");
    if (acRemoval.pList)
        aNotes.StuckLists.push_back(ItemList{acRemoval.pItem, acRemoval.pList});
    else
        aNotes.StuckItems.push_back(acRemoval.pItem);
}

/**
 * Say why an inventory could not be emptied: which items took the removals it was given, and what it still holds of its changed items.
 *
 * @param apBase The base container, or null.
 * @param apChanges The inventory changes as they are now, or null.
 * @param acRemovals How many removals each item took, by form id.
 * @return The text, for the log.
 */
std::string DescribeUnfinishedRemoval(const TESContainer* apBase, const ExtraContainerChanges::Data* apChanges, const std::map<uint32_t, uint32_t>& acRemovals) noexcept
{
    std::string text = "removals:";
    for (const auto& [cItem, cTimes] : acRemovals)
        text += fmt::format(" {:X} x{}", cItem, cTimes);
    text += "; still held:";
    if (apChanges && apChanges->entries)
    {
        for (const ExtraContainerChanges::Entry* pEntry : *apChanges->entries)
        {
            const int32_t cHeld = pEntry && pEntry->form ? BaseCount(apBase, pEntry->form) + pEntry->count : 0;
            if (cHeld > 0)
                text += fmt::format(" {} of {:X}", cHeld, pEntry->form->formID);
        }
    }
    return text;
}
} // namespace

/**
 * Empty this inventory, whatever it holds.
 * Not the game's RemoveAllItems: after each removal it goes back to an item's first list, and loops forever when a removal leaves that list in place.
 * Here every removal must take its list away or lower the item's count; a list or an item that does neither is left, logged, and the rest still go.
 * The changes are read again after each removal, as unequipping can merge or free an item's other lists.
 *
 * @param acKept The weapons that stay in hand; none by default.
 */
void TESObjectREFR::RemoveAllItems(const Vector<KeptWeapon>& acKept) noexcept
{
    ScopedEquipOverride equipOverride;
    ScopedInventoryOverride inventoryOverride;

    MatchCountsToExtraData();

    const TESContainer* pBase = GetContainer();
    EmptyingNotes notes;
    for (const KeptWeapon& weapon : acKept)
        notes.StuckLists.push_back(ItemList{weapon.pItem, weapon.pList});
    std::map<uint32_t, uint32_t> removals;
    for (size_t left = RemovalsFor(pBase, GetContainerChanges());; --left)
    {
        const std::optional<ItemRemoval> cNext = NextRemoval(pBase, GetContainerChanges(), notes);
        if (!cNext)
            return;
        if (left == 0)
        {
            spdlog::warn("RemoveAllItems: {:X} still held items after its removals ran out; what is left stays ({})", formID,
                         DescribeUnfinishedRemoval(pBase, GetContainerChanges(), removals));
            return;
        }
        ++removals[cNext->pItem->formID];

        HandWatch hands(this, cNext->pItem);
        RemoveItem(cNext->pItem, cNext->Count, ITEM_REMOVE_REASON::kRemove, cNext->pList, nullptr);
        const ExtraContainerChanges::Entry* pAfter = ExtraContainerChanges::FindEntry(GetContainerChanges(), cNext->pItem);
        DropSpentList(pAfter, cNext->pList);
        hands.EmptyRemovedHands();

        // Progress: the list is gone, the item's count went down, or a leveled list's stack was taken out whole (LeveledListRepair).
        const int32_t cCountAfter = BaseCount(pBase, cNext->pItem) + (pAfter ? pAfter->count : 0);
        const bool cListGone = cNext->pList && !HoldsList(pAfter, cNext->pList);
        const bool cLeveledListTakenOut = cNext->pItem->formType == FormType::LeveledItem && !pAfter;
        if (cCountAfter >= cNext->CountBefore && !cListGone && !cLeveledListTakenOut)
            NoteUnchanged(formID, *cNext, cCountAfter, notes);
    }
}

/**
 * Take out of this inventory the items an entry names: its base, its brew and its extra data, as many as it counts.
 * A stack with extra data goes with the game's own list for it, so an enchanted or tempered item goes and its plain twin stays.
 * Each removal is checked by counting again, within a budget; the change reaches the server and the other games as any removal does.
 *
 * @param acEntry The items to take out; its count is how many.
 * @return How many were taken out; fewer than the entry counts when this inventory held fewer.
 */
int32_t TESObjectREFR::RemoveMatchingItems(const Inventory::Entry& acEntry) noexcept
{
    const BrewedItem cBrew(acEntry.BrewedPotion);
    TESBoundObject* pItem = Cast<TESBoundObject>(GetGameItem(acEntry.BaseId, cBrew));
    if (!pItem || acEntry.Count <= 0)
        return 0;

    size_t budget = ItemLists(GetContainerChanges(), pItem).size() + kMatchingRemovalSpare;
    int32_t removed = 0;
    while (removed < acEntry.Count && budget > 0)
    {
        --budget;
        const std::optional<MatchingStack> cStack = FindMatchingStack(this, pItem, acEntry);
        if (!cStack)
            break;
        bool putBack = false;
        const int32_t cTaken = RemoveFromStack(pItem, *cStack, std::min(cStack->Available, acEntry.Count - removed), acEntry, putBack);
        // A removal that took only another stack's copies, now put back, may still find the entry's own on the next try, within the budget.
        if (cTaken <= 0 && !putBack)
            break;
        removed += std::max(cTaken, 0);
    }

    if (removed > 0)
    {
        ContainerMenuRefresh::RefreshIfShowing(this);
        UpdateItemList(nullptr);
    }
    return removed;
}

/**
 * Remove copies from one stack of an item, counting only the copies that match the entry as taken.
 * A loose removal the game took from another stack (a worn, tempered or enchanted copy) is put back, so only the entry's own copies ever go.
 * What went is the item's total before less its total after the put-back: a worn copy put back unworn would otherwise count as a matching one.
 *
 * @param apItem The item.
 * @param acStack The stack to remove from.
 * @param aCount How many copies to remove.
 * @param acEntry The entry the copies must match.
 * @param aOutPutBack Set true when copies of another stack had to be put back, so another try may still find the entry's own.
 * @return How many matching copies went; 0 when none did.
 */
int32_t TESObjectREFR::RemoveFromStack(TESBoundObject* apItem, const MatchingStack& acStack, const int32_t aCount, const Inventory::Entry& acEntry, bool& aOutPutBack) noexcept
{
    const auto cOnlyItem = [apItem](TESForm& aForm) { return &aForm == apItem; };
    const Inventory cBefore = GetInventory(cOnlyItem);

    HandWatch hands(this, apItem);
    RemoveItem(apItem, aCount, ITEM_REMOVE_REASON::kRemove, acStack.pList, nullptr);
    if (aCount >= acStack.Available)
        DropSpentList(ExtraContainerChanges::FindEntry(GetContainerChanges(), apItem), acStack.pList);
    hands.EmptyRemovedHands();

    aOutPutBack = PutBackOtherStacks(cBefore, acEntry);
    const int64_t cTaken = TotalCount(cBefore) - TotalCount(GetInventory(cOnlyItem));
    if (cTaken <= 0)
    {
        spdlog::warn("RemoveMatchingItems: {:X} kept item {:X} after removing {} {}", formID, apItem->formID, aCount, acStack.pList ? "with its list" : "loose");
        return 0;
    }
    return static_cast<int32_t>(cTaken);
}

/**
 * Put back copies of other stacks of an item that a removal took although they did not match the entry.
 * Stacks that merge with each other are one group, put back once by what the group lost.
 *
 * @param acBefore The inventory's stacks of the item before the removal.
 * @param acEntry The entry the removal was for.
 * @return True when anything was put back.
 */
bool TESObjectREFR::PutBackOtherStacks(const Inventory& acBefore, const Inventory::Entry& acEntry) noexcept
{
    bool putBack = false;
    for (size_t i = 0; i < acBefore.Entries.size(); ++i)
    {
        const Inventory::Entry& cWas = acBefore.Entries[i];
        if (cWas.CanBeMerged(acEntry) || IsGroupSeen(acBefore, i))
            continue;
        const int64_t cGroupBefore = GroupCount(acBefore, cWas);
        const int64_t cNow = CountMatchingItems(cWas);
        if (cNow >= cGroupBefore)
            continue;
        Inventory::Entry back = cWas;
        back.Count = static_cast<int32_t>(cGroupBefore - cNow);
        back.ExtraWorn = false;
        back.ExtraWornLeft = false;
        spdlog::warn("RemoveMatchingItems: {:X} lost {} copies of a stack it was not asked to remove; they are put back", formID, back.Count);
        AddOrRemoveItem(back);
        putBack = true;
    }
    return putBack;
}

/**
 * Count how many copies of an entry's items this inventory holds, extra data included: a worn stack never counts for an unworn entry.
 *
 * @param acEntry The items looked for; its count is not compared.
 * @return How many it holds.
 */
int64_t TESObjectREFR::CountMatchingItems(const Inventory::Entry& acEntry) const noexcept
{
    return GroupCount(GetInventory(), acEntry);
}

TESContainer* TESObjectREFR::GetContainer() const noexcept
{
    TP_THIS_FUNCTION(TGetContainer, TESContainer*, const TESObjectREFR);

    POINTER_SKYRIMSE(TGetContainer, s_getContainer, 19702, 19702);

    return TiltedPhoques::ThisCall(s_getContainer, this);
}

int64_t TESObjectREFR::GetItemCountInInventory(TESForm* apItem) const noexcept
{
    int64_t count = GetContainer()->GetItemCount(apItem);

    auto* pContainerChanges = GetContainerChanges()->entries;
    for (auto pChange : *pContainerChanges)
    {
        if (pChange && pChange->form)
        {
            if (pChange->form->formID == apItem->formID)
            {
                count += pChange->count;
                break;
            }
        }
    }

    return count;
}

TESObjectCELL* TESObjectREFR::GetParentCellEx() const noexcept
{
    return parentCell ? parentCell : GetSaveParentCell();
}

/**
 * Name an item for the other players: its form's id, or, for a potion or poison brewed in this game, its effects with the id FFFFFFFF:0.
 *
 * @param acItem The item's base form, or the poison on a weapon.
 * @param aId Set to the id the other players know it by.
 * @param aBrew Set to the brew when it was brewed in this game; left empty otherwise.
 * @return False when the item's plugin is not known to the server.
 */
bool TESObjectREFR::GetServerItemId(const TESForm& acItem, GameId& aId, Inventory::PotionData& aBrew) noexcept
{
    if (!World::Get().GetModSystem().GetServerModId(acItem.formID, aId))
        return false;
    if (!acItem.IsTemporary() || acItem.formType != FormType::Alchemy)
        return true;

    static_cast<const AlchemyItem&>(acItem).GetPotionData(aBrew);
    // Each game gives the same brew its own temporary id, so the effects alone name it.
    if (!aBrew.IsEmpty())
        aId.BaseId = 0;
    return true;
}

/**
 * Find an item another player named: the form with its id, or the brew made here from its effects.
 *
 * @param acId The id as sent.
 * @param acBrew The item's brew made here, from the brew sent with the id.
 * @return The form, or null when this game does not have the item.
 */
TESForm* TESObjectREFR::GetGameItem(const GameId& acId, const BrewedItem& acBrew) noexcept
{
    if (AlchemyItem* pBrew = acBrew.Get())
        return pBrew;

    // A brew that could not be made here keeps the id FFFFFFFF:0, which names no form in this game.
    return TESForm::GetById(World::Get().GetModSystem().GetGameId(acId));
}

void TESObjectREFR::GetItemFromExtraData(Inventory::Entry& arEntry, ExtraDataList* apExtraDataList) noexcept
{
    auto& modSystem = World::Get().GetModSystem();

    if (ExtraCount* pExtraCount = Cast<ExtraCount>(apExtraDataList->GetByType(ExtraDataType::Count)))
    {
        arEntry.Count = pExtraCount->count;
    }

    if (ExtraCharge* pExtraCharge = Cast<ExtraCharge>(apExtraDataList->GetByType(ExtraDataType::Charge)))
    {
        arEntry.ExtraCharge = pExtraCharge->fCharge;
    }

    if (ExtraEnchantment* pExtraEnchantment = Cast<ExtraEnchantment>(apExtraDataList->GetByType(ExtraDataType::Enchantment)))
    {
        TP_ASSERT(pExtraEnchantment->pEnchantment, "Null enchantment in ExtraEnchantment");

        // A save can hold an item enchanted with nothing; it is read as an item without an enchantment.
        if (pExtraEnchantment->pEnchantment)
        {
            modSystem.GetServerModId(pExtraEnchantment->pEnchantment->formID, arEntry.ExtraEnchantId);

            if (pExtraEnchantment->pEnchantment->formID & 0xFF000000)
            {
                pExtraEnchantment->pEnchantment->GetEffects(arEntry.EnchantData.Effects);

                uint32_t objectId = modSystem.GetGameId(arEntry.BaseId);
                TESForm* pObject = TESForm::GetById(objectId);
                if (pObject)
                    arEntry.EnchantData.IsWeapon = pObject->formType == FormType::Weapon;
            }

            arEntry.ExtraEnchantCharge = pExtraEnchantment->usCharge;
            arEntry.ExtraEnchantRemoveUnequip = pExtraEnchantment->bRemoveOnUnequip;
        }
    }

    if (ExtraHealth* pExtraHealth = Cast<ExtraHealth>(apExtraDataList->GetByType(ExtraDataType::Health)))
    {
        arEntry.ExtraHealth = pExtraHealth->fHealth;
    }

    if (ExtraPoison* pExtraPoison = Cast<ExtraPoison>(apExtraDataList->GetByType(ExtraDataType::Poison)))
    {
        TP_ASSERT(pExtraPoison->pPoison, "Null poison in ExtraPoison");
        if (pExtraPoison && pExtraPoison->pPoison)
        {
            GetServerItemId(*pExtraPoison->pPoison, arEntry.ExtraPoisonId, arEntry.BrewedPoison);
            arEntry.ExtraPoisonCount = pExtraPoison->uiCount;
        }
    }

    if (ExtraSoul* pExtraSoul = Cast<ExtraSoul>(apExtraDataList->GetByType(ExtraDataType::Soul)))
    {
        arEntry.ExtraSoulLevel = (int32_t)pExtraSoul->cSoul;
    }

    /*
    if (ExtraTextDisplayData* pExtraTextDisplayData = Cast<ExtraTextDisplayData>(apExtraDataList->GetByType(ExtraDataType::TextDisplayData)))
    {
        if (pExtraTextDisplayData->DisplayName)
            arEntry.ExtraTextDisplayName = pExtraTextDisplayData->DisplayName;
        else
            arEntry.ExtraTextDisplayName = "";
    }
    */

    arEntry.ExtraWorn = apExtraDataList->Contains(ExtraDataType::Worn);
    arEntry.ExtraWornLeft = apExtraDataList->Contains(ExtraDataType::WornLeft);

    arEntry.IsQuestItem = apExtraDataList->HasQuestObjectAlias();
}

ExtraDataList* TESObjectREFR::GetExtraDataFromItem(const Inventory::Entry& arEntry) noexcept
{
    auto& modSystem = World::Get().GetModSystem();

    ExtraDataList* pExtraDataList = nullptr;

    if (!arEntry.ContainsExtraData())
        return pExtraDataList;

    pExtraDataList = ExtraDataList::New();

    if (arEntry.ExtraCharge > 0.f)
    {
        pExtraDataList->SetChargeData(arEntry.ExtraCharge);
    }

    if (arEntry.ExtraEnchantId != 0)
    {
        EnchantmentItem* pEnchantment = nullptr;
        if (arEntry.ExtraEnchantId.ModId == 0xFFFFFFFF)
        {
            pEnchantment = EnchantmentItem::Create(arEntry.EnchantData);
        }
        else
        {
            uint32_t enchantId = modSystem.GetGameId(arEntry.ExtraEnchantId);
            pEnchantment = Cast<EnchantmentItem>(TESForm::GetById(enchantId));
        }

        // An enchantment this game cannot find or make is left out: an item enchanted with nothing breaks the game's inventory code.
        if (pEnchantment)
            pExtraDataList->SetEnchantmentData(pEnchantment, arEntry.ExtraEnchantCharge, arEntry.ExtraEnchantRemoveUnequip);
        else
            spdlog::error("Item {:X}:{:X}: its enchantment {:X}:{:X} was not found or made here; the item is given without it", arEntry.BaseId.ModId, arEntry.BaseId.BaseId,
                          arEntry.ExtraEnchantId.ModId, arEntry.ExtraEnchantId.BaseId);
    }

    if (arEntry.ExtraPoisonId != 0)
    {
        // The weapon's poison takes its own reference of a brew, so this one can be released when the function ends.
        const BrewedItem cBrewedPoison(arEntry.BrewedPoison);
        if (AlchemyItem* pPoison = Cast<AlchemyItem>(GetGameItem(arEntry.ExtraPoisonId, cBrewedPoison)))
            pExtraDataList->SetPoison(pPoison, arEntry.ExtraPoisonCount);
        else
            spdlog::warn("Item {:X}:{:X}: its poison {:X}:{:X} was not found or made here; the item is given without it", arEntry.BaseId.ModId, arEntry.BaseId.BaseId,
                         arEntry.ExtraPoisonId.ModId, arEntry.ExtraPoisonId.BaseId);
    }

    if (arEntry.ExtraHealth > 0.f)
    {
        pExtraDataList->SetHealth(arEntry.ExtraHealth);
    }

    if (arEntry.ExtraSoulLevel > 0 && arEntry.ExtraSoulLevel <= 5)
    {
        pExtraDataList->SetSoulData(static_cast<SOUL_LEVEL>(arEntry.ExtraSoulLevel));
    }

    if (arEntry.ExtraWorn)
    {
        pExtraDataList->SetWorn(false);
    }

    if (arEntry.ExtraWornLeft)
    {
        pExtraDataList->SetWorn(true);
    }

    // TODO: this is causing crashes
    /*
    if (!arEntry.ExtraTextDisplayName.empty())
    {
        ExtraTextDisplayData* pExtraText = Memory::Allocate<ExtraTextDisplayData>();
        *((uint64_t*)pExtraText) = 0x1416244D0;
        pExtraText->next = nullptr;
        pExtraText->DisplayName = arEntry.ExtraTextDisplayName.c_str();
        pExtraText->usCustomNameLength = arEntry.ExtraTextDisplayName.length();
        pExtraText->iOwnerInstance = -2;
        pExtraText->fTemperFactor = 1.0F;
        pExtraDataList->Add(ExtraDataType::TextDisplayData, pExtraText);
    }
    */

    if (pExtraDataList->data == nullptr)
    {
        Memory::Delete(pExtraDataList->bitfield);
        Memory::Delete(pExtraDataList);
        pExtraDataList = nullptr;
    }

    return pExtraDataList;
}

Inventory TESObjectREFR::GetInventory() const noexcept
{
    return GetInventory([](TESForm& aForm) { return true; });
}

Inventory TESObjectREFR::GetInventory(std::function<bool(TESForm&)> aFilter) const noexcept
{
    Inventory inventory{};

    if (TESContainer* pBaseContainer = GetContainer())
    {
        for (int i = 0; i < pBaseContainer->count; i++)
        {
            TESContainer::Entry* pGameEntry = pBaseContainer->entries[i];
            if (!pGameEntry || !pGameEntry->form)
            {
                spdlog::warn("Entry or form for inventory item is null.");
                continue;
            }

            if (!aFilter(*pGameEntry->form))
                continue;

            Inventory::Entry entry;
            GetServerItemId(*pGameEntry->form, entry.BaseId, entry.BrewedPotion);
            entry.Count = pGameEntry->count;

            inventory.Entries.push_back(std::move(entry));
        }
    }

    Inventory extraInventory{};

    auto pExtraContChangesEntries = GetContainerChanges()->entries;
    for (auto pGameEntry : *pExtraContChangesEntries)
    {
        if (!pGameEntry || !pGameEntry->form)
            continue;

        if (!aFilter(*pGameEntry->form))
            continue;

        Inventory::Entry entry{};
        GetServerItemId(*pGameEntry->form, entry.BaseId, entry.BrewedPotion);
        entry.Count = pGameEntry->count;

        for (ExtraDataList* pExtraDataList : *pGameEntry->dataList)
        {
            // A list the game used up and left behind counts zero or less: it holds nothing.
            if (!pExtraDataList || ListCount(pExtraDataList) <= 0)
                continue;

            Inventory::Entry innerEntry;
            innerEntry.BaseId = entry.BaseId;
            innerEntry.BrewedPotion = entry.BrewedPotion;
            innerEntry.Count = 1;

            GetItemFromExtraData(innerEntry, pExtraDataList);

            entry.Count -= innerEntry.Count;

            extraInventory.Entries.push_back(std::move(innerEntry));
        }

        if (entry.Count != 0)
            extraInventory.Entries.push_back(std::move(entry));
    }

    spdlog::debug("ExtraInventory count: {}", extraInventory.Entries.size());

    Inventory minimizedExtraInventory{};

    for (auto& entry : extraInventory.Entries)
    {
        auto duplicate = std::find_if(minimizedExtraInventory.Entries.begin(), minimizedExtraInventory.Entries.end(), [entry](const Inventory::Entry& newEntry) { return newEntry.CanBeMerged(entry); });

        if (duplicate == std::end(minimizedExtraInventory.Entries))
        {
            minimizedExtraInventory.Entries.push_back(entry);
            continue;
        }

        duplicate->Count += entry.Count;
    }

    spdlog::debug("MinExtraInventory count: {}", minimizedExtraInventory.Entries.size());

    for (auto& entry : minimizedExtraInventory.Entries)
    {
        if (entry.ContainsExtraData())
            continue;

        auto duplicate = std::find_if(inventory.Entries.begin(), inventory.Entries.end(), [entry](const Inventory::Entry& newEntry) { return newEntry.CanBeMerged(entry); });

        if (duplicate == std::end(inventory.Entries))
            continue;

        entry.Count += duplicate->Count;
        duplicate->Count = 0;
    }

    spdlog::debug("MinExtraInventory count after: {}", minimizedExtraInventory.Entries.size());

    inventory.Entries.insert(inventory.Entries.end(), minimizedExtraInventory.Entries.begin(), minimizedExtraInventory.Entries.end());

    spdlog::debug("Inventory count before: {}", inventory.Entries.size());

    inventory.RemoveByFilter([](const auto& entry) { return entry.Count == 0; });

    spdlog::debug("Inventory count after: {}", inventory.Entries.size());

    return inventory;
}

Inventory TESObjectREFR::GetArmor() const noexcept
{
    return GetInventory([](TESForm& aForm) { return aForm.formType == FormType::Armor; });
}

Inventory TESObjectREFR::GetWornArmor() const noexcept
{
    Inventory wornArmor = GetArmor();
    wornArmor.RemoveByFilter([](const auto& entry) { return !entry.IsWorn(); });
    return wornArmor;
}

bool TESObjectREFR::IsItemInInventory(uint32_t aFormID) const noexcept
{
    Inventory inventory = GetInventory([aFormID](TESForm& aForm) { return aForm.formID == aFormID; });
    return !inventory.Entries.empty();
}

/**
 * Empty this inventory and fill it with another, what is worn in it equipped.
 *
 * @param acInventory The inventory to set.
 * @param aIsNpc Whether this is an NPC: its worn items are equipped as the game equips them (AddOrRemoveItem), and a weapon it already holds stays in hand.
 */
void TESObjectREFR::SetInventory(const Inventory& acInventory, const bool aIsNpc) noexcept
{
    spdlog::debug("Setting inventory for {:X}", formID);

    ScopedInventoryOverride _;

    const Vector<KeptWeapon> cKept = aIsNpc ? FindWeaponsToKeep(this, acInventory) : Vector<KeptWeapon>{};
    RemoveAllItems(cKept);

    for (const Inventory::Entry& entry : acInventory.Entries)
    {
        if (entry.Count != 0 && !KeepsWeaponFor(this, cKept, entry))
            AddOrRemoveItem(entry, true, false, aIsNpc);
    }

    // Once for the whole set: RemoveAllItems freed every entry an open container menu's list shows.
    ContainerMenuRefresh::RefreshIfShowing(this);
}

/**
 * Remove every item that is no quest item from this inventory.
 *
 * @param aCurrentInventory What this inventory holds; the count of each entry removed is made negative.
 * @param acKept The weapons that stay in hand; none by default.
 * @return The form ids of the quest items, which stay.
 */
Vector<uint32_t> TESObjectREFR::RemoveNonQuestItems(Inventory& aCurrentInventory, const Vector<KeptWeapon>& acKept) noexcept
{
    ScopedEquipOverride equipOverride_;

    Vector<uint32_t> questEntries{};

    auto& modSystem = World::Get().GetModSystem();

    for (auto& entry : aCurrentInventory.Entries)
    {
        if (entry.IsQuestItem)
        {
            uint32_t gameId = modSystem.GetGameId(entry.BaseId);
            questEntries.emplace_back(gameId);
            continue;
        }

        // The weapon in hand is an entry of its own; others like it go.
        const auto cIsInHand = [&entry](const KeptWeapon& acWeapon)
        {
            const Inventory::Entry& cWanted = *acWeapon.pWanted;
            return cWanted.BaseId == entry.BaseId && cWanted.ExtraWorn == entry.ExtraWorn && cWanted.ExtraWornLeft == entry.ExtraWornLeft;
        };
        const bool cKept = std::any_of(acKept.begin(), acKept.end(), cIsInHand);
        if (entry.Count <= 0 || cKept)
            continue;

        entry.Count = -entry.Count;
        AddOrRemoveItem(entry, true);
    }

    // Asked for a loose twin, the game can take the weapon in hand: what it left goes too, as both are then added again.
    for (const KeptWeapon& weapon : acKept)
    {
        const bool cIsQuestItem = std::find(questEntries.begin(), questEntries.end(), weapon.pItem->formID) != questEntries.end();
        if (cIsQuestItem || KeepsWeaponFor(this, acKept, *weapon.pWanted))
            continue;
        Inventory::Entry left{};
        left.BaseId = weapon.pWanted->BaseId;
        left.Count = -static_cast<int32_t>(GetItemCountInInventory(weapon.pItem));
        if (left.Count < 0)
            AddOrRemoveItem(left, true);
    }

    return questEntries;
}

/**
 * Set this inventory as SetInventory does, but leave the quest items it holds.
 *
 * @param aCurrentInventory What this inventory holds; the count of each entry removed is made negative.
 * @param acSourceInventory The inventory to set.
 * @param aIsNpc Whether this is an NPC, as for SetInventory.
 */
void TESObjectREFR::SetInventoryRetainingQuestItems(Inventory& aCurrentInventory, const Inventory& acSourceInventory, const bool aIsNpc) noexcept
{
    spdlog::debug("Setting inventory for {:X}", formID);

    ScopedInventoryOverride _;

    // Remove all non-quest items first
    const Vector<KeptWeapon> cKept = aIsNpc ? FindWeaponsToKeep(this, acSourceInventory) : Vector<KeptWeapon>{};
    Vector<uint32_t> questItemIds = RemoveNonQuestItems(aCurrentInventory, cKept);
    auto& modSystem = World::Get().GetModSystem();

    for (const auto& entry : acSourceInventory.Entries)
    {
        uint32_t gameId = modSystem.GetGameId(entry.BaseId);

        // If the item is not in the list of quest items, add it
        if (std::find(questItemIds.begin(), questItemIds.end(), gameId) == questItemIds.end())
        {
            if (entry.Count != 0 && !KeepsWeaponFor(this, cKept, entry))
                AddOrRemoveItem(entry, true, false, aIsNpc);
        }
    }

    // Once for the whole set: the removals above freed entries an open container menu's list may show.
    ContainerMenuRefresh::RefreshIfShowing(this);
}

void TESObjectREFR::AddOrRemoveItem(const Inventory::Entry& arEntry, bool aIsSettingInventory, bool aPickedUp, const bool aEquipWorn) noexcept
{
    // A brew already in this game is handed back by the game, so adding and removing it reach the same item.
    const BrewedItem cBrew(arEntry.BrewedPotion);
    TESBoundObject* pObject = Cast<TESBoundObject>(GetGameItem(arEntry.BaseId, cBrew));
    if (!pObject)
    {
        spdlog::warn("{}: Object to add not found, {:X}:{:X}.", __FUNCTION__, arEntry.BaseId.ModId, arEntry.BaseId.BaseId);
        return;
    }
    const uint32_t objectId = pObject->formID;

    // An inventory carries its base container's levelled lists, which are no items: added, they would stay as lists in this one.
    if (pObject->formType == FormType::LeveledItem)
        return;

    // A whole inventory set again is noted once, by Actor::SetActorInventory.
    if (!aIsSettingInventory)
        NoteActorChange(this, RecentModelChanges::Kind::ItemsChanged);
    // An NPC gets its worn items as the game equips them: added unworn, then marked worn by the equip below (live-equip-while-away, live-npc-arrives-armed).
    // Added already marked worn, that equip takes them off again: clothes at once, a weapon out of its hand a frame later.
    // An actor without a loaded AI process cannot be equipped below, so its items are added marked worn.
    const Actor* pSelf = Cast<Actor>(this);
    const bool cEquipsWorn = aEquipWorn && pSelf && pSelf->HasLoadedProcess();
    std::optional<Inventory::Entry> unworn;
    if (cEquipsWorn)
    {
        unworn = arEntry;
        unworn->ExtraWorn = false;
        unworn->ExtraWornLeft = false;
    }
    const Inventory::Entry& cAdded = unworn ? *unworn : arEntry;
    ExtraDataList* pExtraDataList = GetExtraDataFromItem(cAdded);

    // A quest object another player picked up from the world already reached their copy here, through the replayed pick-up.
    // Only that pick-up's own change is skipped: a quest item taken from a container or given by a script is added as usual.
    // This game's player still gets theirs below.
    Actor* pCopy = Cast<Actor>(this);
    const bool cAlreadyOnCopy = aPickedUp && arEntry.IsQuestItem && arEntry.Count > 0 && !aIsSettingInventory && pCopy && pCopy->GetExtension()->IsRemotePlayer() &&
                                IsItemInInventory(objectId);
    if (cAlreadyOnCopy)
        spdlog::info("QuestItem: {:X} already reached copy {:X} through its owner's pick-up; not added again", objectId, formID);

    if (arEntry.Count > 0 && !cAlreadyOnCopy)
    {
        spdlog::debug("Adding item {:X}, count {}", pObject->formID, arEntry.Count);
        AddObjectToContainer(pObject, pExtraDataList, arEntry.Count, nullptr);
        cBrew.CountAsHeld(arEntry.Count);

        // The game's equip code reads the actor's AI process, and an actor not loaded here has none.
        if (Actor* pWearer = Cast<Actor>(this); pWearer && pWearer->HasLoadedProcess())
        {
            TESForm* pRightSlot = cEquipsWorn ? EquipManager::HandSlot(pObject, false) : DefaultObjectManager::Get().rightEquipSlot;
            // Added unworn, the item's own stack is named, or the game may equip a plain twin of a tempered or enchanted copy; null names the loose copies.
            ExtraDataList* pWornList = nullptr;
            if (unworn && arEntry.IsWorn())
            {
                if (const std::optional<MatchingStack> cStack = FindMatchingStack(this, pObject, cAdded))
                    pWornList = cStack->pList;
                // An enchantment a player made has another id in each game, so its stack matches nothing: it is the one just added.
                else if (HoldsList(ExtraContainerChanges::FindEntry(GetContainerChanges(), pObject), pExtraDataList))
                    pWornList = pExtraDataList;
            }
            if (arEntry.ExtraWorn)
                EquipManager::Get()->Equip(pWearer, pObject, pWornList, arEntry.Count, pRightSlot, false, true, false, false);
            else if (arEntry.ExtraWornLeft)
                EquipManager::Get()->Equip(pWearer, pObject, pWornList, arEntry.Count, DefaultObjectManager::Get().leftEquipSlot, false, true, false, false);
        }
    }
    else if (arEntry.Count < 0)
    {
        spdlog::debug("Removing item {:X}, count {}", pObject->formID, -arEntry.Count);
        HandWatch hands(this, pObject);
        RemoveItem(pObject, -arEntry.Count, ITEM_REMOVE_REASON::kRemove, pExtraDataList, nullptr);
        hands.EmptyRemovedHands();
    }

    // TODO(cosideci): this is still flawed. Adding the refr to the quest leader is hard.
    // It is still recommended that the quest leader loots all quest items.
    if (arEntry.IsQuestItem && arEntry.Count > 0 && !aIsSettingInventory)
    {
        PlayerCharacter* pPlayer = PlayerCharacter::Get();

        if (!pPlayer->IsItemInInventory(objectId))
        {
            Actor* pActor = Cast<Actor>(this);
            if (pActor && pActor->GetExtension()->IsRemotePlayer())
                pPlayer->AddOrRemoveItem(arEntry);
        }
    }

    // The queued update below reaches an open container menu frames later, and a removal may have freed an entry its list still shows.
    // A whole inventory set refreshes the menu once, at its end.
    if (!aIsSettingInventory)
        ContainerMenuRefresh::RefreshIfShowing(this);
    UpdateItemList(nullptr);
}

void TESObjectREFR::UpdateItemList(TESForm* pUnkForm) noexcept
{
    TP_THIS_FUNCTION(TUpdateItemList, void, TESObjectREFR, TESForm*);
    POINTER_SKYRIMSE(TUpdateItemList, updateItemList, 52849, 51911);
    TiltedPhoques::ThisCall(updateItemList, this, pUnkForm);
}

bool TESObjectREFR::Activate(TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* aObjectToGet, int32_t aCount, char aDefaultProcessing) noexcept
{
    ScopedActivateOverride _;

    return TiltedPhoques::ThisCall(RealActivate, this, apActivator, aUnk1, aObjectToGet, aCount, aDefaultProcessing);
}

void TESObjectREFR::EnableImpl() noexcept
{
    TP_THIS_FUNCTION(TEnableImpl, void, TESObjectREFR, bool aResetInventory);

    POINTER_SKYRIMSE(TEnableImpl, s_enable, 19800, 19373);

    NoteActorChange(this, RecentModelChanges::Kind::Enable);
    MarkOffByOurCode(this, false);
    TiltedPhoques::ThisCall(s_enable, this, false);
}

uint32_t TESObjectREFR::GetAnimationVariableInt(BSFixedString* apVariableName) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(uint32_t, ObjectReference, GetAnimationVariableInt, BSFixedString*);

    return s_pGetAnimationVariableInt(this, apVariableName);
}

static thread_local bool s_cancelAnimationWaitEvent = false;

bool TESObjectREFR::PlayAnimationAndWait(BSFixedString* apAnimation, BSFixedString* apEventName) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(bool, ObjectReference, PlayAnimationAndWait, BSFixedString*, BSFixedString*);

    s_cancelAnimationWaitEvent = true;
    bool result = s_pPlayAnimationAndWait(this, apAnimation, apEventName);
    s_cancelAnimationWaitEvent = false;
    return result;
}

#define OBJECT_ANIM_SYNC 0

bool TP_MAKE_THISCALL(HookPlayAnimationAndWait, void, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apAnimation, BSFixedString* apEventName)
{
    spdlog::debug("Animation: {}, EventName: {}", apAnimation->AsAscii(), apEventName->AsAscii());

#if OBJECT_ANIM_SYNC
    if (!s_cancelAnimationWaitEvent && !apSelf->IsTemporary())
        World::Get().GetRunner().Trigger(ScriptAnimationEvent(apSelf->formID, apAnimation->AsAscii(), apEventName->AsAscii()));
#endif

    return TiltedPhoques::ThisCall(RealPlayAnimationAndWait, apThis, auiStackID, apSelf, apAnimation, apEventName);
}

static thread_local bool s_cancelAnimationEvent = false;

bool TESObjectREFR::PlayAnimation(BSFixedString* apEventName) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(bool, ObjectReference, PlayAnimation, BSFixedString*);

    s_cancelAnimationEvent = true;
    bool result = s_pPlayAnimation(this, apEventName);
    s_cancelAnimationEvent = false;
    return result;
}

bool TESObjectREFR::SendAnimationEvent(BSFixedString* apEventName) noexcept
{
    return animationGraphHolder.SendAnimationEvent(apEventName);
}

/**
 * Find a part of this object's 3D by its name.
 *
 * @param acpName The part's name.
 * @return The part; null when there is none, or its 3D is not loaded.
 */
NiAVObject* TESObjectREFR::FindPart(const char* acpName) noexcept
{
    NiNode* p3D = GetNiNode();
    return p3D ? p3D->FindByName(BSFixedString(acpName)) : nullptr;
}

bool TP_MAKE_THISCALL(HookPlayAnimation, void, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apEventName)
{
    spdlog::debug("EventName: {}", apEventName->AsAscii());

#if OBJECT_ANIM_SYNC
    if (!s_cancelAnimationEvent && !apSelf->IsTemporary())
        World::Get().GetRunner().Trigger(ScriptAnimationEvent(apSelf->formID, String{}, apEventName->AsAscii()));
#endif

    return TiltedPhoques::ThisCall(RealPlayAnimation, apThis, auiStackID, apSelf, apEventName);
}

bool TP_MAKE_THISCALL(HookActivate, TESObjectREFR, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* apObjectToGet, int32_t aCount, char aDefaultProcessing)
{
    Actor* pActivator = Cast<Actor>(apActivator);

    // A copy of another game's actor never goes through a load door on its own here: its owner's game reports where it went.
    // Otherwise this game's AI takes the copy to a cell its owner never entered, where it is removed and spawned again.
    // The owner's own use of the door is replayed with TESObjectREFR::Activate, and stops here too when the game carries it out (live-door-copy-replay).
    const ActorExtension* pActivatorExtension = pActivator ? pActivator->GetExtension() : nullptr;
    if (pActivatorExtension && pActivatorExtension->IsRemote() && apThis->baseForm && apThis->baseForm->formType == FormType::Door &&
        apThis->extraData.Contains(ExtraDataType::Teleport))
    {
        // The copy's AI tries again while its package lasts, so this is logged at most every 5 s.
        static std::atomic<int64_t> s_lastRefusalLogMs{0};
        const int64_t cNowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        int64_t lastMs = s_lastRefusalLogMs.load();
        if (cNowMs - lastMs >= 5000 && s_lastRefusalLogMs.compare_exchange_strong(lastMs, cNowMs))
            spdlog::info("DoorCopy: load door {:X} not used by {:X}, a copy of another game's actor; its owner's game reports where it goes", apThis->formID, pActivator->formID);
        return false;
    }

    // A living copy of another player's follower is not this player's to talk to, recruit or steal from: her own game runs her.
    if (Actor* pTarget = apActivator == PlayerCharacter::Get() ? Cast<Actor>(apThis) : nullptr)
    {
        const ActorExtension* pTargetExtension = pTarget->GetExtension();
        if (pTargetExtension && pTargetExtension->IsFollowerCopy() && !pTarget->IsDead())
        {
            spdlog::info("Follower: copy {:X} is another player's follower; activating her does nothing here", pTarget->formID);
            return false;
        }
        // Another player is talked to through our own box (TradeAskService), not the game's dialogue: "Let's trade" or "Never mind".
        if (pTargetExtension && pTargetExtension->IsRemotePlayer() && !pTarget->IsDead())
        {
            const uint32_t cFormId = pTarget->formID;
            World::Get().GetRunner().Queue([cFormId] { World::Get().ctx().at<TradeAskService>().Talk(cFormId); });
            return false;
        }
    }

    // Exclude books from activation since only reading them removes them from the cell
    // Note: Books are now unsynced 
    if (pActivator && apThis->baseForm->formType != FormType::Book)
    {
        auto openState = TESObjectREFR::kNone;
        bool blocked = false;
        if (apThis->baseForm->formType == FormType::Door)
        {
            openState = apThis->GetOpenState();
            // Read now: a script can block the door in its own OnActivate, before the queued event is handled.
            blocked = apThis->IsActivationBlocked();
        }

        // Held by handles: the activation can delete the reference, as a pickup does, before the event is handled.
        const ActivateEventRef cObject{apThis->formID, apThis->GetHandle().handle.iBits};
        const ActivateEventRef cActivator{pActivator->formID, pActivator->GetHandle().handle.iBits};
        World::Get().GetRunner().Trigger(
            ActivateEvent(cObject, cActivator, apObjectToGet, aCount, aDefaultProcessing, aUnk1, openState, false, blocked)
        );
    }

    return TiltedPhoques::ThisCall(RealActivate, apThis, apActivator, aUnk1, apObjectToGet, aCount, aDefaultProcessing);
}

void TP_MAKE_THISCALL(HookAddInventoryItem, TESObjectREFR, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner)
{
    if (!ScopedInventoryOverride::IsOverriden())
    {
        Inventory::Entry item{};
        TESObjectREFR::GetServerItemId(*apItem, item.BaseId, item.BrewedPotion);
        item.Count = aCount;

        if (apExtraData)
            apThis->GetItemFromExtraData(item, apExtraData);

        QueueReferenceInventoryChange(apThis, InventoryChangeEvent(apThis->formID, std::move(item)), apOldOwner);
    }

    spdlog::debug("Adding inventory item {:X} to {:X}", apItem->formID, apThis->formID);

    TiltedPhoques::ThisCall(RealAddInventoryItem, apThis, apItem, apExtraData, aCount, apOldOwner);
}

BSPointerHandle<TESObjectREFR>*
TP_MAKE_THISCALL(HookRemoveInventoryItem, TESObjectREFR, BSPointerHandle<TESObjectREFR>* apResult, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc, const NiPoint3* apRotate)
{
    // The player dropping an item from the inventory comes here, as RemoveItem with the "dropping" reason.
    // It does not pass through Actor::DropObject, the only other place drops are announced to the other players.
    const bool cOwnDrop = aReason == ITEM_REMOVE_REASON::kDropping && !ScopedInventoryOverride::IsOverriden() && apThis == PlayerCharacter::Get();
    bool takenOffBody = false;
    Inventory::Entry dropped{};

    // A leveled list held as an item is no item: the game cannot remove it, and a load resetting the holder's outfit would ask forever.
    if (LeveledListRepair::TakeOut(apThis, apItem))
    {
        apResult->handle.iBits = 0;
        return apResult;
    }

    if (!ScopedInventoryOverride::IsOverriden())
    {
        Inventory::Entry item{};
        TESObjectREFR::GetServerItemId(*apItem, item.BaseId, item.BrewedPotion);

        if (apExtraList)
        {
            ScopedExtraDataOverride _;
            apThis->GetItemFromExtraData(item, apExtraList);
        }

        item.Count = -aCount;
        dropped = item;

        // Out of a dead body another player's game runs, into the world next to this player: a hand took it.
        // That game's body loses it too, or its owner could still take it there and one item would be two.
        const auto cTaken = aReason == ITEM_REMOVE_REASON::kDropping && !apMoveToRef ? Utils::GetBodyTakeToken(Cast<Actor>(apThis), apDropLoc) : std::nullopt;
        if (cTaken)
        {
            spdlog::info("BodyTake: {:X} x{} taken off {:X}, a body another game runs; its owner's body loses it too", apItem->formID, aCount, apThis->formID);
            InventoryChangeEvent event(apThis->formID, std::move(item));
            event.ServerId = cTaken->ServerId;
            event.OwnershipEpoch = cTaken->OwnershipEpoch;
            World::Get().GetRunner().Trigger(std::move(event));
            takenOffBody = true;
            // What lies in the world is worn by nobody.
            dropped.ExtraWorn = false;
            dropped.ExtraWornLeft = false;
        }
        else
            QueueReferenceInventoryChange(apThis, InventoryChangeEvent(apThis->formID, std::move(item)), apMoveToRef);
    }

    spdlog::debug("Removing inventory item {:X} from {:X}", apItem->formID, apThis->formID);

    ScopedEquipOverride _;

    if (!cOwnDrop && !takenOffBody)
        return TiltedPhoques::ThisCall(RealRemoveInventoryItem, apThis, apResult, apItem, aCount, aReason, apExtraList, apMoveToRef, apDropLoc, apRotate);

    // Held while the game drops it, so a DropObject hook on the way neither re-announces the drop nor queues the change twice.
    BSPointerHandle<TESObjectREFR>* pResult;
    {
        ScopedInventoryOverride __;
        pResult = TiltedPhoques::ThisCall(RealRemoveInventoryItem, apThis, apResult, apItem, aCount, aReason, apExtraList, apMoveToRef, apDropLoc, apRotate);
    }

    // The reference exists now; where it lies is what the other players need.
    if (pResult)
    {
        if (TESObjectREFR* pDropped = TESObjectREFR::GetByHandle(pResult->handle.iBits))
            World::Get().GetRunner().Trigger(ItemDroppedEvent{pDropped->formID, dropped});
    }

    return pResult;
}

void TP_MAKE_THISCALL(HookRotateX, TESObjectREFR, float aAngle)
{
    if (apThis->formType == Actor::Type)
    {
        const auto pActor = static_cast<Actor*>(apThis);
        // We don't allow remotes to move, except a corpse falling with its own ragdoll (see HookSetPosition).
        const ActorExtension* pExtension = pActor->GetExtension();
    if (pExtension && pExtension->IsRemote() && !pActor->actorState.IsDeadOrDying())
            return;
    }

    return TiltedPhoques::ThisCall(RealRotateX, apThis, aAngle);
}

void TP_MAKE_THISCALL(HookRotateY, TESObjectREFR, float aAngle)
{
    if (apThis->formType == Actor::Type)
    {
        const auto pActor = static_cast<Actor*>(apThis);
        // We don't allow remotes to move, except a corpse falling with its own ragdoll (see HookSetPosition).
        const ActorExtension* pExtension = pActor->GetExtension();
    if (pExtension && pExtension->IsRemote() && !pActor->actorState.IsDeadOrDying())
            return;
    }

    return TiltedPhoques::ThisCall(RealRotateY, apThis, aAngle);
}

void TP_MAKE_THISCALL(HookRotateZ, TESObjectREFR, float aAngle)
{
    if (apThis->formType == Actor::Type)
    {
        const auto pActor = static_cast<Actor*>(apThis);
        // We don't allow remotes to move, except a corpse falling with its own ragdoll (see HookSetPosition).
        const ActorExtension* pExtension = pActor->GetExtension();
    if (pExtension && pExtension->IsRemote() && !pActor->actorState.IsDeadOrDying())
            return;
    }

    return TiltedPhoques::ThisCall(RealRotateZ, apThis, aAngle);
}

void TP_MAKE_THISCALL(HookLockChange, TESObjectREFR)
{
    TiltedPhoques::ThisCall(RealLockChange, apThis);
    // Read now: a key that unlocks a load door also takes the player through it, and its cell is gone by the time the event is handled.
    const TESObjectCELL* pCell = apThis->GetParentCellEx();
    const bool cCellLoaded = pCell && pCell->IsAttached();
    const auto* pLock = apThis->GetLock();
    if(pLock)
        World::Get().GetRunner().Trigger(LockChangeEvent(apThis->formID, pLock->IsLocked(), pLock->lockLevel, cCellLoaded));
    else
        World::Get().GetRunner().Trigger(LockChangeEvent(apThis->formID, false, 0, cCellLoaded));
}

#ifdef SKYRIMVR
TP_THIS_FUNCTION(TReferenceEnable, void, TESObjectREFR, bool aResetInventory);
TP_THIS_FUNCTION(TReferenceDisable, void, TESObjectREFR);
static TReferenceEnable* RealReferenceEnable = nullptr;
static TReferenceDisable* RealReferenceDisable = nullptr;

// TESObjectREFR's Disable, after the slot VR adds for AttachWeapon (SE 0x89).
constexpr size_t kDisableSlot = 0x8A;

// A switch that changed the disabled flag is reported; ObjectService decides whether the party gets it.
void ReportEnableChange(const TESObjectREFR* apRef, bool aWasDisabled) noexcept
{
    if (apRef && aWasDisabled != apRef->IsDisabled() && !apRef->IsTemporary() && !IsProcessExiting())
        World::Get().GetRunner().Trigger(ReferenceEnableEvent(apRef->formID, !apRef->IsDisabled()));
}

void TP_MAKE_THISCALL(HookReferenceEnable, TESObjectREFR, bool aResetInventory)
{
    const bool cWasDisabled = apThis->IsDisabled();
    TiltedPhoques::ThisCall(RealReferenceEnable, apThis, aResetInventory);
    ReportEnableChange(apThis, cWasDisabled);
}

void TP_MAKE_THISCALL(HookReferenceDisable, TESObjectREFR)
{
    const bool cWasDisabled = apThis->IsDisabled();
    TiltedPhoques::ThisCall(RealReferenceDisable, apThis);
    ReportEnableChange(apThis, cWasDisabled);
}

static TiltedPhoques::Initializer s_referenceEnableHooks(
    []()
    {
        POINTER_SKYRIMSE(TReferenceEnable, s_referenceEnable, 19800, 19373);
        VersionDbPtr<void*> refrVtable(235511);
        RealReferenceEnable = s_referenceEnable.Get();
        if (auto* pVtable = reinterpret_cast<void* const*>(refrVtable.Get()))
            RealReferenceDisable = static_cast<TReferenceDisable*>(pVtable[kDisableSlot]);
        TP_HOOK(&RealReferenceEnable, HookReferenceEnable);
        TP_HOOK(&RealReferenceDisable, HookReferenceDisable);
    });
#endif

static TiltedPhoques::Initializer s_objectReferencesHooks(
    []()
    {
        POINTER_SKYRIMSE(TLockChange, s_lockChange, 19512, 19512);
        // POINTER_SKYRIMSE(TSetLeveledCreature, s_SetLeveledCreature, 20231);
        POINTER_SKYRIMSE(TRotate, s_rotateX, 19787, 19787);
        POINTER_SKYRIMSE(TRotate, s_rotateY, 19788, 19788);
        POINTER_SKYRIMSE(TRotate, s_rotateZ, 19789, 19362);
        POINTER_SKYRIMSE(TActivate, s_activate, 19796, 19369);
        POINTER_SKYRIMSE(TAddInventoryItem, s_addInventoryItem, 19708, 19708);
        POINTER_SKYRIMSE(TRemoveInventoryItem, s_removeInventoryItem, 19689, 19689);
        POINTER_SKYRIMSE(TPlayAnimationAndWait, s_playAnimationAndWait, 56206, 56206);
        POINTER_SKYRIMSE(TPlayAnimation, s_playAnimation, 56205, 56205);

        RealLockChange = s_lockChange.Get();
        // RealSetLeveledCreature = s_SetLeveledCreature.Get();
        RealRotateX = s_rotateX.Get();
        RealRotateY = s_rotateY.Get();
        RealRotateZ = s_rotateZ.Get();
        RealActivate = s_activate.Get();
        RealAddInventoryItem = s_addInventoryItem.Get();
        RealRemoveInventoryItem = s_removeInventoryItem.Get();
        RealPlayAnimationAndWait = s_playAnimationAndWait.Get();
        RealPlayAnimation = s_playAnimation.Get();

        TP_HOOK(&RealLockChange, HookLockChange);
        // TP_HOOK(&RealSetLeveledCreature, HookSetLeveledCreature);
        TP_HOOK(&RealRotateX, HookRotateX);
        TP_HOOK(&RealRotateY, HookRotateY);
        TP_HOOK(&RealRotateZ, HookRotateZ);
        TP_HOOK(&RealActivate, HookActivate);
        TP_HOOK(&RealAddInventoryItem, HookAddInventoryItem);
        TP_HOOK(&RealRemoveInventoryItem, HookRemoveInventoryItem);
        TP_HOOK(&RealPlayAnimationAndWait, HookPlayAnimationAndWait);
        TP_HOOK(&RealPlayAnimation, HookPlayAnimation);
    });
