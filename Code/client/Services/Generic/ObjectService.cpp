#include <Services/ObjectService.h>
#include <Services/SyncedObjects.h>
#include <Services/AuditService.h>
#include <AuditKinds.h>

#include <World.h>
#include <Helpers/GameScreens.h>
#include <Components.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/CellChangeEvent.h>
#include <Events/ActivateEvent.h>
#include <Events/LockChangeEvent.h>
#include <Events/ScriptAnimationEvent.h>
#include <Messages/ServerTimeSettings.h>
#include <Messages/AssignObjectsRequest.h>
#include <Messages/AssignObjectsResponse.h>
#include <Messages/ActivateRequest.h>
#include <Messages/NotifyActivate.h>
#include <Messages/LockChangeRequest.h>
#include <Messages/NotifyLockChange.h>
#include <Messages/ScriptAnimationRequest.h>
#include <Messages/NotifyScriptAnimation.h>
#include <Messages/RequestReferenceEnable.h>
#include <Messages/NotifyReferenceEnable.h>
#include <Events/ReferenceEnableEvent.h>
#include <Events/ScriptDoorEvent.h>
#include <Services/PartyService.h>
#include <Structs/DoorState.h>

#include <PlayerCharacter.h>
#include <Copies/Takeover.h>
#include <Games/ActorExtension.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/BGSEncounterZone.h>
#include <Forms/TESFaction.h>
#include <Games/TES.h>

#include <inttypes.h>
#include <unordered_set>

// The states travel as the game's own numbers.
static_assert(DoorState::kOpen == TESObjectREFR::kOpen && DoorState::kOpening == TESObjectREFR::kOpening && DoorState::kClosed == TESObjectREFR::kClosed &&
              DoorState::kClosing == TESObjectREFR::kClosing && DoorState::kNone == TESObjectREFR::kNone);

namespace
{
/**
 * Find the id the server knows a reference's cell by, to name where an activation or a lock change happened.
 *
 * @param aModSystem The plugins this game and the server share.
 * @param acObject The reference.
 * @param aCellId Set to the cell's server id when it is found.
 * @return False, with an error logged, when the reference has no cell or the server does not know its cell's plugin.
 */
bool FindServerCellId(const ModSystem& aModSystem, const TESObjectREFR& acObject, GameId& aCellId) noexcept
{
    TESObjectCELL* pCell = acObject.GetParentCellEx();
    if (!pCell)
    {
        spdlog::error("Activated object has no parent cell: {:X}", acObject.formID);
        return false;
    }

    if (!aModSystem.GetServerModId(pCell->formID, aCellId))
    {
        spdlog::error("Server cell id not found for cell form id {:X}", pCell->formID);
        return false;
    }

    return true;
}
/**
 * Tell the sync audit what this game did with another game's activation.
 *
 * @param acMessage The activation.
 * @param aOutcome Done, refused or not shown here.
 */
void NoteActivationReplay(const NotifyActivate& acMessage, const int64_t aOutcome) noexcept
{
    AuditService::NoteEvent(AuditKinds::kActivation, AuditKinds::PackGameId(acMessage.Id.ModId, acMessage.Id.BaseId), acMessage.ActivatorId, {aOutcome});
}
} // namespace

ObjectService::ObjectService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport)
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&ObjectService::OnDisconnected>(this);
    m_cellChangeConnection = aDispatcher.sink<CellChangeEvent>().connect<&ObjectService::OnCellChange>(this);
    m_onActivateConnection = aDispatcher.sink<ActivateEvent>().connect<&ObjectService::OnActivate>(this);
    m_activateConnection = aDispatcher.sink<NotifyActivate>().connect<&ObjectService::OnActivateNotify>(this);
    m_lockChangeConnection = aDispatcher.sink<LockChangeEvent>().connect<&ObjectService::OnLockChange>(this);
    m_lockChangeNotifyConnection = aDispatcher.sink<NotifyLockChange>().connect<&ObjectService::OnLockChangeNotify>(this);
    m_assignObjectConnection = aDispatcher.sink<AssignObjectsResponse>().connect<&ObjectService::OnAssignObjectsResponse>(this);
    m_scriptAnimationConnection = aDispatcher.sink<ScriptAnimationEvent>().connect<&ObjectService::OnScriptAnimationEvent>(this);
    m_scriptAnimationNotifyConnection = aDispatcher.sink<NotifyScriptAnimation>().connect<&ObjectService::OnNotifyScriptAnimation>(this);
    m_referenceEnableConnection = aDispatcher.sink<ReferenceEnableEvent>().connect<&ObjectService::OnReferenceEnableEvent>(this);
    m_referenceEnableNotifyConnection = aDispatcher.sink<NotifyReferenceEnable>().connect<&ObjectService::OnNotifyReferenceEnable>(this);
    m_scriptDoorConnection = aDispatcher.sink<ScriptDoorEvent>().connect<&ObjectService::OnScriptDoorEvent>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&ObjectService::OnUpdate>(this);

    EventDispatcherManager::Get()->activateEvent.RegisterSink(this);
}

/**
 * Tell whether a cell is a player home: its contents are not synced, unless the server says so, as chests there are the player's own storage.
 *
 * @param apCell The cell.
 * @return True for a cell in the no-reset zone, but for one known exception.
 */
bool IsPlayerHome(const TESObjectCELL* apCell) noexcept
{
    if (apCell && apCell->loadedCellData && apCell->loadedCellData->encounterZone)
    {
        // Only return true if cell has the NoResetZone encounter zone
        if (apCell->loadedCellData->encounterZone->formID == 0xf90b1)
        {
            switch (apCell->formID)
            {
            case 0xeec55: // one known exception: Sinderion's Field Lab
                return false;
            default: return true;
            }
        }
    }

    return false;
}

