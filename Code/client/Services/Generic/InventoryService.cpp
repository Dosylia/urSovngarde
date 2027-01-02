#include <Services/InventoryService.h>
#include <Services/WeaponDrawRules.h>
#include <Helpers/Throttle.h>
#include <Services/Generic/NpcEquipmentCheck.h>
#include <Services/Generic/PlayerCopyWeapon.h>
#include <Copies/EpochMiss.h>
#include <Helpers/PerfScope.h>
#include <Copies/RecentModelChanges.h>
#include <ModCompat/BodyCoverItem.h>

#include <Messages/RequestObjectInventoryChanges.h>
#include <Messages/NotifyObjectInventoryChanges.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/RequestEquipmentChanges.h>
#include <Messages/NotifyEquipmentChanges.h>
#include <Messages/DrawWeaponRequest.h>
#include <Messages/NotifyDrawWeapon.h>
#include <Messages/CharacterSpawnRequest.h>

#include <Events/UpdateEvent.h>
#include <Events/InventoryChangeEvent.h>
#include <Events/EquipmentChangeEvent.h>

#include <World.h>
#include <Games/Skyrim/Interface/UI.h>
#include <PlayerCharacter.h>
#include <Forms/TESObjectCELL.h>
#include <Actor.h>
#include <Structs/ObjectData.h>
#include <Forms/TESWorldSpace.h>
#include <Games/TES.h>
#include <Games/Overrides.h>
#include <EquipManager.h>
#include <Games/ActorExtension.h>
#include <Forms/TESNPC.h>
#include <DefaultObjectManager.h>
#include <PlayerCharacter.h>
#include <Forms/MagicItem.h>
#include <Forms/TESObjectARMO.h>

namespace
{
// Defined with ApplyHandEquipment below: the record of what this side put in a remote player copy's hands.
void NoteHandItem(Actor* apActor, TESForm* apItem, bool aLeft, bool aEquipped) noexcept;
} // namespace

InventoryService::InventoryService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_updateConnection = m_dispatcher.sink<UpdateEvent>().connect<&InventoryService::OnUpdate>(this);
    m_inventoryConnection = m_dispatcher.sink<InventoryChangeEvent>().connect<&InventoryService::OnInventoryChangeEvent>(this);
    m_equipmentConnection = m_dispatcher.sink<EquipmentChangeEvent>().connect<&InventoryService::OnEquipmentChangeEvent>(this);
    m_inventoryChangeConnection = m_dispatcher.sink<NotifyInventoryChanges>().connect<&InventoryService::OnNotifyInventoryChanges>(this);
    m_equipmentChangeConnection = m_dispatcher.sink<NotifyEquipmentChanges>().connect<&InventoryService::OnNotifyEquipmentChanges>(this);
    m_drawWeaponConnection = m_dispatcher.sink<NotifyDrawWeapon>().connect<&PlayerCopyWeapon::OnNotify>();
    m_spawnConnection = m_dispatcher.sink<CharacterSpawnRequest>().connect<&PlayerCopyWeapon::OnSpawn>();
}

void InventoryService::OnUpdate(const UpdateEvent& acUpdateEvent) noexcept
{
    PerfScope perfScope("InventoryService::OnUpdate");

    RunWeaponStateUpdates();
    RunNakedNPCBugChecks();
    RunEquipmentSnapshotUpdates();
    NpcEquipmentCheck::Run(m_world, m_transport);
    PlayerCopyWeapon::Run(m_world, m_transport.IsConnected());
}