/**
 * Find each loaded faction's containers for a jailed player's belongings and stolen items, which are never synced: each player's items stay apart (#700).
 *
 * @return The containers; only compared by address, never read through.
 */
Set<const TESObjectREFR*> GetPlayerStashContainers() noexcept
{
    Set<const TESObjectREFR*> containers{};

    ModManager* pModManager = ModManager::Get();
    if (!pModManager)
        return containers;

    for (const TESFaction* pFaction : pModManager->factions)
    {
        if (!pFaction)
            continue;

        if (pFaction->crimeData.playerInventoryContainer)
            containers.insert(pFaction->crimeData.playerInventoryContainer);

        if (pFaction->crimeData.stolenGoodsContainer)
            containers.insert(pFaction->crimeData.stolenGoodsContainer);
    }

    return containers;
}

/**
 * Tell whether a door or container is synced between the games.
 *
 * @param apObject The object.
 * @param acPlayerStashContainers The stash containers (GetPlayerStashContainers).
 * @return False for a stash container and the quest chests that take the player's whole inventory.
 */
bool ShouldSyncObject(const TESObjectREFR* apObject, const Set<const TESObjectREFR*>& acPlayerStashContainers) noexcept
{
    if (!apObject)
        return false;

    if (acPlayerStashContainers.contains(apObject))
        return false;

    // Quest chests that take the player's whole inventory without going through faction crime data.
    switch (apObject->formID)
    {
    case 0x39CF1: // Don't sync the chest in the "Diplomatic Immunity" quest
        return false;
    case 0x3EF03: // ...as well as in the "No One Escapes Cidhna Mine" quest
        return false;
    default:
        return true;
    }
}

void ObjectService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    // TODO(cosideci): clear object components
    m_enableChanges.clear();
    m_enableWaiting.clear();
    m_doorsMovedHere.clear();
    m_lockKnown.clear();
}

void ObjectService::OnCellChange(const CellChangeEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESObjectCELL* pCell = pPlayer->parentCell;

    // Player homes should not be synced, so that chest contents,
    // which are often used as storage, are never accidentally wiped.
    if (!World::Get().GetServerSettings().SyncPlayerHomes && IsPlayerHome(pCell))
        return;

    GameId cellId{};
    if (!m_world.GetModSystem().GetServerModId(pCell->formID, cellId))
    {
        spdlog::error("Server cell id not found for cell form id {:X}", pCell->formID);
        return;
    }

    GameId worldSpaceId{};
    if (TESWorldSpace* pWorldSpace = pPlayer->GetWorldSpace())
    {
        if (!m_world.GetModSystem().GetServerModId(pWorldSpace->formID, worldSpaceId))
        {
            spdlog::error("Server world space id not found for world space form id {:X}", pWorldSpace->formID);
            return;
        }
    }

    Vector<FormType> formTypes = {FormType::Container, FormType::Door};
    // Door seemed to be at the wrong form id (29, now 32), verify this.
    Vector<TESObjectREFR*> objects = pCell->GetRefsByFormTypes(formTypes);

    AssignObjectsRequest request{};

    const Set<const TESObjectREFR*> playerStashContainers = GetPlayerStashContainers();

    for (TESObjectREFR* pObject : objects)
    {
        if (!ShouldSyncObject(pObject, playerStashContainers))
        {
            spdlog::warn("Excluding sync for {:X}", pObject->formID);
            continue;
        }

        ObjectData objectData{};
        objectData.CellId = cellId;
        objectData.WorldSpaceId = worldSpaceId;
        objectData.CurrentCoords = GridCellCoords::CalculateGridCellCoords(pObject->position.x, pObject->position.y);

        if (!m_world.GetModSystem().GetServerModId(pObject->formID, objectData.Id))
        {
            spdlog::error("Server form id not found for object with form id {:X}", pObject->formID);
            continue;
        }

        if (Lock* pLock = pObject->GetLock())
        {
            objectData.CurrentLockData.IsLocked = pLock->IsLocked();
            objectData.CurrentLockData.LockLevel = pLock->lockLevel;
        }

        if (pObject->baseForm->formType == FormType::Container)
            objectData.CurrentInventory = pObject->GetInventory();

        request.Objects.push_back(objectData);
    }

    m_transport.Send(request);
}

void ObjectService::OnAssignObjectsResponse(const AssignObjectsResponse& acMessage) noexcept
{
    for (const ObjectData& objectData : acMessage.Objects)
    {
        const uint32_t cObjectId = World::Get().GetModSystem().GetGameId(objectData.Id);
        TESObjectREFR* pObject = Cast<TESObjectREFR>(TESForm::GetById(cObjectId));
        if (!pObject)
        {
            spdlog::error("Object not found for form id {:X} (server mod {:X}, base {:X})", cObjectId, objectData.Id.ModId, objectData.Id.BaseId);
            continue;
        }

        CreateObjectEntity(pObject->formID, objectData.ServerId);

        if (!objectData.IsSenderFirst && objectData.CurrentLockData != LockData{})
        {
            Lock* pLock = pObject->GetLock();
            if (!pLock)
                pLock = pObject->CreateLock();
            if (pLock)
            {
                pLock->lockLevel = objectData.CurrentLockData.LockLevel;
                pLock->SetLock(objectData.CurrentLockData.IsLocked);
                pObject->LockChange();
            }
        }
        // The lock as it is now, after the server's state was applied or kept: a cell reset or a change made elsewhere leaves nothing stale behind.
        const Lock* pLockNow = pObject->GetLock();
        m_lockKnown[pObject->formID] = LockSendRules::LockState{pLockNow && pLockNow->IsLocked(), pLockNow ? static_cast<int32_t>(pLockNow->lockLevel) : 0};

        // A door used in another game while this one was away is set to the state the server last passed on.
        // It comes even when this game is the first in the cell: the door may have been used from the next cell over.
        // Setting it is not an activation, so nothing is sent back.
        const auto cShared = static_cast<TESObjectREFR::OpenState>(objectData.DoorOpenState);
        if (cShared != TESObjectREFR::kNone && pObject->baseForm->formType == FormType::Door && !pObject->extraData.Contains(ExtraDataType::Teleport))
        {
            const bool cOpen = cShared == TESObjectREFR::kOpen;
            const TESObjectREFR::OpenState cLocal = pObject->GetOpenState();
            const Lock* pLock = pObject->GetLock();
            // A door locked here stays shut: opening it would unlock it, as the game's SetOpen does.
            const bool cLockedHere = pLock && pLock->IsLocked();
            const bool cMovedHere = m_doorsMovedHere.contains(pObject->formID);
            if (cLocal == TESObjectREFR::kNone || cLocal == cShared || cLocal == (cOpen ? TESObjectREFR::kOpening : TESObjectREFR::kClosing) || (cOpen && cLockedHere) || cMovedHere)
            {
                spdlog::info("Door {:X}: {} in the other games when this game came in; {} here (state {})", pObject->formID, cOpen ? "open" : "closed",
                             cLocal == TESObjectREFR::kNone ? "no state known" : cOpen && cLockedHere ? "left shut, it is locked" : cMovedHere ? "left as this game's script left it" : "already so",
                             static_cast<int>(cLocal));
            }
            else
            {
                pObject->SetOpen(cOpen);
                spdlog::info("Door {:X}: {} in the other games when this game came in; set {} here from state {}", pObject->formID, cOpen ? "open" : "closed",
                             cOpen ? "open" : "closed", static_cast<int>(cLocal));
            }
        }

        if (objectData.IsSenderFirst)
            continue;

        if (pObject->baseForm->formType == FormType::Container)
        {
            Inventory currentInventory = pObject->GetInventory();

            if (currentInventory.ContainsQuestItems())
                pObject->SetInventoryRetainingQuestItems(currentInventory, objectData.CurrentInventory);
            else
                pObject->SetInventory(objectData.CurrentInventory);
        }
    }
}

entt::entity ObjectService::CreateObjectEntity(const uint32_t acFormId, const uint32_t acServerId) noexcept
{
    const auto view = m_world.view<FormIdComponent, ObjectComponent>();

    const auto cObjectEntity = Utils::FindById<ObjectComponent>(view, acServerId);

    if (cObjectEntity)
        return *cObjectEntity;

    entt::entity entity = m_world.create();
    spdlog::debug("Created object entity, server id: {:X}, form id {:X}", acServerId, acFormId);

    m_world.emplace<FormIdComponent>(entity, acFormId);
    m_world.emplace<ObjectComponent>(entity, acServerId);

    return entity;
}

/**
 * An activation in this game: run it when it was held back to be run here, and send it when one of this game's own actors made it.
 * A copy's activation is not sent, as its owner's game reports its own.
 * An activation whose object or user the game deleted before this update is dropped.
 *
 * @param acEvent The activation: the object, who used it, and a door's state before it.
 */
void ObjectService::OnActivate(const ActivateEvent& acEvent) noexcept
{
    // Gone already when the activation deleted it, as picking up an item does: its memory may hold something else by now.
    TESObjectREFR* pObject = TESObjectREFR::GetByHandle(acEvent.Object.Handle);
    Actor* pActivator = Cast<Actor>(TESObjectREFR::GetByHandle(acEvent.Activator.Handle));
    if (!pObject || !pActivator)
    {
        spdlog::info("Activation of {:X} by {:X} not handled: the game deleted {} before the client's update", acEvent.Object.FormId, acEvent.Activator.FormId,
                     pObject ? "its user" : "the object");
        return;
    }

    if (acEvent.ActivateFlag)
    {
        pObject->Activate(pActivator, acEvent.Unk1, acEvent.pObjectToGet, acEvent.Count, acEvent.DefaultProcessing);
    }

    if (!m_transport.IsConnected())
        return;

    // A temporary reference exists only in this game, and its id means nothing in the others.
    if (pObject->IsTemporary())
        return;

    // A locked object opens the lockpicking menu, not itself, so its activation is not sent.
    // Only the locked bit counts: a leveled lock keeps its flag once unlocked, and that door's openings were never sent.
    if (Lock* pLock = pObject->GetLock())
    {
        if (pLock->IsLocked())
            return;
    }

    ActivateRequest request;

    if (!m_world.GetModSystem().GetServerModId(pObject->formID, request.Id))
    {
        spdlog::error("Server form id not found for object form id {:X}", pObject->formID);
        return;
    }

    if (!FindServerCellId(m_world.GetModSystem(), *pObject, request.CellId))
        return;

    auto view = m_world.view<FormIdComponent>();
    const auto cActivatorEntity = Utils::FindById<FormIdComponent>(view, pActivator->formID);

    if (!cActivatorEntity)
    {
        // spdlog::error("Activator entity not found for form id {:X}", pActivator->formID);
        return;
    }

    // Only this game's own actors: a remote copy's activation replays its owner's, and sending it back repeats it there.
    if (!m_world.all_of<LocalComponent>(*cActivatorEntity))
    {
        // Kept for when this game gains the NPC: a copy that sat down here can sit by its graph alone (Takeover::NoteGainedInFurniture).
        if (pObject->baseForm && pObject->baseForm->formType == FormType::Furniture)
            Takeover::NoteCopyFurniture(pActivator->formID, pObject->formID);
        spdlog::info("Activation of {:X} by {:X}, another game's actor, not sent: its owner reports its own", pObject->formID, pActivator->formID);
        return;
    }

    // A door whose activation a script blocks (BlockActivation) does not move here, so the other games must not open it either.
    // The script's own Activate with default processing only does move it, block or not, so that one is sent.
    const bool cDoor = pObject->baseForm && pObject->baseForm->formType == FormType::Door;
    if (cDoor && !acEvent.DefaultProcessing && acEvent.ActivationBlocked)
    {
        // A script can turn its door away again and again, so each door says so at most every 5 s.
        static Map<uint32_t, std::chrono::steady_clock::time_point> s_lastBlockedLog;
        const auto cNow = std::chrono::steady_clock::now();
        auto& last = s_lastBlockedLog[pObject->formID];
        if (cNow - last >= std::chrono::seconds(5))
        {
            last = cNow;
            spdlog::info("Door {:X} activated by {:X}, but a script blocks its activation; not sent", pObject->formID, pActivator->formID);
        }
        return;
    }

    std::optional<uint32_t> serverIdRes = Utils::GetServerId(*cActivatorEntity);
    if (!serverIdRes.has_value())
        return;

    request.ActivatorId = serverIdRes.value();
    request.PreActivationOpenState = acEvent.PreActivationOpenState;

    m_transport.Send(request);
    AuditService::NoteEvent(AuditKinds::kActivation, AuditKinds::PackGameId(request.Id.ModId, request.Id.BaseId), request.ActivatorId, {AuditKinds::kEventDone});

    if (pObject->baseForm && pObject->baseForm->formType == FormType::Door)
        spdlog::info("Door {:X} ({:X}:{:X}) activated by {:X} from state {}; sent to the players in cell {:X}:{:X}", pObject->formID, request.Id.ModId, request.Id.BaseId,
                     pActivator->formID, static_cast<int>(acEvent.PreActivationOpenState), request.CellId.ModId, request.CellId.BaseId);
}