void InventoryService::OnInventoryChangeEvent(const InventoryChangeEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>();

    const auto cHolderEntity = Utils::FindById<FormIdComponent>(view, acEvent.FormId);

    if (!cHolderEntity)
        return;

    uint32_t serverId = 0;
    if (acEvent.OwnershipEpoch != 0)
    {
        const auto* pLocalComponent = m_world.try_get<LocalComponent>(*cHolderEntity);
        const auto* pRemoteComponent = m_world.try_get<RemoteComponent>(*cHolderEntity);
        const bool ownershipMatches = (pLocalComponent && pLocalComponent->Id == acEvent.ServerId && pLocalComponent->OwnershipEpoch == acEvent.OwnershipEpoch)
            || (pRemoteComponent && pRemoteComponent->Id == acEvent.ServerId && pRemoteComponent->OwnershipEpoch == acEvent.OwnershipEpoch);

        if (!ownershipMatches)
        {
            spdlog::debug("Discarded an inventory change for actor {:X} because ownership changed after it was queued (epoch {})", acEvent.ServerId, acEvent.OwnershipEpoch);
            return;
        }

        serverId = acEvent.ServerId;
    }
    else
    {
        if (Cast<Actor>(TESForm::GetById(acEvent.FormId)))
            return;

        const std::optional<uint32_t> serverIdRes = Utils::GetServerId(*cHolderEntity);
        if (!serverIdRes)
        {
            spdlog::warn(
                "Discarded inventory change for form {:X} because it has no server entity (item {:X}, count {})", acEvent.FormId, acEvent.Item.BaseId.BaseId, acEvent.Item.Count);
            return;
        }
        serverId = *serverIdRes;
    }

    RequestInventoryChanges request;
    request.ServerId = serverId;
    request.OwnershipEpoch = acEvent.OwnershipEpoch;
    request.Item = acEvent.Item;
    request.Drop = acEvent.Drop;
    request.UpdateClients = acEvent.UpdateClients;
    request.PickedUp = acEvent.PickedUp;

    m_transport.Send(request);

    spdlog::info("Sending item request, item: {:X}, count: {}, target object: {:X}, drop: {}", acEvent.Item.BaseId.BaseId, acEvent.Item.Count, acEvent.FormId, acEvent.Drop);
}

void InventoryService::OnEquipmentChangeEvent(const EquipmentChangeEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>();

    const auto cActorEntity = Utils::FindById<FormIdComponent>(view, acEvent.ActorId);

    if (!cActorEntity)
        return;

    const auto* pLocalComponent = m_world.try_get<LocalComponent>(*cActorEntity);
    if (acEvent.OwnershipEpoch == 0 || !pLocalComponent || pLocalComponent->Id != acEvent.ServerId || pLocalComponent->OwnershipEpoch != acEvent.OwnershipEpoch)
    {
        spdlog::debug("Discarded an equipment change for actor {:X} because ownership changed after it was queued (epoch {})", acEvent.ServerId, acEvent.OwnershipEpoch);
        return;
    }

    Actor* pActor = Cast<Actor>(TESForm::GetById(acEvent.ActorId));
    if (!pActor)
        return;

    auto& modSystem = World::Get().GetModSystem();

    RequestEquipmentChanges request;
    request.ServerId = acEvent.ServerId;
    request.OwnershipEpoch = acEvent.OwnershipEpoch;

    if (!modSystem.GetServerModId(acEvent.EquipSlotId, request.EquipSlotId))
        return;
    if (!modSystem.GetServerModId(acEvent.ItemId, request.ItemId))
        return;

    request.Count = acEvent.Count;
    request.Unequip = acEvent.Unequip;
    request.IsSpell = acEvent.IsSpell;
    request.IsShout = acEvent.IsShout;
    request.IsAmmo = acEvent.IsAmmo;
    request.CurrentInventory = pActor->GetEquipment();

    m_transport.Send(request);

    spdlog::info("Sending equipment request, item: {:X}, count: {}, target object: {:X}{}", acEvent.ItemId, acEvent.Count, acEvent.ActorId, acEvent.Unequip ? " (unequip)" : "");
    // The hook queues the change before the game makes it, and the equipment above is read a frame later.
    // An item taken off but worn by then, or put on but not worn, was undone through a path no hook sees: the first check sends what it wears.
    if (pActor->formID != 0x14)
    {
        const bool cUndone = !acEvent.IsSpell && !acEvent.IsShout && NpcEquipmentCheck::IsWorn(request.CurrentInventory, request.ItemId) == acEvent.Unequip;
        NpcEquipmentCheck::Note(pActor->formID, request.ServerId, request.OwnershipEpoch, request.CurrentInventory, cUndone);
    }
}

namespace
{
// True for this player's own follower, whose gear is what this game has.
// Another player's game dresses her in its own save's outfit and sends that as a re-equip; it is ignored here.
bool IsMyFollower(const Actor* apActor, const uint32_t aServerId, const char* apWhat) noexcept
{
    if (!apActor || !apActor->IsPlayerFollower())
        return false;
    static std::chrono::steady_clock::time_point s_nextNote{};
    const auto now = std::chrono::steady_clock::now();
    if (now >= s_nextNote)
    {
        s_nextNote = now + std::chrono::seconds(10);
        spdlog::info("Follower {:X} (server id {:X}): {} from another player not applied; she keeps her gear here", apActor->formID, aServerId, apWhat);
    }
    return true;
}
} // namespace

void InventoryService::OnNotifyInventoryChanges(const NotifyInventoryChanges& acMessage) noexcept
{
    if (acMessage.OwnershipEpoch != 0)
    {
        Actor* pActor = nullptr;

        auto remoteView = m_world.view<RemoteComponent, FormIdComponent>(entt::exclude<LocalComponent>);
        const auto remoteIt = std::find_if(remoteView.begin(), remoteView.end(), [remoteView, &acMessage](const entt::entity aEntity)
        {
            const auto& remoteComponent = remoteView.get<RemoteComponent>(aEntity);
            return remoteComponent.Id == acMessage.ServerId && remoteComponent.OwnershipEpoch == acMessage.OwnershipEpoch;
        });

        if (remoteIt != remoteView.end())
            pActor = Cast<Actor>(TESForm::GetById(remoteView.get<FormIdComponent>(*remoteIt).Id));
        else
        {
            auto localView = m_world.view<LocalComponent, FormIdComponent>();
            const auto localIt = std::find_if(localView.begin(), localView.end(), [localView, &acMessage](const entt::entity aEntity)
            {
                const auto& localComponent = localView.get<LocalComponent>(aEntity);
                return localComponent.Id == acMessage.ServerId && localComponent.OwnershipEpoch == acMessage.OwnershipEpoch;
            });

            if (localIt != localView.end())
                pActor = Cast<Actor>(TESForm::GetById(localView.get<FormIdComponent>(*localIt).Id));
        }

        // A character here under another epoch is a missed update, not an unknown character: report it.
        if (!pActor)
        {
            const auto cActorEntity = Utils::FindById<RemoteComponent>(remoteView, acMessage.ServerId);
            if (cActorEntity)
                ReportEpochMiss("an equipment change", acMessage.ServerId, acMessage.OwnershipEpoch, remoteView.get<RemoteComponent>(*cActorEntity).OwnershipEpoch);
        }

        if (!pActor)
        {
            spdlog::debug("Discarded an inventory update for actor {:X} because epoch {} is no longer current", acMessage.ServerId, acMessage.OwnershipEpoch);
            return;
        }
        if (IsMyFollower(pActor, acMessage.ServerId, "an inventory change"))
            return;
        // This game's own mod gives a copy its cover item and takes it away, so the owner's change of it would only undo that.
        if (pActor->GetExtension()->IsRemote() && BodyCoverItem::Is(TESForm::GetById(World::Get().GetModSystem().GetGameId(acMessage.Item.BaseId))))
            return;

        ScopedInventoryOverride _;

        if (acMessage.Drop)
            pActor->DropOrPickUpObject(acMessage.Item, nullptr, nullptr);
        else
            pActor->AddOrRemoveItem(acMessage.Item, false, acMessage.PickedUp);

        return;
    }

    TESObjectREFR* pObject = Utils::GetByServerId<TESObjectREFR>(acMessage.ServerId);
    if (!pObject)
        return;

    ScopedInventoryOverride _;
    pObject->AddOrRemoveItem(acMessage.Item);
}

/**
 * Put on, or take off, the one item an equipment change names, on the character it is about.
 *
 * @param apActor The character; it has an AI process, which the game's equip code reads.
 * @param acChange The change, with its item.
 */