void ObjectService::OnActivateNotify(const NotifyActivate& acMessage) noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ActivatorId);

    // An activation by one of this game's actors is our own coming back from another game.
    // Replaying it would do it twice, putting the player back through a load door.
    if (const auto entity = Utils::FindEntityByServerId(acMessage.ActivatorId); pActor && (pActor == PlayerCharacter::Get() || (entity && m_world.all_of<LocalComponent>(*entity))))
    {
        spdlog::warn("Activation of {:X}:{:X} by {:X}, an actor of this game, came back from another game; not done again", acMessage.Id.ModId, acMessage.Id.BaseId, pActor->formID);
        return;
    }

    const uint32_t cObjectId = World::Get().GetModSystem().GetGameId(acMessage.Id);
    TESObjectREFR* pObject = Cast<TESObjectREFR>(TESForm::GetById(cObjectId));
    if (!pObject)
    {
        spdlog::error("Failed to retrieve object to activate: {:X}:{:X} (form {:X} here), activated by server id {:X}", acMessage.Id.ModId, acMessage.Id.BaseId, cObjectId,
                      acMessage.ActivatorId);
        NoteActivationReplay(acMessage, AuditKinds::kEventNotShownHere);
        return;
    }

    // Used in another game since this game's script moved it, so the kept state is the newer one again.
    m_doorsMovedHere.erase(pObject->formID);

    // Only an object in a cell this game has loaded is used here: a script's use of a far or indoor reference must not run its scripts here.
    // A door's state still comes when this game enters its cell, with the cell's objects.
    const TESObjectCELL* pCell = pObject->GetParentCellEx();
    if (!pCell || !pCell->IsAttached())
    {
        spdlog::info("Activation of {:X}, activated by server id {:X}: its cell is not loaded here; not done", pObject->formID, acMessage.ActivatorId);
        NoteActivationReplay(acMessage, AuditKinds::kEventNotShownHere);
        return;
    }

    // A door that does not lead elsewhere is set to the state it was left in over there, not used again here.
    // It needs no actor, so a door opened by an NPC this game has no copy of opens too.
    // Setting it is not an activation here, so nothing is sent back and two games cannot pass it to and fro.
    const auto cRemoteBefore = static_cast<TESObjectREFR::OpenState>(acMessage.PreActivationOpenState);
    const auto cRemoteAfter = static_cast<TESObjectREFR::OpenState>(DoorState::AfterActivation(cRemoteBefore));
    if (pObject->baseForm->formType == FormType::Door && !pObject->extraData.Contains(ExtraDataType::Teleport) && cRemoteAfter != TESObjectREFR::kNone)
    {
        const bool cOpen = cRemoteAfter == TESObjectREFR::kOpen;
        const TESObjectREFR::OpenState cLocal = pObject->GetOpenState();
        const Lock* pLock = pObject->GetLock();
        const bool cLockedHere = pLock && pLock->IsLocked();
        const std::string cBy = pActor ? fmt::format("{:X}", pActor->formID) : fmt::format("server id {:X}, not here", acMessage.ActivatorId);

        // Already there, or on its way.
        if (cLocal == cRemoteAfter || cLocal == (cOpen ? TESObjectREFR::kOpening : TESObjectREFR::kClosing))
        {
            spdlog::info("Door {:X}: {} in another game (by {}); already {} here", pObject->formID, cOpen ? "opened" : "closed", cBy, static_cast<int>(cLocal));
            NoteActivationReplay(acMessage, AuditKinds::kEventDone);
            return;
        }

        // Opening a door locked here unlocks it too (the game's SetOpen does): it was unlocked over there, since a locked door's use is not sent.
        pObject->SetOpen(cOpen);
        spdlog::info("Door {:X}: {} in another game (by {}, from state {}); set {} here from state {}{}", pObject->formID, cOpen ? "opened" : "closed", cBy,
                     static_cast<int>(cRemoteBefore), cOpen ? "open" : "closed", static_cast<int>(cLocal), cLockedHere && cOpen ? ", and unlocked: it was locked here" : "");
        NoteActivationReplay(acMessage, AuditKinds::kEventDone);
        return;
    }

    if (!pActor)
    {
        spdlog::error("{}: could not find actor server id {:X} (object {:X})", __FUNCTION__, acMessage.ActivatorId, pObject->formID);
        NoteActivationReplay(acMessage, AuditKinds::kEventNotShownHere);
        return;
    }

    if (pObject->baseForm->formType == FormType::Door)
    {
        auto remotePreActivationState = static_cast<TESObjectREFR::OpenState>(acMessage.PreActivationOpenState);
        TESObjectREFR::OpenState localState = pObject->GetOpenState();
        const Lock* pLock = pObject->GetLock();
        const bool cLockedHere = pLock && pLock->IsLocked();

        if (remotePreActivationState != localState)
        {
            // The doors are unsynced at this point. If we'll Activate the one on our side
            // it'll just continue to be unsynced (open remotely, closed locally and vice versa)
            spdlog::info("Door {:X}: {:X} activated it in another game from state {}, here it is in state {}{}; left as it is", pObject->formID, pActor->formID,
                         static_cast<int>(remotePreActivationState), static_cast<int>(localState), cLockedHere ? " and locked" : "");
            NoteActivationReplay(acMessage, AuditKinds::kEventRefused);
            return;
        }

        // Activated by the other player's copy, which has no key: a door locked here stays shut.
        spdlog::info("Door {:X}: {:X} activated it in another game from state {}; done here too{}", pObject->formID, pActor->formID,
                     static_cast<int>(remotePreActivationState), cLockedHere ? ", but it is locked here and will not open" : "");
    }

    // unsure if these flags are the best, but these are passed with the papyrus Activate fn
    // might be an idea to have the client send the flags through NotifyActivate
    pObject->Activate(pActor, 0, nullptr, 1, 0);
    NoteActivationReplay(acMessage, AuditKinds::kEventDone);
}