static void ApplyItemChange(Actor* apActor, const NotifyEquipmentChanges& acChange) noexcept
{
    auto& modSystem = World::Get().GetModSystem();

    spdlog::info("Equipment sync: remote actor {:X} {} {:X}:{:X} (spell: {}, shout: {}, slot {:X}:{:X})", apActor->formID, acChange.Unequip ? "unequips" : "equips", acChange.ItemId.ModId, acChange.ItemId.BaseId, acChange.IsSpell, acChange.IsShout, acChange.EquipSlotId.ModId, acChange.EquipSlotId.BaseId);

    uint32_t itemId = modSystem.GetGameId(acChange.ItemId);
    TESForm* pItem = TESForm::GetById(itemId);

    if (!pItem)
    {
        spdlog::error("Could not find inventory item {:X}:{:X}", acChange.ItemId.ModId, acChange.ItemId.BaseId);
        return;
    }

    uint32_t equipSlotId = modSystem.GetGameId(acChange.EquipSlotId);
    TESForm* pEquipSlot = TESForm::GetById(equipSlotId);

    uint32_t slotId = 0;
    if (pEquipSlot == DefaultObjectManager::Get().rightEquipSlot)
        slotId = 1;

    auto* pEquipManager = EquipManager::Get();

    if (acChange.IsSpell)
    {
        if (acChange.Unequip)
            pEquipManager->UnEquipSpell(apActor, pItem, slotId);
        else
            pEquipManager->EquipSpell(apActor, pItem, slotId);

        return;
    }
    else if (acChange.IsShout)
    {
        if (acChange.Unequip)
            pEquipManager->UnEquipShout(apActor, pItem);
        else
            pEquipManager->EquipShout(apActor, pItem);

        return;
    }

    // TODO: ExtraData necessary? probably
    if (acChange.Unequip)
    {
        pEquipManager->UnEquip(apActor, pItem, nullptr, acChange.Count, pEquipSlot, false, true, false, false, nullptr);
        NoteHandItem(apActor, pItem, pEquipSlot == DefaultObjectManager::Get().leftEquipSlot, false);
    }
    else
    {
        // A weapon already in that hand is not equipped again.
        // Re-equipping it empties the copy's hand while the game still reports it equipped (`live-equip-twice`).
        if (pItem->formType != FormType::Armor)
        {
            const uint32_t hand = pEquipSlot == DefaultObjectManager::Get().leftEquipSlot ? 0 : 1;
            if (apActor->GetEquippedWeapon(hand) == pItem)
            {
                spdlog::info("Equipment sync: remote actor {:X} already holds {:X} in the {} hand; equip skipped", apActor->formID, pItem->formID, hand == 0 ? "left" : "right");
                return;
            }
        }

        // Unequip all armor first, since the game won't auto unequip armor
        Inventory wornArmor{};
        if (pItem->formType == FormType::Armor)
        {
            if (!NpcEquipmentCheck::GiveIfMissing(apActor, pItem))
                spdlog::warn("Equipment sync: remote actor {:X} could not be given {:X}, which its owner put on", apActor->formID, pItem->formID);
            wornArmor = apActor->GetWornArmor();
            for (const auto& armor : wornArmor.Entries)
            {
                uint32_t armorId = modSystem.GetGameId(armor.BaseId);
                TESForm* pArmor = TESForm::GetById(armorId);
                if (pArmor)
                    pEquipManager->UnEquip(apActor, pArmor, nullptr, 1, pEquipSlot, false, true, false, false, nullptr);
            }
        }

        pEquipManager->Equip(apActor, pItem, nullptr, acChange.Count, pEquipSlot, false, true, false, false);
        NoteHandItem(apActor, pItem, pEquipSlot == DefaultObjectManager::Get().leftEquipSlot, true);

        // The owner's game took off what the new armor replaces without a change of its own, so that piece stays off here.
        // Put back on, it would take its slot back: a shield or helmet changed for another would show the old one.
        // Only when the copy has the new piece: an equip of one it lacks does nothing, and the slot would stay empty.
        const auto* pNewArmor = apActor->GetItemCountInInventory(pItem) > 0 ? Cast<TESObjectARMO>(pItem) : nullptr;
        for (const auto& armor : wornArmor.Entries)
        {
            uint32_t armorId = modSystem.GetGameId(armor.BaseId);
            TESForm* pArmor = TESForm::GetById(armorId);
            const auto* pOldArmor = Cast<TESObjectARMO>(pArmor);
            if (pNewArmor && pOldArmor && pOldArmor != pNewArmor && (pOldArmor->slotType & pNewArmor->slotType) != 0)
                continue;
            if (pArmor)
                pEquipManager->Equip(apActor, pArmor, nullptr, 1, pEquipSlot, false, true, false, false);
        }
    }
}