void ObjectService::OnScriptDoorEvent(const ScriptDoorEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    // Only the leader's game runs the party's quests, so only its scripts' doors are shared.
    // A member's own scripts stay its own, and a state the server kept from an older use must not undo them.
    if (!m_world.GetPartyService().IsLeader())
    {
        m_doorsMovedHere.insert(acEvent.FormId);
        return;
    }

    // A load door is used in the other games, not set, and using it would take the leader's copy through.
    auto* pDoor = Cast<TESObjectREFR>(TESForm::GetById(acEvent.FormId));
    if (!pDoor || pDoor->extraData.Contains(ExtraDataType::Teleport))
        return;

    const TESObjectCELL* pCell = pDoor->GetParentCellEx();
    auto& modSystem = m_world.GetModSystem();
    ActivateRequest request;
    if (!pCell || !modSystem.GetServerModId(pDoor->formID, request.Id) || !modSystem.GetServerModId(pCell->formID, request.CellId))
        return;

    // Sent as the player's use of the door: the other games set the door from that, and the server keeps its state.
    const auto view = m_world.view<FormIdComponent, LocalComponent>();
    const auto cPlayerEntity = Utils::FindById<FormIdComponent>(view, 0x14);
    if (!cPlayerEntity)
        return;

    request.ActivatorId = view.get<LocalComponent>(*cPlayerEntity).Id;
    request.PreActivationOpenState = acEvent.Open ? DoorState::kClosed : DoorState::kOpen;
    m_transport.Send(request);
    AuditService::NoteEvent(AuditKinds::kActivation, AuditKinds::PackGameId(request.Id.ModId, request.Id.BaseId), request.ActivatorId, {AuditKinds::kEventDone});

    spdlog::info("Door {:X} ({:X}:{:X}) {} by a script here; sent to the players in cell {:X}:{:X}", pDoor->formID, request.Id.ModId, request.Id.BaseId,
                 acEvent.Open ? "opened" : "closed", request.CellId.ModId, request.CellId.BaseId);
}

/**
 * Send a lock this game set to the other players, when its cell is loaded here and its state is not the one last known (LockSendRules).
 * Every lock the game sets is remembered, sent or not, so a later change is judged against the lock as it really is.
 *
 * @param acEvent The lock as the game set it, and whether its cell was loaded then.
 */
void ObjectService::OnLockChange(const LockChangeEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    LockChangeRequest request;

    if (!m_world.GetModSystem().GetServerModId(acEvent.FormId, request.Id))
    {
        spdlog::error("Server form id for lock object not found, form id: {:X}", acEvent.FormId);
        return;
    }

    const auto* const pObject = Cast<TESObjectREFR>(TESForm::GetById(acEvent.FormId));
    if (!pObject)
        return;

    if (!FindServerCellId(m_world.GetModSystem(), *pObject, request.CellId))
        return;

    // A lock in a cell nobody here has loaded is the game's own routine, and a lock set to the state last known changes nothing.
    // Remembered either way: a change made while the cell was not loaded is still how the lock is now.
    const LockSendRules::LockState cNow{acEvent.IsLocked, static_cast<int32_t>(acEvent.LockLevel)};
    const auto cKnown = m_lockKnown.find(pObject->formID);
    const std::optional<LockSendRules::LockState> cLastKnown = cKnown != m_lockKnown.end() ? std::optional(cKnown->second) : std::nullopt;
    m_lockKnown[pObject->formID] = cNow;
    if (!LockSendRules::ShouldSend(acEvent.CellLoaded, cLastKnown, cNow))
    {
        if (acEvent.CellLoaded)
            spdlog::debug("Lock: {:X} set here to the state already known; not sent", pObject->formID);
        return;
    }

    request.IsLocked = acEvent.IsLocked;
    request.LockLevel = acEvent.LockLevel;

    m_transport.Send(request);
    spdlog::info("Lock: {:X} {} here (level {}); sent to the players in cell {:X}:{:X}", pObject->formID, acEvent.IsLocked ? "locked" : "unlocked", acEvent.LockLevel,
                 request.CellId.ModId, request.CellId.BaseId);
}

/**
 * Set a lock as another game has it, and remember that state, so a later re-lock here to the same state is not sent.
 *
 * @param acMessage The lock as the other game set it.
 */
void ObjectService::OnLockChangeNotify(const NotifyLockChange& acMessage) noexcept
{
    const auto cObjectId = World::Get().GetModSystem().GetGameId(acMessage.Id);
    if (cObjectId == 0)
    {
        spdlog::error("Failed to retrieve object id to (un)lock.");
        return;
    }

    auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(cObjectId));
    if (!pObject)
    {
        spdlog::error("Failed to retrieve object to (un)lock.");
        return;
    }

    auto* pLock = pObject->GetLock();

    // Known from here on: a later re-lock here to the state the other game set changes nothing for it, and is not sent.
    m_lockKnown[pObject->formID] = LockSendRules::LockState{acMessage.IsLocked, static_cast<int32_t>(acMessage.LockLevel)};

    // Already as the other game has it.
    const bool cLockedHere = pLock && pLock->IsLocked();
    if (cLockedHere == acMessage.IsLocked && (!cLockedHere || pLock->lockLevel == acMessage.LockLevel))
    {
        spdlog::info("Lock: {:X} {} in another game; already so here", pObject->formID, acMessage.IsLocked ? "locked" : "unlocked");
        return;
    }
    spdlog::info("Lock: {:X} {} in another game; done here", pObject->formID, acMessage.IsLocked ? "locked" : "unlocked");

    if (!pLock && acMessage.IsLocked)
    {
        pLock = pObject->CreateLock();
        if (!pLock)
        {
            spdlog::error("Failed to create lock for object form id {:X}", pObject->formID);
            return;
        }
    }

    pLock->lockLevel = acMessage.LockLevel;
    pLock->SetLock(acMessage.IsLocked);
    pObject->LockChange();
}

void ObjectService::OnScriptAnimationEvent(const ScriptAnimationEvent& acEvent) noexcept
{
    ScriptAnimationRequest request{};
    request.FormID = acEvent.FormID;
    request.Animation = acEvent.Animation;
    request.EventName = acEvent.EventName;

    m_transport.Send(request);
}

void ObjectService::OnNotifyScriptAnimation(const NotifyScriptAnimation& acMessage) noexcept
{
    if (acMessage.FormID == 0)
        return;

    auto* pForm = TESForm::GetById(acMessage.FormID);
    auto* pObject = Cast<TESObjectREFR>(pForm);

    if (!pObject)
    {
        spdlog::error("Failed to fetch notify script animation object, form id: {:X}", acMessage.FormID);
        return;
    }

    BSFixedString eventName(acMessage.EventName.c_str());
    if (acMessage.Animation == String{})
    {
        pObject->PlayAnimation(&eventName);
    }
    else
    {
        BSFixedString animation(acMessage.Animation.c_str());
        pObject->PlayAnimationAndWait(&animation, &eventName);
    }
}

BSTEventResult ObjectService::OnEvent(const TESActivateEvent* acEvent, const EventDispatcher<TESActivateEvent>* aDispatcher)
{
#if ENVIRONMENT_DEBUG
    auto view = m_world.view<ObjectComponent>();

    const auto cObjectEntity = Utils::FindById<ObjectComponent>(view, acEvent->object->formID);

    if (!cObjectEntity)
    {
        AddObjectComponent(acEvent->object);
    }
#endif

    return BSTEventResult::kOk;
}

namespace
{
// The kinds of reference a quest's scripts switch for the whole party: markers and other statics, activators (a siege's
// catapults), containers, doors, trees, plants and furniture.
// Actors, items, lights and temporary references are synced their own way, or not at all.
// SkyrimTogether.esp's references, the players' map markers, are each game's own.
// The same form in another game marks someone else, and moving one switches it off and on.
// DynDOLOD's are too: its scripts switch them by this player's distance, and each player generates a different file.
bool IsReferenceOf(const Mod* apPlugin, const uint32_t aFormId) noexcept
{
    if (!apPlugin || !apPlugin->IsLoaded())
        return false;
    if (apPlugin->IsLite())
        return (aFormId >> 24) == 0xFE && ((aFormId >> 12) & 0xFFF) == apPlugin->liteId;
    return (aFormId >> 24) == apPlugin->standardId;
}

bool IsOwnPluginReference(uint32_t aFormId) noexcept
{
    static const Mod* s_pMarkers = ModManager::Get()->GetByName("SkyrimTogether.esp");
    static const Mod* s_pLodPlugin = ModManager::Get()->GetByName("DynDOLOD.esp");
    static const Mod* s_pLodMaster = ModManager::Get()->GetByName("DynDOLOD.esm");
    return IsReferenceOf(s_pMarkers, aFormId) || IsReferenceOf(s_pLodPlugin, aFormId) || IsReferenceOf(s_pLodMaster, aFormId);
}

// A trigger box: an activator with a primitive shape, which the game fires when something walks into it.
// Its script plays its effect in that game only (a hall's collapse, a scene's start), sets its stage, and often switches the box off.
// Each game keeps its own, so every player still fires it on arrival; the stage it sets goes once per party.
bool IsTriggerVolume(const TESObjectREFR* apRef) noexcept
{
    return apRef && apRef->baseForm && static_cast<uint8_t>(apRef->baseForm->formType) == 24 && apRef->extraData.Contains(ExtraDataType::Primitive);
}

} // namespace