/**
 * Tell whether an equipment change put something where a shield goes: a weapon, a torch or a spell in the left hand, or a weapon held in both.
 *
 * @param acChange The change.
 * @return True when it did.
 */
static bool FillsLeftHand(const NotifyEquipmentChanges& acChange) noexcept
{
    const auto& modSystem = World::Get().GetModSystem();
    TESForm* pItem = acChange.ItemId ? TESForm::GetById(modSystem.GetGameId(acChange.ItemId)) : nullptr;
    if (!pItem || acChange.Unequip || acChange.IsShout || pItem->formType == FormType::Armor)
        return false;
    // A torch goes in the left hand whatever slot its message names.
    if (pItem->formType == FormType::Light)
        return true;
    const auto& defaultObjects = DefaultObjectManager::Get();
    const bool cLeftSlot = TESForm::GetById(modSystem.GetGameId(acChange.EquipSlotId)) == defaultObjects.leftEquipSlot;
    return cLeftSlot || EquipManager::FillsBothHands(pItem);
}

/**
 * Make a character another game runs wear what its owner's game says: the one item that changed, or its hands for a message without one, then the shield.
 *
 * @param acMessage The change, with the owner's list of worn items.
 */
void InventoryService::OnNotifyEquipmentChanges(const NotifyEquipmentChanges& acMessage) noexcept
{
    auto view = m_world.view<RemoteComponent, FormIdComponent>(entt::exclude<LocalComponent>);
    const auto it = std::find_if(view.begin(), view.end(), [view, &acMessage](const entt::entity aEntity)
    {
        const auto& remoteComponent = view.get<RemoteComponent>(aEntity);
        return remoteComponent.Id == acMessage.ServerId && remoteComponent.OwnershipEpoch == acMessage.OwnershipEpoch;
    });
    if (it == view.end())
    {
        spdlog::debug("Discarded an equipment update for actor {:X} because epoch {} is no longer current", acMessage.ServerId, acMessage.OwnershipEpoch);
        return;
    }

    Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(*it).Id));
    if (!pActor)
        return;
    if (IsMyFollower(pActor, acMessage.ServerId, "an equipment change"))
        return;

    // The game's equip code reads the actor's AI process, and an actor not loaded here has none.
    // What it wears comes with its next assignment.
    if (!pActor->HasLoadedProcess())
    {
        spdlog::info("Equipment sync: remote actor {:X} has no AI process here; change not applied", pActor->formID);
        return;
    }

    // No item: an equipment snapshot (see RunEquipmentSnapshotUpdates).
    const bool cIsSnapshot = !acMessage.ItemId;
    const bool cIsCopy = pActor->GetExtension()->IsRemote();
    if (!cIsSnapshot)
        ApplyItemChange(pActor, acMessage);
    else if (cIsCopy)
        ApplyHandEquipment(pActor, acMessage.CurrentInventory);

    // The owner's game can have put its shield away or taken it up without a change of its own, as for a torch before the server knew the NPC.
    if (cIsCopy)
        NpcEquipmentCheck::ApplyShield(pActor, acMessage.CurrentInventory, !FillsLeftHand(acMessage));
}

/**
 * Twice a second: tell the server of each character of this game whose weapon came out or was put away.
 * Told too is a draw or a sheathe that came to nothing, as in a stagger: the server took the action at its word (WeaponDrawRules::HasDrawFailed).
 */