/**
 * Tell whether a reference is of a kind the party leader's scripts switch on and off for the whole party.
 *
 * @param apRef The reference.
 * @return True for markers and other statics, activators, containers, doors, trees, plants and furniture; false for a temporary reference, the mod's and DynDOLOD's own, and a trigger box.
 */
bool IsSharedSwitchKind(const TESObjectREFR* apRef) noexcept
{
    if (!apRef || !apRef->baseForm || apRef->IsTemporary() || IsOwnPluginReference(apRef->formID) || IsTriggerVolume(apRef))
        return false;
    switch (static_cast<uint8_t>(apRef->baseForm->formType))
    {
    case 24: // activator
    case 25: // talking activator
    case 28: // container
    case 29: // door
    case 34: // static, which the markers a quest's references hang from are
    case 36: // movable static
    case 38: // tree
    case 39: // flora
    case 40: // furniture
        return true;
    default: return false;
    }
}

namespace
{

// An actor reaches the leader's switches only through ObjectService::SwitchActor.
// So one arriving here was handed over by a plugin, and the game's own scripts never send one.
bool IsSwitchableActor(TESObjectREFR* apRef) noexcept
{
    return apRef && !apRef->IsTemporary() && apRef != PlayerCharacter::Get() && Cast<Actor>(apRef);
}

// A dead actor whose reference a master file holds (the game's own people, the DLCs', the patches') stays on.
// The game's body clean-up empties such a body later, and emptying a switched-off body crashes the game.
// Plugins keep the actors they place in plugins of their own, or spawn them, so their dead still go.
bool IsDeadMasterFileActor(TESObjectREFR* apRef) noexcept
{
    const Actor* pActor = Cast<Actor>(apRef);
    if (!pActor || !pActor->IsDead())
        return false;
    for (const Mod* pMod : ModManager::Get()->mods)
    {
        // Bit 0 of a file's header flags marks a master file.
        if (IsReferenceOf(pMod, apRef->formID))
            return (pMod->flags & 1) != 0;
    }
    return false;
}

// The game owns an actor while it loads or disposes of one, and disabling it then crashes.
// A rebuild of the actor would also undo the switch, so the switch waits for all of these.
bool IsSettledActor(TESObjectREFR* apRef) noexcept
{
    if (GameScreens::IsLoading() || apRef->IsStillLoading() || (!apRef->GetNiNode() && !apRef->IsDisabled()))
        return false;
    const ActorExtension* pExtension = Cast<Actor>(apRef)->GetExtension();
    return pExtension && pExtension->Reconciliation == ActorExtension::ReconciliationStage::None;
}

// How the leader's switches went here since the last line about them.
size_t s_enableSwitched = 0;
size_t s_enableAlreadySo = 0;
size_t s_enableLeftAlone = 0;

// At most one line per kind every 10 s, with how many switches went by since the last one.
bool LogDue(std::chrono::steady_clock::time_point& aNext) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < aNext)
        return false;
    aNext = cNow + std::chrono::seconds(10);
    return true;
}
} // namespace

/**
 * A reference was switched on or off in this game: send the leader's switch to the party, and let the leader's game announce an actor a member's script switched on.
 * Only the leader's game runs the party's quests (a member cannot start a siege), so only its switches are shared.
 * A member's own switches, including the ones it applies from the leader, stay its own.
 *
 * @param acEvent The reference, and whether it is on now.
 */
void ObjectService::OnReferenceEnableEvent(const ReferenceEnableEvent& acEvent) noexcept
{
    const auto& cParty = m_world.GetPartyService();
    if (!m_transport.IsConnected() || !cParty.IsInParty())
        return;

    auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(acEvent.FormId));
    if (!cParty.IsLeader())
    {
        if (acEvent.Enabled && IsSwitchableActor(pRef))
            m_world.GetCharacterService().SwitchedOnByOwnScript(acEvent.FormId);
        return;
    }
    if (IsSharedSwitchKind(pRef))
        m_enableChanges.emplace_back(acEvent.FormId, acEvent.Enabled);
}

bool ObjectService::ApplyReferenceEnable(uint32_t aFormId, bool aEnabled) noexcept
{
    auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(aFormId));
    if (!pRef)
        return false;
    // A switch an older leader sent, or one kept on the server from before, leaves a trigger box as it is here.
    if (IsTriggerVolume(pRef))
    {
        // Logged only when the leader's switch differs here: a join replay can hold hundreds of them.
        if (aEnabled == pRef->IsDisabled())
            spdlog::info("ReferenceEnable: trigger {:X} (base {:X}) left {} here; each game's trigger fires for its own player", pRef->formID, pRef->baseForm->formID,
                         pRef->IsDisabled() ? "off" : "on");
        ++s_enableLeftAlone;
        return true;
    }
    // The leader sends only these kinds; another plugin at the same id here is left alone.
    if ((!IsSharedSwitchKind(pRef) && !IsSwitchableActor(pRef)) || pRef->IsDeleted())
    {
        ++s_enableLeftAlone;
        return true;
    }
    // An actor the leader's game switched on follows its owner's life here, whether this game switches it now, later, or has it on already.
    if (aEnabled && IsSwitchableActor(pRef))
        m_world.GetCharacterService().FollowOwnersLife(aFormId);
    if (aEnabled == !pRef->IsDisabled())
    {
        ++s_enableAlreadySo;
        return true;
    }
    const bool cActor = IsSwitchableActor(pRef);
    if (cActor && !aEnabled && IsDeadMasterFileActor(pRef))
    {
        spdlog::info("ReferenceEnable: dead {:X} (base {:X}) left on here, as the game's body clean-up may still empty it", pRef->formID, pRef->baseForm->formID);
        ++s_enableLeftAlone;
        return true;
    }
    if (cActor && !IsSettledActor(pRef))
        return false;

    // A door, container, activator, furniture or actor that comes or goes is one a player can see missing.
    // Markers and statics switch by the hundred and are left out.
    const auto cType = static_cast<uint8_t>(pRef->baseForm->formType);
    if (cType == 24 || cType == 25 || cType == 28 || cType == 29 || cType == 40 || cActor)
        spdlog::info("ReferenceEnable: {:X} (base {:X}, form type {}) switched {} here, as the leader's game has it", pRef->formID, pRef->baseForm->formID, cType,
                     aEnabled ? "on" : "off");

    if (aEnabled)
        pRef->EnableImpl();
    else
        pRef->Disable();
    if (cActor && aEnabled)
        m_world.GetCharacterService().LeaderSwitchedOn(aFormId);

    // An actor's disable is only queued, so it has not landed yet.
    if (aEnabled == !pRef->IsDisabled() || cActor)
        ++s_enableSwitched;
    else
        spdlog::warn("ReferenceEnable: {:X} (base {:X}) did not take the leader's switch {}", pRef->formID, pRef->baseForm->formID, aEnabled ? "on" : "off");
    return true;
}