void InventoryService::RunWeaponStateUpdates() noexcept
{
    if (!m_transport.IsConnected())
        return;

    static Throttle s_sendThrottle(500ms);
    if (!s_sendThrottle.TakeTurn())
        return;

    // A paused game holds a draw or a sheathe where it is: its time starts again once the game runs.
    static std::chrono::steady_clock::time_point s_lastPaused{};
    const auto cNow = std::chrono::steady_clock::now();
    if (UI::IsGamePaused())
        s_lastPaused = cNow;

    auto view = m_world.view<FormIdComponent, LocalComponent>();

    for (auto entity : view)
    {
        const auto& formIdComponent = view.get<FormIdComponent>(entity);
        Actor* const pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        // Gone from the game, for instance in a load, before discovery has noticed.
        if (!pActor)
            continue;
        auto& localComponent = view.get<LocalComponent>(entity);

        bool isWeaponDrawn = pActor->actorState.IsWeaponDrawn();
        const auto cSinceAction = std::chrono::duration_cast<std::chrono::milliseconds>(cNow - std::max(localComponent.LastDrawActionAt, s_lastPaused)).count();
        const bool cFailed = WeaponDrawRules::HasDrawFailed(static_cast<uint32_t>(pActor->actorState.GetWeaponState()), localComponent.DrawnByLastAction,
                                                            static_cast<uint64_t>(cSinceAction));
        if (cFailed)
            spdlog::info("Weapon of {:X}: its last {} came to nothing; the server is told its weapon is {}", formIdComponent.Id, isWeaponDrawn ? "sheathe" : "draw",
                         isWeaponDrawn ? "out" : "away");
        if (isWeaponDrawn != localComponent.IsWeaponDrawn || cFailed)
        {
            localComponent.IsWeaponDrawn = isWeaponDrawn;
            localComponent.DrawnByLastAction.reset();

            DrawWeaponRequest request;
            request.Id = localComponent.Id;
            request.IsWeaponDrawn = isWeaponDrawn;

            m_transport.Send(request);
        }
    }
}

void InventoryService::RunNakedNPCBugChecks() noexcept
{
    if (!m_transport.IsConnected())
        return;

    // How many times this has tried to dress each actor. See the give-up below.
    static TiltedPhoques::Map<uint32_t, uint32_t> s_resets;

    static Throttle s_sendThrottle(1000ms);
    if (!s_sendThrottle.TakeTurn())
        return;

    auto view = m_world.view<FormIdComponent>();

    for (auto entity : view)
    {
        const auto& formIdComponent = view.get<FormIdComponent>(entity);
        Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor)
            continue;

        const ActorExtension* pExtension = pActor->GetExtension();
        if (!pExtension || pExtension->IsPlayer())
            continue;

        if (pActor->IsDead())
            continue;

        if (pActor->IsWearingBodyPiece())
        {
            s_resets.erase(pActor->formID);
            continue;
        }

        if (!pActor->ShouldWearBodyPiece())
            continue;

        // Give up on an actor this cannot dress.
        // Each ResetInventory emits equip and unequip events that the other players replay as actions.
        // If IsWearingBodyPiece never turns true (a mod-managed outfit, say), a reset every second would flood their queue.
        // After three tries the actor is left dressed as it is.
        constexpr uint32_t cMaxResets = 3;
        auto& resets = s_resets[pActor->formID];
        if (resets >= cMaxResets)
            continue;

        // Don't broadcast changes, it'll just make things messier.
        // If all clients have this problem, they'll all fix it individually.
        ScopedEquipOverride seo;
        ScopedInventoryOverride sio;

        RecentModelChanges::Note(pActor, RecentModelChanges::Kind::ItemsChanged);
        // A copy loses what its owner gave it: the reset puts the items it starts with in their place.
        spdlog::info("NakedCheck: {} {:X} wears nothing on its body; its starting items are given back (try {} of {})", pExtension->IsRemote() ? "copy" : "own NPC", pActor->formID,
                     resets + 1, cMaxResets);
        pActor->ResetInventory(false);

        if (++resets == cMaxResets)
        {
            const auto* pBase = Cast<TESNPC>(pActor->baseForm);
            spdlog::warn("Naked NPC check gave up on actor {:X} ({}) after {} resets; it never reported a body piece, and retrying floods the other players with equip actions", pActor->formID,
                         pBase && pBase->fullName.value.AsAscii() ? pBase->fullName.value.AsAscii() : "?", cMaxResets);
        }
    }

    // Forget every count once the map grows, so a cell revisit starts fresh.
    if (s_resets.size() > 256)
        s_resets.clear();
}