void ObjectService::SwitchActor(uint32_t aFormId, bool aEnabled) noexcept
{
    if (!m_transport.IsConnected() || !m_world.GetPartyService().IsLeader())
        return;

    // Every game leaves such a body on, so the server is not told either: it would stop syncing the body.
    if (!aEnabled && IsDeadMasterFileActor(Cast<TESObjectREFR>(TESForm::GetById(aFormId))))
    {
        spdlog::info("ReferenceEnable: dead {:X} not switched off for the party, as the game's body clean-up may still empty it", aFormId);
        return;
    }

    ReferenceEnableState state{};
    state.Enabled = aEnabled;
    if (!m_world.GetModSystem().GetServerModId(aFormId, state.Id.ModId, state.Id.BaseId))
    {
        spdlog::warn("ReferenceEnable: no server id for actor {:X}, so it was not switched", aFormId);
        return;
    }

    // Sent before the switch here: an actor switched on is announced by this game, and the server must know by then.
    RequestReferenceEnable request{};
    request.Changes.push_back(state);
    m_transport.Send(request);

    if (!ApplyReferenceEnable(aFormId, aEnabled))
        m_enableWaiting[aFormId] = aEnabled;
}

void ObjectService::OnNotifyReferenceEnable(const NotifyReferenceEnable& acMessage) noexcept
{
    size_t applied = 0;
    for (const auto& change : acMessage.Changes)
    {
        const uint32_t cFormId = m_world.GetModSystem().GetGameId(change.Id);
        if (!cFormId)
            continue;
        if (ApplyReferenceEnable(cFormId, change.Enabled))
        {
            ++applied;
            m_enableWaiting.erase(cFormId);
        }
        else
            m_enableWaiting[cFormId] = change.Enabled;
    }

    static std::chrono::steady_clock::time_point s_nextLog{};
    static size_t s_since = 0;
    s_since += acMessage.Changes.size();
    if (LogDue(s_nextLog))
    {
        spdlog::info("ReferenceEnable: {} reference(s) the leader's scripts switched (first {:X}:{:X} {}), {} applied here now, {} waiting for their cell; "
                     "since the last such line {} switched, {} already so, {} left alone",
                     s_since,
                     acMessage.Changes.empty() ? 0 : acMessage.Changes[0].Id.ModId, acMessage.Changes.empty() ? 0 : acMessage.Changes[0].Id.BaseId,
                     !acMessage.Changes.empty() && acMessage.Changes[0].Enabled ? "on" : "off", applied, m_enableWaiting.size(), s_enableSwitched, s_enableAlreadySo,
                     s_enableLeftAlone);
        s_since = 0;
        s_enableSwitched = 0;
        s_enableAlreadySo = 0;
        s_enableLeftAlone = 0;
    }
}

void ObjectService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    if (!m_enableChanges.empty())
    {
        // A script can switch a reference off and on again within a frame, over and over.
        // Only where it ended goes out, or every other game would redo each switch.
        RequestReferenceEnable request{};
        std::unordered_set<uint32_t> done;
        for (auto it = m_enableChanges.rbegin(); it != m_enableChanges.rend(); ++it)
        {
            ReferenceEnableState state{};
            if (done.insert(it->first).second && m_world.GetModSystem().GetServerModId(it->first, state.Id.ModId, state.Id.BaseId))
            {
                state.Enabled = it->second;
                request.Changes.push_back(state);
            }
        }
        m_enableChanges.clear();

        if (!request.Changes.empty())
        {
            static std::chrono::steady_clock::time_point s_nextLog{};
            static size_t s_since = 0;
            s_since += request.Changes.size();
            if (LogDue(s_nextLog))
            {
                spdlog::info("ReferenceEnable: {} reference(s) switched by this game's scripts sent to the party (first {:X}:{:X} {})", s_since, request.Changes[0].Id.ModId,
                             request.Changes[0].Id.BaseId, request.Changes[0].Enabled ? "on" : "off");
                s_since = 0;
            }
            m_transport.Send(request);
        }
    }

    // References whose cell was not loaded when the leader's switch came are tried again every 2 s.
    if (m_enableWaiting.empty())
        return;
    m_enableRetry -= acEvent.Delta;
    if (m_enableRetry > 0.0)
        return;
    m_enableRetry = 2.0;
    for (auto it = m_enableWaiting.begin(); it != m_enableWaiting.end();)
        it = ApplyReferenceEnable(it->first, it->second) ? m_enableWaiting.erase(it) : std::next(it);
}