void InventoryService::RunEquipmentSnapshotUpdates() noexcept
{
    if (!m_transport.IsConnected())
        return;

    static Throttle s_sendThrottle(1000ms);
    if (!s_sendThrottle.TakeTurn())
        return;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    auto view = m_world.view<FormIdComponent, LocalComponent>();
    const auto cPlayerEntity = Utils::FindById<FormIdComponent>(view, 0x14);
    if (!cPlayerEntity)
        return;

    const uint32_t serverId = view.get<LocalComponent>(*cPlayerEntity).Id;
    const uint32_t ownershipEpoch = view.get<LocalComponent>(*cPlayerEntity).OwnershipEpoch;

    Inventory equipment;
    {
        // Measured: reads the whole inventory to keep the worn entries. The perf line reports it per 30 s.
        PerfCounterScope perfScope(PerfCounter::kEquipmentSnapshot);
        equipment = pPlayer->GetEquipment();
    }

    // Compare only what is worn where: charges and similar extra data change constantly in combat.
    if (serverId == m_lastSnapshotServerId && NpcEquipmentCheck::HasSameWornItems(equipment, m_lastEquipmentSnapshot))
        return;

    RequestEquipmentChanges request;
    request.ServerId = serverId;
    // Required: the server silently drops an equipment change whose epoch does not match the owner's.
    // This snapshot reconciles changes missed while a player was out of range, where equipment does not travel.
    request.OwnershipEpoch = ownershipEpoch;
    request.CurrentInventory = equipment;

    m_transport.Send(request);

    m_lastSnapshotServerId = serverId;
    m_lastEquipmentSnapshot = std::move(equipment);
}

namespace
{
struct HandItem
{
    TESForm* pForm;
    bool Left;
};

bool ContainsHandItem(const Vector<HandItem>& acItems, TESForm* apForm, bool aLeft) noexcept
{
    return std::any_of(acItems.begin(), acItems.end(), [apForm, aLeft](const HandItem& aItem) { return aItem.pForm == apForm && aItem.Left == aLeft; });
}

// What this side has put in each remote player copy's hands since it appeared, by form id.
// The worn flags cannot stand in: SetInventory equips before the copy has its 3D, so they say "held" while the hands stay empty.
TiltedPhoques::Map<uint32_t, Vector<HandItem>> s_handsApplied;

void NoteHandItem(Actor* apActor, TESForm* apItem, bool aLeft, bool aEquipped) noexcept
{
    constexpr uint8_t cLightFormType = 31;
    if (!apActor || !apItem || (apItem->formType != FormType::Weapon && static_cast<uint8_t>(apItem->formType) != cLightFormType))
        return;
    Vector<HandItem>& held = s_handsApplied[apActor->formID];
    held.erase(std::remove_if(held.begin(), held.end(), [apItem, aLeft](const HandItem& aItem) { return aItem.pForm == apItem && aItem.Left == aLeft; }), held.end());
    if (aEquipped)
        held.push_back({apItem, aLeft});
}
} // namespace

/**
 * Makes a remote actor's hand items (weapons, torches, spells) match an equipment snapshot.
 *
 * @param apActor The remote actor.
 * @param acEquipment The equipment its owner has it wearing.
 * @param aArrival True for a copy just made, whose hands are empty.
 */
void InventoryService::ApplyHandEquipment(Actor* apActor, const Inventory& acEquipment, bool aArrival) noexcept
{
    constexpr uint8_t cLightFormType = 31;

    auto& modSystem = World::Get().GetModSystem();
    auto* pEquipManager = EquipManager::Get();
    auto& defaultObjects = DefaultObjectManager::Get();

    const auto collectHandItems = [&modSystem](const Inventory& acInventory)
    {
        Vector<HandItem> items;
        for (const auto& entry : acInventory.Entries)
        {
            if (!entry.IsWorn())
                continue;

            TESForm* pForm = TESForm::GetById(modSystem.GetGameId(entry.BaseId));
            if (!pForm || (pForm->formType != FormType::Weapon && static_cast<uint8_t>(pForm->formType) != cLightFormType))
                continue;

            if (entry.ExtraWorn)
                items.push_back({pForm, false});
            if (entry.ExtraWornLeft)
                items.push_back({pForm, true});
        }
        return items;
    };

    const auto containsItem = [](const Vector<HandItem>& acItems, const HandItem& acItem)
    { return std::any_of(acItems.begin(), acItems.end(), [&acItem](const HandItem& aItem) { return aItem.pForm == acItem.pForm && aItem.Left == acItem.Left; }); };

    const Vector<HandItem> desiredItems = collectHandItems(acEquipment);
    Vector<HandItem>& heldItems = s_handsApplied[apActor->formID];
    if (aArrival)
        heldItems.clear(); // a fresh copy: SetInventory set the worn flags, the hands are empty
    // A hand the removal watch emptied no longer holds what we put there: it is put there again below while its owner still holds it.
    for (const auto& [pForm, cLeft] : TESObjectREFR::TakeEmptiedHands(apActor->formID))
        NoteHandItem(apActor, pForm, cLeft, false);
    const Vector<HandItem> flaggedItems = collectHandItems(apActor->GetEquipment());
    spdlog::info("Equipment sync: remote actor {:X} hands {}: {} hand items wanted ({} worn entries in all), {} put there by us, {} flagged worn, left spell {}, right spell {}", apActor->formID,
                 aArrival ? "on arrival" : "on snapshot", desiredItems.size(), acEquipment.Entries.size(), heldItems.size(), flaggedItems.size(),
                 acEquipment.CurrentMagicEquipment.LeftHandSpell ? "yes" : "no", acEquipment.CurrentMagicEquipment.RightHandSpell ? "yes" : "no");

    // Off: what we put there and what the container flags as worn, when the owner no longer holds it.
    Vector<HandItem> toUnequip = heldItems;
    for (const auto& item : flaggedItems)
        if (!ContainsHandItem(toUnequip, item.pForm, item.Left))
            toUnequip.push_back(item);
    for (const auto& item : toUnequip)
    {
        if (containsItem(desiredItems, item))
            continue;
        spdlog::info("Equipment sync: remote actor {:X} unequips {:X} ({} hand)", apActor->formID, item.pForm->formID, item.Left ? "left" : "right");
        pEquipManager->UnEquip(apActor, item.pForm, nullptr, 1, item.Left ? defaultObjects.leftEquipSlot : defaultObjects.rightEquipSlot, false, true, false, false, nullptr);
        NoteHandItem(apActor, item.pForm, item.Left, false);
    }

    // On: what the owner holds that we have not put there ourselves. A worn flag alone does not count.
    for (const auto& item : desiredItems)
    {
        if (ContainsHandItem(heldItems, item.pForm, item.Left))
            continue;
        // Already in that hand, put there since: equipping it again would empty the hand (`live-equip-twice`).
        if (apActor->GetEquippedWeapon(item.Left ? 0 : 1) == item.pForm)
        {
            NoteHandItem(apActor, item.pForm, item.Left, true);
            continue;
        }
        if (!NpcEquipmentCheck::GiveIfMissing(apActor, item.pForm))
            continue;
        TESForm* pSlot = EquipManager::HandSlot(item.pForm, item.Left);
        spdlog::info("Equipment sync: remote actor {:X} equips {:X} ({} hand{})", apActor->formID, item.pForm->formID, item.Left ? "left" : "right",
                     pSlot != defaultObjects.leftEquipSlot && pSlot != defaultObjects.rightEquipSlot ? ", both hands" : "");
        pEquipManager->Equip(apActor, item.pForm, nullptr, 1, pSlot, false, true, false, false);
        NoteHandItem(apActor, item.pForm, item.Left, true);
    }

    const auto syncSpell = [&](const GameId& acDesiredSpell, uint32_t aHand)
    {
        TESForm* pDesired = acDesiredSpell ? TESForm::GetById(modSystem.GetGameId(acDesiredSpell)) : nullptr;
        TESForm* pCurrent = apActor->magicItems[aHand];
        if (pDesired == pCurrent)
            return;

        spdlog::info("Equipment sync: remote actor {:X} {} hand spell {:X} -> {:X}", apActor->formID, aHand == 0 ? "left" : "right", pCurrent ? pCurrent->formID : 0, pDesired ? pDesired->formID : 0);

        if (pDesired)
            pEquipManager->EquipSpell(apActor, pDesired, aHand);
        else
            pEquipManager->UnEquipSpell(apActor, pCurrent, aHand);
    };

    syncSpell(acEquipment.CurrentMagicEquipment.LeftHandSpell, 0);
    syncSpell(acEquipment.CurrentMagicEquipment.RightHandSpell, 1);
}
