#include <Services/CharacterService.h>
#include <Services/PresenceService.h>
#include <Services/PlayerService.h>
#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/CharacterSpawnedEvent.h>
#include <Events/CharacterExteriorCellChangeEvent.h>
#include <Events/CharacterInteriorCellChangeEvent.h>
#include <Events/PlayerEnterWorldEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/CharacterRemoveEvent.h>
#include <Events/OwnershipTransferEvent.h>

#include <Game/OwnerView.h>

#include <Messages/ClashRequest.h>
#include <Messages/NotifyClash.h>
#include <Messages/ArrowNockedRequest.h>
#include <Messages/NotifyArrowNocked.h>
#include <Messages/AssignCharacterRequest.h>
#include <Messages/AssignCharacterResponse.h>
#include <Messages/ServerReferencesMoveRequest.h>
#include <Messages/ClientReferencesMoveRequest.h>
#include <Messages/CharacterSpawnRequest.h>
#include <Messages/RequestFactionsChanges.h>
#include <Messages/NotifyFactionsChanges.h>
#include <Messages/NotifyRemoveCharacter.h>
#include <Messages/NotifyReferenceEnable.h>
#include <Messages/RequestOwnershipTransfer.h>
#include <Messages/NotifyOwnershipTransfer.h>
#include <Messages/RequestOwnershipClaim.h>
#include <Messages/RequestFollowerState.h>
#include <Messages/MountRequest.h>
#include <Messages/NotifyMount.h>
#include <Messages/NewPackageRequest.h>
#include <Messages/NotifyNewPackage.h>
#include <Messages/RequestRespawn.h>
#include <Messages/NotifyRespawn.h>
#include <Messages/SyncExperienceRequest.h>
#include <Messages/NotifySyncExperience.h>
#include <Messages/DialogueRequest.h>
#include <Messages/NotifyDialogue.h>
#include <Messages/SubtitleRequest.h>
#include <Messages/NotifySubtitle.h>
#include <Messages/NotifyActorTeleport.h>
#include <Messages/RequestActionEvents.h>
#include <Messages/NotifyActionEvents.h>
#include <MovementPacker.h>
#include <WeaponDrawEvents.h>

#include <Setting.h>
namespace
{
Console::Setting bEnableXpSync{"Gameplay:bEnableXpSync", "Syncs combat XP within the party", true};
}

CharacterService::CharacterService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&CharacterService::OnUpdate>(this))
    , m_interiorCellChangeEventConnection(aDispatcher.sink<CharacterInteriorCellChangeEvent>().connect<&CharacterService::OnCharacterInteriorCellChange>(this))
    , m_exteriorCellChangeEventConnection(aDispatcher.sink<CharacterExteriorCellChangeEvent>().connect<&CharacterService::OnCharacterExteriorCellChange>(this))
    , m_characterAssignRequestConnection(aDispatcher.sink<PacketEvent<AssignCharacterRequest>>().connect<&CharacterService::OnAssignCharacterRequest>(this))
    , m_transferOwnershipConnection(aDispatcher.sink<PacketEvent<RequestOwnershipTransfer>>().connect<&CharacterService::OnOwnershipTransferRequest>(this))
    , m_ownershipTransferEventConnection(aDispatcher.sink<OwnershipTransferEvent>().connect<&CharacterService::OnOwnershipTransferEvent>(this))
    , m_claimOwnershipConnection(aDispatcher.sink<PacketEvent<RequestOwnershipClaim>>().connect<&CharacterService::OnOwnershipClaimRequest>(this))
    , m_followerStateConnection(aDispatcher.sink<PacketEvent<RequestFollowerState>>().connect<&CharacterService::OnFollowerStateRequest>(this))
    , m_removeCharacterConnection(aDispatcher.sink<CharacterRemoveEvent>().connect<&CharacterService::OnCharacterRemoveEvent>(this))
    , m_characterSpawnedConnection(aDispatcher.sink<CharacterSpawnedEvent>().connect<&CharacterService::OnCharacterSpawned>(this))
    , m_referenceMovementSnapshotConnection(aDispatcher.sink<PacketEvent<ClientReferencesMoveRequest>>().connect<&CharacterService::OnReferencesMoveRequest>(this))
    , m_factionsChangesConnection(aDispatcher.sink<PacketEvent<RequestFactionsChanges>>().connect<&CharacterService::OnFactionsChanges>(this))
    , m_mountConnection(aDispatcher.sink<PacketEvent<MountRequest>>().connect<&CharacterService::OnMountRequest>(this))
    , m_newPackageConnection(aDispatcher.sink<PacketEvent<NewPackageRequest>>().connect<&CharacterService::OnNewPackageRequest>(this))
    , m_requestRespawnConnection(aDispatcher.sink<PacketEvent<RequestRespawn>>().connect<&CharacterService::OnRequestRespawn>(this))
    , m_clashConnection(aDispatcher.sink<PacketEvent<ClashRequest>>().connect<&CharacterService::OnClashRequest>(this))
    , m_arrowNockedConnection(aDispatcher.sink<PacketEvent<ArrowNockedRequest>>().connect<&CharacterService::OnArrowNockedRequest>(this))
    , m_syncExperienceConnection(aDispatcher.sink<PacketEvent<SyncExperienceRequest>>().connect<&CharacterService::OnSyncExperienceRequest>(this))
    , m_dialogueConnection(aDispatcher.sink<PacketEvent<DialogueRequest>>().connect<&CharacterService::OnDialogueRequest>(this))
    , m_subtitleConnection(aDispatcher.sink<PacketEvent<SubtitleRequest>>().connect<&CharacterService::OnSubtitleRequest>(this))
    , m_actionEventsConnection(aDispatcher.sink<PacketEvent<RequestActionEvents>>().connect<&CharacterService::OnActionEventsRequest>(this))
{
}

namespace
{
// The player whose follower this is, while that player is connected; 0 otherwise.
uint32_t ConnectedFollowerPlayer(World& aWorld, const OwnerComponent& acOwner) noexcept
{
    return acOwner.FollowerOfPlayerId && aWorld.GetPlayerManager().GetById(acOwner.FollowerOfPlayerId) ? acOwner.FollowerOfPlayerId : 0;
}

// Other games show a living follower on a copy, so nothing moves their own reference of her.
bool IsLivingFollower(World& aWorld, const entt::entity aEntity) noexcept
{
    const auto* pOwner = aWorld.try_get<OwnerComponent>(aEntity);
    const auto* pCharacter = aWorld.try_get<CharacterComponent>(aEntity);
    return pOwner && pCharacter && !pCharacter->IsDead() && ConnectedFollowerPlayer(aWorld, *pOwner);
}

/**
 * Forget the actions kept for an actor that went through a load door or was teleported.
 * Its game draws it afresh there, standing: replayed on a copy, the old actions would put it back on the chair it left, with no chair there.
 * The game that then takes the copy over has an NPC whose AI cannot move it, and the scenes it plays in never end.
 *
 * @param aWorld The server's world.
 * @param aEntity The actor.
 * @param acBefore The place it left.
 * @param acNow The place it is in.
 */
void ForgetActionsOfPlaceLeft(World& aWorld, const entt::entity aEntity, const CellIdComponent& acBefore, const CellIdComponent& acNow) noexcept
{
    if (!acBefore.IsApartFrom(acNow))
        return;

    auto* pAnimation = aWorld.try_get<AnimationComponent>(aEntity);
    if (!pAnimation || pAnimation->ActionsReplayCache.GetActions().empty())
        return;

    spdlog::info("Actor {:X} went to another place: the {} actions kept for its copies are forgotten", World::ToInteger(aEntity), pAnimation->ActionsReplayCache.GetActions().size());
    pAnimation->ActionsReplayCache.Clear();
}
} // namespace

void CharacterService::Serialize(World& aRegistry, entt::entity aEntity, CharacterSpawnRequest* apSpawnRequest) noexcept
{
    const auto& characterComponent = aRegistry.get<CharacterComponent>(aEntity);

    apSpawnRequest->ServerId = World::ToInteger(aEntity);
    apSpawnRequest->AppearanceBuffer = characterComponent.SaveBuffer;
    apSpawnRequest->ChangeFlags = characterComponent.ChangeFlags;
    apSpawnRequest->FaceTints = characterComponent.FaceTints;
    apSpawnRequest->FactionsContent = characterComponent.FactionsContent;
    apSpawnRequest->IsDead = characterComponent.IsDead();
    apSpawnRequest->RevivedSinceDeath = characterComponent.IsRevivedSinceDeath();
    apSpawnRequest->IsPlayer = characterComponent.IsPlayer();
    apSpawnRequest->IsWeaponDrawn = characterComponent.IsWeaponDrawn();
    apSpawnRequest->IsPlayerSummon = characterComponent.IsPlayerSummon();
    apSpawnRequest->IsDragon = characterComponent.IsDragon();
    apSpawnRequest->PlayerId = characterComponent.PlayerId;

    const auto* pOwnerComponent = aRegistry.try_get<OwnerComponent>(aEntity);
    if (pOwnerComponent)
    {
        apSpawnRequest->OwnershipEpoch = pOwnerComponent->OwnershipEpoch;
        apSpawnRequest->FollowerOfPlayerId = ConnectedFollowerPlayer(aRegistry, *pOwnerComponent);
    }

    const auto* pFormIdComponent = aRegistry.try_get<FormIdComponent>(aEntity);
    if (pFormIdComponent)
    {
        apSpawnRequest->FormId = pFormIdComponent->Id;
    }

    const auto* pInventoryComponent = aRegistry.try_get<InventoryComponent>(aEntity);
    if (pInventoryComponent)
    {
        apSpawnRequest->InventoryContent = pInventoryComponent->Content;
    }

    const auto* pActorValuesComponent = aRegistry.try_get<ActorValuesComponent>(aEntity);
    if (pActorValuesComponent)
    {
        apSpawnRequest->InitialActorValues = pActorValuesComponent->CurrentActorValues;
    }

    if (characterComponent.BaseId)
    {
        apSpawnRequest->BaseId = characterComponent.BaseId.Id;
    }

    if (characterComponent.LeveledNpcPickId)
    {
        apSpawnRequest->LeveledNpcPickId = characterComponent.LeveledNpcPickId.Id;
    }

    apSpawnRequest->QuestAlias = characterComponent.QuestAlias;
    apSpawnRequest->MadeByPlayerId = characterComponent.QuestAliasMadeBy;

    const auto* pMovementComponent = aRegistry.try_get<MovementComponent>(aEntity);
    if (pMovementComponent)
    {
        apSpawnRequest->Position = pMovementComponent->Position;
        apSpawnRequest->Rotation.x = pMovementComponent->Rotation.x;
        apSpawnRequest->Rotation.y = pMovementComponent->Rotation.z;
    }

    const auto* pCellIdComponent = aRegistry.try_get<CellIdComponent>(aEntity);
    if (pCellIdComponent)
    {
        apSpawnRequest->CellId = pCellIdComponent->Cell;
    }

    auto& animationComponent = aRegistry.get<AnimationComponent>(aEntity);
    apSpawnRequest->ActionsToReplay = animationComponent.ActionsReplayCache.FormRefinedReplayChain();
}

// Every two seconds, an actor whose owner is out of range or silent, and does not report it loaded, goes to another player.
// The next owner is first a game that reports the actor loaded, then one whose range takes it in (PresenceService::NextOwners).
// Silent means no movement snapshot for a while, as in a paused game; a silent player is never a candidate.
// Two sweeps in a row are needed, so a player crossing a cell edge does not bounce actors back and forth.
// Players' characters, summons and dead actors stay where they are, and so does a dragon flying in a silent owner's game.
void CharacterService::HandOffAbandonedActors() const noexcept
{
    static std::chrono::steady_clock::time_point s_nextSweep;
    static TiltedPhoques::Map<uint32_t, uint32_t> s_outOfRangeSweeps; // entity -> consecutive sweeps out of range
    static TiltedPhoques::Set<uint32_t> s_heldFlyingDragons;           // dragons kept with a silent owner, logged once per hold

    const auto now = std::chrono::steady_clock::now();
    if (now < s_nextSweep)
        return;
    s_nextSweep = now + 2s;

    const auto isSilent = [now](const Player* apPlayer) { return PresenceService::IsSilent(apPlayer, now); };
    const PresenceService& presence = m_world.GetPresenceService();

    TiltedPhoques::Set<uint32_t> playerCharacters;
    for (auto pPlayer : m_world.GetPlayerManager())
        if (pPlayer->GetCharacter())
            playerCharacters.insert(World::ToInteger(*pPlayer->GetCharacter()));

    auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    for (auto entity : view)
    {
        const uint32_t cId = World::ToInteger(entity);
        auto& ownerComponent = view.get<OwnerComponent>(entity);
        auto& characterComponent = view.get<CharacterComponent>(entity);
        auto& cellIdComponent = view.get<CellIdComponent>(entity);

        Player* pOwner = ownerComponent.GetOwner();
        if (!pOwner || playerCharacters.count(cId) || characterComponent.IsPlayerSummon() || characterComponent.IsDead())
        {
            s_outOfRangeSweeps.erase(cId);
            s_heldFlyingDragons.erase(cId);
            continue;
        }

        // A follower stays with her player's game while it is connected: another game's AI has no reason to follow, and the others show her as a copy.
        if (ConnectedFollowerPlayer(m_world, ownerComponent) == pOwner->GetId())
        {
            s_outOfRangeSweeps.erase(cId);
            continue;
        }

        // An owner whose game still reports it running the actor keeps it, wherever the server puts that game's loaded cells.
        // One just given it keeps it a few seconds, until its game's reports can say so.
        constexpr auto cNewOwnerGrace = 6s;
        const bool ownerSilent = isSilent(pOwner);
        const bool cOwnerHasIt = presence.LoadedAs(entity, pOwner->GetId(), now) == ActorPresenceKind::Own || now - ownerComponent.OwnerSince < cNewOwnerGrace;
        if (!ownerSilent && (cOwnerHasIt || pOwner->GetCellComponent().IsInRange(cellIdComponent, characterComponent.IsDragon())))
        {
            s_outOfRangeSweeps.erase(cId);
            s_heldFlyingDragons.erase(cId);
            continue;
        }

        // A dragon flying in a silent owner's game stays with it and hangs in the air for the others until that game runs again.
        // Handed over, it would fall: flight is not carried to the new owner's game.
        const auto* pMovement = m_world.try_get<MovementComponent>(entity);
        if (ownerSilent && characterComponent.IsDragon() && pMovement && pMovement->Flying)
        {
            s_outOfRangeSweeps.erase(cId);
            if (s_heldFlyingDragons.insert(cId).second)
                spdlog::info("Handoff: dragon {:X} flying in silent player {:X}'s game stays theirs until they are back", cId, pOwner->GetConnectionId());
            continue;
        }
        s_heldFlyingDragons.erase(cId);

        const auto cCandidates = presence.NextOwners(entity, ownerComponent, cellIdComponent, characterComponent.IsDragon(), now);
        Player* pCandidate = cCandidates.empty() || isSilent(cCandidates.front()) ? nullptr : cCandidates.front();

        if (!pCandidate)
        {
            s_outOfRangeSweeps.erase(cId);
            continue;
        }

        if (++s_outOfRangeSweeps[cId] < 2)
            continue;
        s_outOfRangeSweeps.erase(cId);

        const auto& ownerCell = pOwner->GetCellComponent().CenterCoords;
        const auto cCandidateKind = presence.LoadedAs(entity, pCandidate->GetId(), now);
        const char* pCandidateHas = !cCandidateKind ? "who is in range"
                                    : *cCandidateKind == ActorPresenceKind::StandIn ? "whose game shows it on a stand-in"
                                                                                     : "whose game has it loaded";
        spdlog::info("Handoff: actor {:X} at grid ({}, {}) from player {:X} at ({}, {}), {}, to player {:X} {}", cId, cellIdComponent.CenterCoords.X,
                     cellIdComponent.CenterCoords.Y, pOwner->GetConnectionId(), ownerCell.X, ownerCell.Y,
                     ownerSilent ? "silent (paused or loading)" : "out of its range and not running it", pCandidate->GetConnectionId(), pCandidateHas);

        // TransferOwnership bumps the epoch, so a late update from the former owner arrives stale.
        ownerComponent.InvalidOwners.clear();
        TransferOwnership(pCandidate, entity, OwnershipTransferReason::OwnerUnavailable);
    }
}

void CharacterService::OnUpdate(const UpdateEvent&) const noexcept
{
    ProcessFactionsChanges();
    HandOffAbandonedActors();
    ProcessPendingLeaderClaims();
}

bool CharacterService::HoldUntilSettled(Player* apLeader, const entt::entity aEntity, const uint32_t aOwnershipEpoch) const noexcept
{
    // Right after the leader's arrival (a load), its game is still bringing actors in.
    // Handed over at once, they go back and forth between the games, so the hand-over waits until the arrival is 10 s old.
    constexpr auto cGrace = std::chrono::seconds(10);
    const auto cReadyAt = apLeader->GetLastCellEnterAt() + cGrace;
    if (std::chrono::steady_clock::now() >= cReadyAt)
        return false;

    m_pendingLeaderClaims.push_back(PendingLeaderClaim{apLeader->GetId(), aEntity, aOwnershipEpoch, cReadyAt});
    spdlog::info("Ownership: {} of actor {:X} by player {:X} held back until 10 s after their arrival", GetOwnershipTransferReasonName(OwnershipTransferReason::LeaderClaim),
                 World::ToInteger(aEntity), apLeader->GetId());
    return true;
}

void CharacterService::ProcessPendingLeaderClaims() const noexcept
{
    if (m_pendingLeaderClaims.empty())
        return;

    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = m_pendingLeaderClaims.begin(); it != m_pendingLeaderClaims.end();)
    {
        if (cNow < it->ReadyAt)
        {
            ++it;
            continue;
        }

        const PendingLeaderClaim cPending = *it;
        it = m_pendingLeaderClaims.erase(it);

        Player* const pPlayer = m_world.GetPlayerManager().GetById(cPending.PlayerId);
        if (!pPlayer || !m_world.valid(cPending.Entity))
            continue;
        // The rules are checked again: another arrival, a hand-over or a departure may have come meanwhile.
        // What is held back here is never a grab, so an NPC that died in the wait stays with its owner.
        if (const auto* pCharacter = m_world.try_get<CharacterComponent>(cPending.Entity); pCharacter && pCharacter->IsDead())
            continue;
        if (CanClaimOwnership(pPlayer, cPending.Entity, cPending.OwnershipEpoch, OwnershipTransferReason::LeaderClaim))
            TransferOwnership(pPlayer, cPending.Entity, OwnershipTransferReason::LeaderClaim);
    }
}

void CharacterService::OnCharacterExteriorCellChange(const CharacterExteriorCellChangeEvent& acEvent) const noexcept
{
    // The character's own place is set now, before it is sent: its first actions there may come before its movement, and go by it.
    if (auto* pCell = m_world.try_get<CellIdComponent>(acEvent.Entity))
        *pCell = CellIdComponent{acEvent.CellId, acEvent.WorldSpaceId, acEvent.CurrentCoords};

    CharacterSpawnRequest spawnMessage;
    Serialize(m_world, acEvent.Entity, &spawnMessage);

    NotifyRemoveCharacter removeMessage;
    removeMessage.ServerId = World::ToInteger(acEvent.Entity);

    for (auto pPlayer : m_world.GetPlayerManager())
    {
        if (acEvent.Owner == pPlayer)
            continue;

        const auto& viewer = pPlayer->GetCellComponent();
        const bool sameWorld = viewer.WorldSpaceId == acEvent.WorldSpaceId;
        const bool inGrid = GridCellCoords::IsCellInGridCell(acEvent.CurrentCoords, viewer.CenterCoords, false);

        if (!sameWorld || !inGrid)
            pPlayer->Send(removeMessage);
        else
            pPlayer->Send(spawnMessage);
    }
}

void CharacterService::OnCharacterInteriorCellChange(const CharacterInteriorCellChangeEvent& acEvent) const noexcept
{
    // The character's own place is set now, before it is sent: its first actions there may come before its movement, and go by it.
    if (auto* pCell = m_world.try_get<CellIdComponent>(acEvent.Entity))
        *pCell = CellIdComponent{acEvent.NewCell};

    CharacterSpawnRequest spawnMessage;
    Serialize(m_world, acEvent.Entity, &spawnMessage);

    NotifyRemoveCharacter removeMessage;
    removeMessage.ServerId = World::ToInteger(acEvent.Entity);

    for (auto pPlayer : m_world.GetPlayerManager())
    {
        if (acEvent.Owner == pPlayer)
            continue;

        if (acEvent.NewCell == pPlayer->GetCellComponent().Cell)
            pPlayer->Send(spawnMessage);
        else
            pPlayer->Send(removeMessage);
    }
}

void CharacterService::OnAssignCharacterRequest(const PacketEvent<AssignCharacterRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;
    const auto& refId = message.ReferenceId;

    const auto isPlayer = (refId.ModId == 0 && refId.BaseId == 0x14);
    const auto isCustom = isPlayer || refId.ModId == std::numeric_limits<uint32_t>::max();

    // An actor the party's leader switched off stays off in every game.
    // Given a character, the copy made for another game would switch it back on there.
    const auto* pParty = isCustom ? nullptr : m_world.GetPartyService().GetPlayerParty(acMessage.pPlayer);
    if (pParty)
    {
        const auto cSwitch = pParty->ReferenceEnabled.find(refId);
        if (cSwitch != pParty->ReferenceEnabled.end() && !cSwitch->second)
        {
            spdlog::info("ReferenceEnable: {:X}:{:X} asked for a character, but the leader switched it off; player {} is told to switch it off too", refId.ModId, refId.BaseId,
                         acMessage.pPlayer->GetId());

            NotifyReferenceEnable notify{};
            notify.Changes.push_back(ReferenceEnableState{refId, false});
            acMessage.pPlayer->Send(notify);

            // No epoch: the game ends its wait and keeps the actor out of the server.
            AssignCharacterResponse response{};
            response.Cookie = message.Cookie;
            acMessage.pPlayer->Send(response);
            return;
        }
    }

    // Check if id is the player
    if (!isCustom)
    {
        // Look for the character
        auto view = m_world.view<FormIdComponent, ActorValuesComponent, CharacterComponent, MovementComponent, CellIdComponent, OwnerComponent, InventoryComponent>();

        const auto itor = std::find_if(
            std::begin(view), std::end(view),
            [view, refId](auto entity)
            {
                const auto& formIdComponent = view.get<FormIdComponent>(entity);

                return formIdComponent.Id == refId;
            });

        if (itor != std::end(view))
        {
            spdlog::debug("FormId: {:x}:{:x} is already managed", refId.ModId, refId.BaseId);

            auto& ownerComponent = view.get<OwnerComponent>(*itor);
            auto& characterComponent = view.get<CharacterComponent>(*itor);
            // Told first: the answer says whose follower this is, and the player's own follower goes straight to them.
            const uint32_t cFollowerBefore = ownerComponent.FollowerOfPlayerId;
            if (message.IsFollower)
            {
                TakeFollower(acMessage.pPlayer, *itor);
                // The answer below tells this game whose she is, so a follower the rules will not give it is settled first.
                if (ConnectedFollowerPlayer(m_world, ownerComponent) == acMessage.pPlayer->GetId() && ownerComponent.GetOwner() != acMessage.pPlayer &&
                    !CanClaimOwnership(acMessage.pPlayer, *itor, ownerComponent.OwnershipEpoch, OwnershipTransferReason::LeaderClaim, true))
                    ownerComponent.FollowerOfPlayerId = cFollowerBefore;
            }
            // Her player's game no longer has her as a follower: an older save, or she was dismissed while she was not loaded.
            if (!message.IsFollower && ownerComponent.FollowerOfPlayerId == acMessage.pPlayer->GetId())
            {
                ownerComponent.FollowerOfPlayerId = 0;
                spdlog::info("Follower: actor {:X} is no longer player {:X}'s", World::ToInteger(*itor), acMessage.pPlayer->GetId());
            }
            const bool cOwnFollower = ConnectedFollowerPlayer(m_world, ownerComponent) == acMessage.pPlayer->GetId();

            const bool isOwner = ownerComponent.GetOwner() == acMessage.pPlayer;

            if (!characterComponent.LeveledNpcPickId && message.LeveledNpcPickId != GameId{})
            {
                characterComponent.LeveledNpcPickId = FormIdComponent(message.LeveledNpcPickId);
                spdlog::debug(
                    "Stored previously unknown leveled NPC pick {:x}:{:x} for FormId {:x}:{:x}",
                    message.LeveledNpcPickId.ModId,
                    message.LeveledNpcPickId.BaseId,
                    refId.ModId,
                    refId.BaseId);
            }

            AssignCharacterResponse response{};
            response.Cookie = message.Cookie;
            response.Owner = isOwner;
            PopulateAssignmentResponse(*itor, response);
            // Empty for players and for actors whose owner sent none; see the client's base form check.
            response.BaseId = characterComponent.BaseId.Id;
            acMessage.pPlayer->Send(response);

            // A party leader gets another player's NPC as a copy too, and its game asks for the ones it can take over (its RunLeaderClaims).
            // Handed over here for being announced, riders lost their seats and their cart stopped: the server cannot see that an NPC rides.
            // The assignment response establishes a remote component before the grant arrives.
            const bool cMoved = cOwnFollower && GiveFollowerToPlayer(acMessage.pPlayer, *itor, cFollowerBefore);
            if (cMoved || ownerComponent.FollowerOfPlayerId != cFollowerBefore)
                ResendToViewers(*itor);

            return;
        }
    }

    // This entity has no owner create it
    CreateCharacter(acMessage);
}

void CharacterService::OnOwnershipTransferRequest(const PacketEvent<RequestOwnershipTransfer>& acMessage) const noexcept
{
    const auto& message = acMessage.Packet;

    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent, MovementComponent>();
    const auto it = view.find(cEntity);
    if (it == view.end())
    {
        spdlog::debug("Ignored ownership release from player {:X} for missing actor {:X}", acMessage.pPlayer->GetId(), message.ServerId);
        return;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);
    if (ownerComponent.GetOwner() != acMessage.pPlayer || ownerComponent.OwnershipEpoch != message.OwnershipEpoch)
    {
        const uint32_t ownerId = ownerComponent.GetOwner() ? ownerComponent.GetOwner()->GetId() : 0;
        spdlog::debug(
            "Ignored ownership release from player {:X} for actor {:X}; current owner is {:X} and requested epoch {} does not match {}",
            acMessage.pPlayer->GetId(), message.ServerId, ownerId, message.OwnershipEpoch, ownerComponent.OwnershipEpoch);
        return;
    }

    if (message.Reason != OwnershipReleaseReason::Relinquish && message.Reason != OwnershipReleaseReason::DeclineGrant &&
        message.Reason != OwnershipReleaseReason::Deleted)
    {
        spdlog::warn("Ignored ownership release with invalid reason from player {:X} for actor {:X}", acMessage.pPlayer->GetId(), message.ServerId);
        return;
    }

    // The release is newer than that game's last report: it no longer has the character, or cannot run it.
    m_world.GetPresenceService().ForgetReport(cEntity, acMessage.pPlayer->GetId());

    auto& characterComponent = view.get<CharacterComponent>(*it);
    if (characterComponent.IsPlayerSummon())
    {
        spdlog::info("Removing summon {:X} after player {:X} relinquished ownership", message.ServerId, acMessage.pPlayer->GetId());
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(message.ServerId));
        return;
    }

    // A temporary actor its owner's game deleted leaves every game, as no other game could take it on.
    // A placed one is only let go, since every game has its own reference.
    if (message.Reason == OwnershipReleaseReason::Deleted && !m_world.all_of<FormIdComponent>(cEntity))
    {
        spdlog::info("Removing actor {:X}: player {:X}'s game, which ran it, deleted it", message.ServerId, acMessage.pPlayer->GetId());
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(message.ServerId, true));
        return;
    }

    // A placed actor deleted in its owner's game is let go as any other.
    const bool cLetGo = message.Reason != OwnershipReleaseReason::DeclineGrant;
    if (cLetGo && (message.WorldSpaceId || message.CellId))
    {
        const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(cEntity);
        if (pFormIdComponent && !IsLivingFollower(m_world, cEntity))
        {
            NotifyActorTeleport notify{};
            notify.FormId = pFormIdComponent->Id;
            notify.WorldSpaceId = message.WorldSpaceId;
            notify.CellId = message.CellId;
            notify.Position = message.Position;

            GameServer::Get()->SendToPlayers(notify, acMessage.pPlayer);
        }

        auto& cellIdComponent = view.get<CellIdComponent>(*it);
        const CellIdComponent cPlaceLeft = cellIdComponent;
        cellIdComponent.WorldSpaceId = message.WorldSpaceId;
        cellIdComponent.Cell = message.CellId;
        cellIdComponent.CenterCoords = GridCellCoords::CalculateGridCellCoords(message.Position);
        ForgetActionsOfPlaceLeft(m_world, cEntity, cPlaceLeft, cellIdComponent);

        auto& movementComponent = view.get<MovementComponent>(*it);
        movementComponent.Position = message.Position;
    }

    // A normal release starts a fresh search; a declined grant keeps the failed candidates so ownership cannot bounce.
    if (cLetGo)
        ownerComponent.InvalidOwners.clear();

    ownerComponent.InvalidOwners.push_back(acMessage.pPlayer);

    TransferToNextOwner(cEntity, OwnershipTransferReason::Relinquish);
}

void CharacterService::OnOwnershipTransferEvent(const OwnershipTransferEvent& acEvent) const noexcept
{
    // A disconnect starts a fresh search; previously unavailable clients may be ready now.
    const auto view = m_world.view<OwnerComponent>();
    if (const auto it = view.find(acEvent.Entity); it != view.end())
        view.get<OwnerComponent>(*it).InvalidOwners.clear();

    TransferToNextOwner(acEvent.Entity, OwnershipTransferReason::OwnerUnavailable);
}

void CharacterService::OnCharacterRemoveEvent(const CharacterRemoveEvent& acEvent) const noexcept
{
    const auto view = m_world.view<OwnerComponent>();
    const auto it = view.find(static_cast<entt::entity>(acEvent.ServerId));
    if (it == view.end())
        return;

    GameServer::Get()->GetWorld().GetScriptService().HandleCharacterDestoy(*it);

    NotifyRemoveCharacter response;
    response.ServerId = acEvent.ServerId;
    response.Gone = true;
    response.DeletedByOwner = acEvent.DeletedByOwner;

    for (auto pPlayer : m_world.GetPlayerManager())
        pPlayer->Send(response);

    m_world.destroy(*it);
    spdlog::debug("Character destroyed {:X}", acEvent.ServerId);
}

void CharacterService::OnOwnershipClaimRequest(const PacketEvent<RequestOwnershipClaim>& acMessage) const noexcept
{
    const auto& message = acMessage.Packet;
    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);

    // A killing blow's claim goes at once: the killer's game is waiting to kill it.
    if (message.KillingBlow)
    {
        if (CanClaimOwnership(acMessage.pPlayer, cEntity, message.ExpectedOwnershipEpoch, OwnershipTransferReason::KillingBlow))
            TransferOwnership(acMessage.pPlayer, cEntity, OwnershipTransferReason::KillingBlow);
        return;
    }

    // A player's own follower goes by the follower rules, whatever the claim's epoch.
    if (message.Follower)
    {
        if (!m_world.view<OwnerComponent, CharacterComponent, CellIdComponent, FormIdComponent>().contains(cEntity))
            return;
        MakeFollowerOf(acMessage.pPlayer, cEntity, true);
        return;
    }

    // A living NPC in a player's hand goes at once to that player's game, leader or not, so that its bones come from the hand that moves it.
    if (message.Held)
    {
        if (CanClaimOwnership(acMessage.pPlayer, cEntity, message.ExpectedOwnershipEpoch, OwnershipTransferReason::HeldInHand))
            TransferOwnership(acMessage.pPlayer, cEntity, OwnershipTransferReason::HeldInHand);
        return;
    }

    if (!CanClaimOwnership(acMessage.pPlayer, cEntity, message.ExpectedOwnershipEpoch, OwnershipTransferReason::LeaderClaim))
        return;

    // The leader's game claims each NPC it loads, so after its arrival the claim waits.
    // A dead body to drag goes at once.
    const auto* pCharacter = m_world.try_get<CharacterComponent>(cEntity);
    const bool cLivingNpc = pCharacter && !pCharacter->IsDead();
    if (cLivingNpc && HoldUntilSettled(acMessage.pPlayer, cEntity, message.ExpectedOwnershipEpoch))
        return;
    TransferOwnership(acMessage.pPlayer, cEntity, OwnershipTransferReason::LeaderClaim);
}

void CharacterService::OnFollowerStateRequest(const PacketEvent<RequestFollowerState>& acMessage) const noexcept
{
    const auto& message = acMessage.Packet;
    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);

    // Only a reference of the game's own can be a follower: a temporary actor is not the same one in another game.
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent, FormIdComponent>();
    if (!view.contains(cEntity))
    {
        spdlog::debug("Ignored follower state from player {:X} for missing actor {:X}", acMessage.pPlayer->GetId(), message.ServerId);
        return;
    }

    if (message.IsFollower)
    {
        MakeFollowerOf(acMessage.pPlayer, cEntity);
        return;
    }

    auto& ownerComponent = view.get<OwnerComponent>(cEntity);
    if (ownerComponent.FollowerOfPlayerId != acMessage.pPlayer->GetId())
        return;

    ownerComponent.FollowerOfPlayerId = 0;
    spdlog::info("Follower: actor {:X} is no longer player {:X}'s", message.ServerId, acMessage.pPlayer->GetId());
    ResendToViewers(cEntity);
}

void CharacterService::MakeFollowerOf(Player* apPlayer, const entt::entity aEntity, const bool aGrantAgain) const noexcept
{
    const auto& ownerComponent = m_world.get<OwnerComponent>(aEntity);
    const uint32_t cBefore = ownerComponent.FollowerOfPlayerId;
    TakeFollower(apPlayer, aEntity);
    const bool cMoved = GiveFollowerToPlayer(apPlayer, aEntity, cBefore, aGrantAgain);
    if (cMoved || ownerComponent.FollowerOfPlayerId != cBefore)
        ResendToViewers(aEntity);
}

void CharacterService::TakeFollower(Player* apPlayer, const entt::entity aEntity) const noexcept
{
    auto& ownerComponent = m_world.get<OwnerComponent>(aEntity);
    const uint32_t cPlayerId = apPlayer->GetId();
    const uint32_t cCurrent = ConnectedFollowerPlayer(m_world, ownerComponent);
    if (cCurrent == cPlayerId)
        return;

    // A body is nobody's follower: it goes to whoever grabs it.
    if (m_world.get<CharacterComponent>(aEntity).IsDead())
        return;

    // Followers in two players' saves: only the party leader's exists, and the other stays hidden in its own game.
    // A later change of leader moves nothing, since a follower only comes up again when her player's game reports her.
    if (cCurrent)
    {
        auto& partyService = m_world.GetPartyService();
        Player* pCurrent = m_world.GetPlayerManager().GetById(cCurrent);
        const auto* pParty = partyService.GetPlayerParty(apPlayer);
        if (!pParty || pParty != partyService.GetPlayerParty(pCurrent) || !partyService.IsPlayerLeader(apPlayer))
        {
            spdlog::info("Follower: actor {:X} stays player {:X}'s; player {:X} has her too, and hides theirs", World::ToInteger(aEntity), cCurrent, cPlayerId);
            return;
        }
    }

    ownerComponent.FollowerOfPlayerId = cPlayerId;
    spdlog::info("Follower: actor {:X} is now player {:X}'s{}", World::ToInteger(aEntity), cPlayerId, cCurrent ? ", the party leader, who has her too" : "");
}

bool CharacterService::GiveFollowerToPlayer(Player* apPlayer, const entt::entity aEntity, const uint32_t aPreviousFollower, const bool aGrantAgain) const noexcept
{
    auto& ownerComponent = m_world.get<OwnerComponent>(aEntity);
    if (ConnectedFollowerPlayer(m_world, ownerComponent) != apPlayer->GetId())
        return false;

    if (ownerComponent.GetOwner() == apPlayer)
    {
        if (aGrantAgain)
        {
            spdlog::info("Follower: actor {:X} granted again to player {:X}, whose game asked for her", World::ToInteger(aEntity), apPlayer->GetId());
            ownerComponent.SetOwner(nullptr);
            TransferOwnership(apPlayer, aEntity, OwnershipTransferReason::LeaderClaim);
        }
        return false;
    }

    // Refused by the rules for claims, as for a player in no party: the game that has her goes on running her.
    // Her player's game asks again once she is near, which then goes through if the rules let it.
    if (!CanClaimOwnership(apPlayer, aEntity, ownerComponent.OwnershipEpoch, OwnershipTransferReason::LeaderClaim, true))
    {
        ownerComponent.FollowerOfPlayerId = aPreviousFollower;
        return false;
    }

    return TransferOwnership(apPlayer, aEntity, OwnershipTransferReason::LeaderClaim);
}

void CharacterService::ResendToViewers(const entt::entity aEntity) const noexcept
{
    const auto& ownerComponent = m_world.get<OwnerComponent>(aEntity);
    const auto& characterComponent = m_world.get<CharacterComponent>(aEntity);
    const auto& cellIdComponent = m_world.get<CellIdComponent>(aEntity);
    const uint32_t cFollowerOf = ConnectedFollowerPlayer(m_world, ownerComponent);

    NotifyRemoveCharacter removeMessage;
    removeMessage.ServerId = World::ToInteger(aEntity);

    CharacterSpawnRequest spawnMessage;
    Serialize(m_world, aEntity, &spawnMessage);

    // The removal goes to everybody: a copy can stay at the edge of a player's loaded area after she walked out of their range.
    // The spawn goes to those in range, and the others are sent her when she comes into range.
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer == ownerComponent.GetOwner() || pPlayer->GetId() == cFollowerOf)
            continue;
        pPlayer->Send(removeMessage);
        if (pPlayer->GetCellComponent().IsInRange(cellIdComponent, characterComponent.IsDragon()))
            pPlayer->Send(spawnMessage);
    }
}

void CharacterService::OnCharacterSpawned(const CharacterSpawnedEvent& acEvent) const noexcept
{
    CharacterSpawnRequest message;
    Serialize(m_world, acEvent.Entity, &message);

    const auto& ownerComp = m_world.get<OwnerComponent>(acEvent.Entity);
    if (!GameServer::Get()->SendToPlayersInRange(message, acEvent.Entity, ownerComp.GetOwner()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);

    GameServer::Get()->GetWorld().GetScriptService().HandleCharacterSpawn(acEvent.Entity);
}

/**
 * Take the bones of a living NPC from the game whose player holds it, when another game runs it, and pass them to that game.
 * An NPC that would lose by changing games stays with its owner while it is held, as one that sits would lose its seat.
 * Only its bones are taken: where it stands and what it does stay its owner's.
 * The other players get them with its owner's next report (OnReferencesMoveRequest).
 *
 * @param apHolder The player who sent them.
 * @param aEntity The NPC; anything else, or one out of the holder's range, is ignored.
 * @param aTick The moment they are of.
 * @param acUpdate The holder's report of the NPC.
 */
void CharacterService::RelayHeldBones(Player* apHolder, const entt::entity aEntity, const uint64_t aTick, const ReferenceUpdate& acUpdate) const noexcept
{
    const VRPose& pose = acUpdate.UpdatedVRPose;
    if (!pose.HasData || pose.NoBones || pose.HasRootPosition)
        return;

    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto it = view.find(aEntity);
    if (it == view.end())
        return;
    const auto& character = view.get<CharacterComponent>(*it);
    Player* const pOwner = view.get<OwnerComponent>(*it).GetOwner();
    if (!pOwner || pOwner == apHolder || character.IsPlayer() || character.IsDead() || !view.get<CellIdComponent>(*it).IsInRange(apHolder->GetCellComponent(), false))
        return;

    // With two players' hands on it, the first one's bones are kept until that hand lets go.
    const auto cNow = std::chrono::steady_clock::now();
    if (const auto* pHeld = m_world.try_get<HeldBonesComponent>(aEntity); pHeld && pHeld->IsFresh(cNow) && (pHeld->HolderId != apHolder->GetId() || pHeld->Tick >= aTick))
        return;
    m_world.emplace_or_replace<HeldBonesComponent>(aEntity, HeldBonesComponent{apHolder->GetId(), aTick, cNow, pose});

    // Whole, with where the holder's game shows it: the owner's game may not know yet that it was given the NPC, and then takes this for a report of its copy.
    ServerReferencesMoveRequest message;
    message.Tick = aTick;
    message.Updates[World::ToInteger(aEntity)] = acUpdate;
    pOwner->Send(message, TiltedPhoques::kUnreliableNoNagle);
}

void CharacterService::OnReferencesMoveRequest(const PacketEvent<ClientReferencesMoveRequest>& acMessage) const noexcept
{
    OwnerView<AnimationComponent, MovementComponent, CellIdComponent> view(m_world, acMessage.GetSender());

    auto& message = acMessage.Packet;

    acMessage.pPlayer->MarkMovement();

    // Relayed at once to every other player in range, with the owner's own tick: each receiving game times its playback
    // from when the owner captured the update, not from when the server passed it on.
    using Packer = MovementPacker<ServerReferencesMoveRequest>;
    thread_local TiltedPhoques::Buffer s_scratch(1 << 16);
    TiltedPhoques::Map<Player*, std::unique_ptr<Packer>> relays;
    const auto characterView = m_world.view<CharacterComponent>();

    for (auto& entry : message.Updates)
    {
        const auto entity = static_cast<entt::entity>(entry.first);

        auto itor = view.find(entity);
        if (itor == std::end(view))
        {
            // Not the sender's: only the bones of an NPC in its player's hand are taken.
            RelayHeldBones(acMessage.pPlayer, entity, message.Tick, entry.second);
            continue;
        }

        auto& movementComponent = view.get<MovementComponent>(*itor);
        auto& cellIdComponent = view.get<CellIdComponent>(*itor);

        // Movement arrives unreliably, so an older report can come after a newer one, and would set the actor back.
        // It is dropped; a step back of more than a second is a clock resync and is taken.
        constexpr uint64_t cReorderWindowMs = 1000;
        if (message.Tick < movementComponent.Tick && movementComponent.Tick - message.Tick < cReorderWindowMs)
            continue;
        movementComponent.Tick = message.Tick;

        const auto movementCopy = movementComponent;

        auto& update = entry.second;
        auto& movement = update.UpdatedMovement;

        movementComponent.Position = movement.Position;
        movementComponent.Rotation = glm::vec3(movement.Rotation.x, 0.f, movement.Rotation.y);
        movementComponent.Variables = movement.Variables;
        movementComponent.Direction = movement.Direction;
        movementComponent.Flying = movement.Flying;
        movementComponent.VRPoseData = update.UpdatedVRPose;

        const CellIdComponent cCellBefore = cellIdComponent;
        cellIdComponent.Cell = movement.CellId;
        cellIdComponent.WorldSpaceId = movement.WorldSpaceId;
        cellIdComponent.CenterCoords = GridCellCoords::CalculateGridCellCoords(movement.Position.x, movement.Position.y);


        const auto cCharacter = characterView.find(entity);
        const bool cIsDragon = cCharacter != characterView.end() && characterView.get<CharacterComponent>(*cCharacter).IsDragon();
        const bool cIsPlayer = cCharacter != characterView.end() && characterView.get<CharacterComponent>(*cCharacter).IsPlayer();
        const bool cCellChanged = cCellBefore.Cell != cellIdComponent.Cell || cCellBefore.WorldSpaceId != cellIdComponent.WorldSpaceId ||
                                  !(cCellBefore.CenterCoords == cellIdComponent.CenterCoords);
        // An NPC whose own move takes it out of a player's range is removed from that player's view.
        // A move that brings it back sends it to them again.
        // Players' characters are handled by their own cell changes.
        if (cCellChanged && !cIsPlayer && cCharacter != characterView.end())
        {
            // Before it is sent to the players of its new place, with the actions kept for it.
            ForgetActionsOfPlaceLeft(m_world, entity, cCellBefore, cellIdComponent);
            UpdateViewsAfterMove(acMessage.pPlayer, entity, cCellBefore, cellIdComponent, cIsDragon);
        }

        ReferenceUpdate relayed;
        relayed.UpdatedMovement = movement;
        relayed.UpdatedVRPose = update.UpdatedVRPose;
        const size_t cEntryBits = Packer::EntryBits(s_scratch, entry.first, relayed);

        // An NPC in the hand of a player whose game does not run it: the others get that hand's bones with its owner's report.
        // The holder does not, as the hand itself moves the NPC there.
        const auto* pHeld = update.UpdatedVRPose.HasData ? nullptr : m_world.try_get<HeldBonesComponent>(entity);
        std::optional<ReferenceUpdate> bent;
        size_t bentBits = 0;
        if (pHeld && pHeld->IsFresh(std::chrono::steady_clock::now()))
        {
            bent = relayed;
            bent->UpdatedVRPose = pHeld->Pose;
            bentBits = Packer::EntryBits(s_scratch, entry.first, *bent);
        }

        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer == acMessage.pPlayer || !cellIdComponent.IsInRange(pPlayer->GetCellComponent(), cIsDragon))
                continue;

            // Movement goes unreliably: a lost message costs only itself, and the next one is already on its way.
            auto& pPacker = relays[pPlayer];
            if (!pPacker)
                pPacker = std::make_unique<Packer>(message.Tick, s_scratch);
            ServerReferencesMoveRequest full;
            const bool cBent = bent && pPlayer->GetId() != pHeld->HolderId;
            if (pPacker->Add(entry.first, cBent ? *bent : relayed, cBent ? bentBits : cEntryBits, full))
                pPlayer->Send(full, TiltedPhoques::kUnreliable);
        }
    }

    // The last message to a player skips Nagle's wait, so the whole batch leaves now.
    for (auto it = relays.begin(); it != relays.end(); ++it)
        it->first->Send(it.value()->Current(), TiltedPhoques::kUnreliableNoNagle);
}

/**
 * Keep a character's actions as its owner sent them, but for those a script cancels: the current one, and the history a player who comes into range later is sent.
 * A draw or a sheathe also sets its weapon state at once: its owner's game tells it only twice a second, and a copy made in between would come with the old one.
 *
 * @param aEntity The character.
 * @param aAnimationComponent Its animation component.
 * @param acActions The actions.
 * @return The actions kept.
 */
Vector<ActionEvent> CharacterService::KeepActions(const entt::entity aEntity, AnimationComponent& aAnimationComponent, const Vector<ActionEvent>& acActions) const noexcept
{
    auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    Vector<ActionEvent> kept;
    for (const auto& action : acActions)
    {
        auto [canceled, reason] = GameServer::Get()->GetWorld().GetScriptService().HandleCharacterMove(aEntity);
        if (canceled)
            continue;

        aAnimationComponent.CurrentAction = action;
        kept.push_back(action);
        if (const std::optional<bool> cDraws = WeaponDrawEvents::DrawsWeapon(action.EventName); cDraws && pCharacter)
            pCharacter->SetWeaponDrawn(*cDraws);
    }

    // A player who comes into range later is sent these, so the actor starts in the right state.
    aAnimationComponent.ActionsReplayCache.AppendAll(kept);
    return kept;
}

void CharacterService::OnActionEventsRequest(const PacketEvent<RequestActionEvents>& acMessage) const noexcept
{
    OwnerView<AnimationComponent, CellIdComponent> view(m_world, acMessage.GetSender());
    const auto characterView = m_world.view<CharacterComponent>();

    // Relayed at once and reliably to every other player in range, as the movement is.
    TiltedPhoques::Map<Player*, NotifyActionEvents> relays;
    for (const auto& [serverId, actions] : acMessage.Packet.Actions)
    {
        const auto entity = static_cast<entt::entity>(serverId);
        auto itor = view.find(entity);
        if (itor == std::end(view))
        {
            spdlog::debug("{:x} sent actions of {:x}, which it does not own or which does not exist", acMessage.pPlayer->GetConnectionId(), serverId);
            continue;
        }

        const Vector<ActionEvent> kept = KeepActions(entity, view.get<AnimationComponent>(*itor), actions);
        if (kept.empty())
            continue;

        const auto& cellIdComponent = view.get<CellIdComponent>(*itor);
        const auto cCharacter = characterView.find(entity);
        const bool cIsDragon = cCharacter != characterView.end() && characterView.get<CharacterComponent>(*cCharacter).IsDragon();
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer == acMessage.pPlayer || !cellIdComponent.IsInRange(pPlayer->GetCellComponent(), cIsDragon))
                continue;

            auto& relayed = relays[pPlayer].Actions[serverId];
            relayed.insert(relayed.end(), kept.begin(), kept.end());
        }
    }

    for (auto it = relays.begin(); it != relays.end(); ++it)
        it->first->Send(it->second);
}


void CharacterService::UpdateViewsAfterMove(const Player* apOwner, const entt::entity aEntity, const CellIdComponent& acBefore, const CellIdComponent& acNow,
                                            const bool aIsDragon) const noexcept
{
    const uint32_t cServerId = World::ToInteger(aEntity);
    // Only a door or a worldspace change removes it.
    // A walk along the edge of a player's loaded area would remove and re-create it again and again.
    // Outdoors, the copy there waits at that edge until the actor comes back.
    const bool cThroughDoor = acBefore.IsInInteriorCell() || acNow.IsInInteriorCell() || acBefore.WorldSpaceId != acNow.WorldSpaceId;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer == apOwner)
            continue;

        const auto& cViewer = pPlayer->GetCellComponent();
        const bool cWasInRange = acBefore.IsInRange(cViewer, aIsDragon);
        const bool cIsInRange = acNow.IsInRange(cViewer, aIsDragon);
        if (cWasInRange == cIsInRange || (cWasInRange && !cThroughDoor))
            continue;

        if (cWasInRange)
        {
            // A reference of the game's own goes through the door in that player's game too, first.
            // Left where its copy last stood, it stays there in their world, as it last moved (a follower left swimming in a lake).
            const auto* pFormIdComponent = IsLivingFollower(m_world, aEntity) ? nullptr : m_world.try_get<FormIdComponent>(aEntity);
            if (pFormIdComponent)
            {
                const auto& cPosition = m_world.get<MovementComponent>(aEntity).Position;
                NotifyActorTeleport teleport{};
                teleport.FormId = pFormIdComponent->Id;
                teleport.WorldSpaceId = acNow.WorldSpaceId;
                teleport.CellId = acNow.Cell;
                teleport.Position.x = cPosition.x;
                teleport.Position.y = cPosition.y;
                teleport.Position.z = cPosition.z;
                pPlayer->Send(teleport);
            }

            NotifyRemoveCharacter removeMessage;
            removeMessage.ServerId = cServerId;
            pPlayer->Send(removeMessage);
            spdlog::info("CellRange: character {:X} moved from cell {:X} to {:X}, out of player {:X}'s range; removed from their view{}", cServerId, acBefore.Cell.BaseId,
                         acNow.Cell.BaseId, pPlayer->GetId(), pFormIdComponent ? ", its reference there moved through the door too" : "");
        }
        else
        {
            CharacterSpawnRequest spawnMessage;
            Serialize(m_world, aEntity, &spawnMessage);
            pPlayer->Send(spawnMessage);
            spdlog::info("CellRange: character {:X} moved from cell {:X} to {:X}, into player {:X}'s range; sent to them", cServerId, acBefore.Cell.BaseId, acNow.Cell.BaseId,
                         pPlayer->GetId());
        }
    }
}

void CharacterService::OnFactionsChanges(const PacketEvent<RequestFactionsChanges>& acMessage) const noexcept
{
    OwnerView<CharacterComponent> view(m_world, acMessage.GetSender());

    auto& message = acMessage.Packet;

    for (auto& [id, factions] : message.Changes)
    {
        auto it = view.find(static_cast<entt::entity>(id));

        if (it == std::end(view) || view.get<OwnerComponent>(*it).GetOwner() != acMessage.pPlayer)
            continue;

        auto& characterComponent = view.get<CharacterComponent>(*it);
        characterComponent.FactionsContent = factions;
        characterComponent.SetDirtyFactions(true);
    }
}

void CharacterService::OnMountRequest(const PacketEvent<MountRequest>& acMessage) const noexcept
{
    const auto& message = acMessage.Packet;
    const entt::entity cRiderEntity = static_cast<entt::entity>(message.RiderId);
    const entt::entity cMountEntity = static_cast<entt::entity>(message.MountId);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto riderIt = view.find(cRiderEntity);
    const auto mountIt = view.find(cMountEntity);

    if (riderIt == view.end() || mountIt == view.end() || cRiderEntity == cMountEntity)
    {
        spdlog::info("Rejected mount request from player {:X} because rider {:X} or mount {:X} is invalid", acMessage.pPlayer->GetId(), message.RiderId, message.MountId);
        return;
    }

    if (!view.get<CharacterComponent>(*mountIt).IsMount())
    {
        spdlog::warn("Rejected mount request from player {:X} because actor {:X} is not a mount", acMessage.pPlayer->GetId(), message.MountId);
        return;
    }

    const auto& riderOwner = view.get<OwnerComponent>(*riderIt);
    const auto& mountOwner = view.get<OwnerComponent>(*mountIt);
    if (riderOwner.GetOwner() != acMessage.pPlayer || riderOwner.OwnershipEpoch != message.RiderOwnershipEpoch || mountOwner.OwnershipEpoch != message.MountOwnershipEpoch)
    {
        spdlog::info(
            "Rejected stale mount request from player {:X} for rider {:X} at epoch {} and mount {:X} at epoch {}; current epochs are {} and {}",
            acMessage.pPlayer->GetId(), message.RiderId, message.RiderOwnershipEpoch, message.MountId, message.MountOwnershipEpoch,
            riderOwner.OwnershipEpoch, mountOwner.OwnershipEpoch);
        return;
    }

    const auto& mountCell = view.get<CellIdComponent>(*mountIt);
    if (!acMessage.pPlayer->GetCellComponent().IsInRange(mountCell, view.get<CharacterComponent>(*mountIt).IsDragon()))
    {
        spdlog::info("Rejected mount request from player {:X} because mount {:X} is out of range", acMessage.pPlayer->GetId(), message.MountId);
        return;
    }

    if (!TransferOwnership(acMessage.pPlayer, *mountIt, OwnershipTransferReason::Mount))
        return;

    NotifyMount notify;
    notify.RiderId = message.RiderId;
    notify.MountId = message.MountId;

    if (!GameServer::Get()->SendToPlayersInRange(notify, cMountEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
    else
        spdlog::info("Mount: rider {:X} mounts {:X}; told the players in range", message.RiderId, message.MountId);
}

void CharacterService::OnNewPackageRequest(const PacketEvent<NewPackageRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    NotifyNewPackage notify;
    notify.ActorId = message.ActorId;
    notify.PackageId = message.PackageId;

    const entt::entity cEntity = static_cast<entt::entity>(message.ActorId);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::OnRequestRespawn(const PacketEvent<RequestRespawn>& acMessage) const noexcept
{
    auto view = m_world.view<OwnerComponent, CharacterComponent>();
    auto it = view.find(static_cast<entt::entity>(acMessage.Packet.ActorId));
    if (it == view.end())
    {
        spdlog::warn("No OwnerComponent found for actor id {:X}", acMessage.Packet.ActorId);
        return;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);

    // Replay cache needs to be cleared when a character respawns
    if (auto* pAnimationComponent = m_world.try_get<AnimationComponent>(*it))
        pAnimationComponent->ActionsReplayCache.Clear();

    if (ownerComponent.GetOwner() == acMessage.pPlayer)
    {
        if (!acMessage.Packet.AppearanceBuffer.empty())
        {
            auto& characterComponent = view.get<CharacterComponent>(*it);
            characterComponent.SaveBuffer = acMessage.Packet.AppearanceBuffer;
            characterComponent.ChangeFlags = acMessage.Packet.ChangeFlags;
            if (!acMessage.Packet.FaceTints.Entries.empty())
                characterComponent.FaceTints = acMessage.Packet.FaceTints;
            // Only a player's own character renames that player.
            if (!acMessage.Packet.Username.empty() && characterComponent.IsPlayer() && characterComponent.PlayerId == static_cast<int32_t>(acMessage.pPlayer->GetId()))
                m_world.GetPlayerService().Rename(*acMessage.pPlayer, acMessage.Packet.Username);
            spdlog::info("Respawn: player {}'s character {:X} sent a new look; its copies in the other games are rebuilt", acMessage.pPlayer->GetId(), acMessage.Packet.ActorId);
        }

        NotifyRespawn notify;
        notify.ActorId = acMessage.Packet.ActorId;

        if (!GameServer::Get()->SendToPlayersInRange(notify, *it, acMessage.GetSender()))
            spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
    }
    else
    {
        CharacterSpawnRequest message;
        Serialize(m_world, *it, &message);

        acMessage.GetSender()->Send(message);
    }
}

void CharacterService::OnSyncExperienceRequest(const PacketEvent<SyncExperienceRequest>& acMessage) const noexcept
{
    if (!bEnableXpSync)
        return;

    NotifySyncExperience notify;
    notify.Experience = acMessage.Packet.Experience;

    const auto& partyComponent = acMessage.pPlayer->GetParty();
    GameServer::Get()->SendToParty(notify, partyComponent, acMessage.GetSender());
}

void CharacterService::OnDialogueRequest(const PacketEvent<DialogueRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    NotifyDialogue notify{};
    notify.ServerId = message.ServerId;
    notify.SoundFilename = message.SoundFilename;
    notify.SceneId = message.SceneId;
    notify.ScenePhase = message.ScenePhase;

    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::OnSubtitleRequest(const PacketEvent<SubtitleRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    NotifySubtitle notify{};
    notify.ServerId = message.ServerId;
    notify.Text = message.Text;
    notify.SceneId = message.SceneId;
    notify.ScenePhase = message.ScenePhase;

    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::CreateCharacter(const PacketEvent<AssignCharacterRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    const auto gameId = message.ReferenceId;
    const auto baseId = message.FormId;

    const auto cEntity = m_world.create();
    const auto isTemporary = gameId.ModId == std::numeric_limits<uint32_t>::max();
    const auto isPlayer = (gameId.ModId == 0 && gameId.BaseId == 0x14);
    const auto isCustom = isPlayer || isTemporary;

    // For player characters and temporary forms
    if (!isCustom)
    {
        m_world.emplace<FormIdComponent>(cEntity, gameId.BaseId, gameId.ModId);
    }
    else if (baseId != GameId{} && !isTemporary)
    {
        m_world.destroy(cEntity);
        spdlog::warn("Unexpected NpcId, player {:x} might be forging packets", acMessage.pPlayer->GetConnectionId());
        return;
    }

    auto* const pServer = GameServer::Get();

    m_world.emplace<OwnerComponent>(cEntity, acMessage.pPlayer);

    auto& cellIdComponent = m_world.emplace<CellIdComponent>(cEntity, message.CellId);
    if (message.WorldSpaceId != GameId{})
    {
        cellIdComponent.WorldSpaceId = message.WorldSpaceId;
        cellIdComponent.CenterCoords = GridCellCoords::CalculateGridCellCoords(message.Position);
    }

    auto& characterComponent = m_world.emplace<CharacterComponent>(cEntity);
    characterComponent.ChangeFlags = message.ChangeFlags;
    characterComponent.SaveBuffer = std::move(message.AppearanceBuffer);
    characterComponent.BaseId = FormIdComponent(message.FormId);
    // Client-authoritative like BaseId; worst case a forged id changes which NPC identity renders.
    if (message.LeveledNpcPickId != GameId{})
        characterComponent.LeveledNpcPickId = FormIdComponent(message.LeveledNpcPickId);

    if (characterComponent.LeveledNpcPickId)
        spdlog::debug("Stored leveled NPC pick {:x}:{:x} for FormId {:x}:{:x}", message.LeveledNpcPickId.ModId, message.LeveledNpcPickId.BaseId, gameId.ModId, gameId.BaseId);
    characterComponent.FaceTints = message.FaceTints;
    characterComponent.FactionsContent = message.FactionsContent;
    characterComponent.SetDead(message.CurrentActorData.IsDead);
    // Announced by a game that saw it come back from a death (ActorValueService::OnDeathStateChange): announced again, it keeps that.
    characterComponent.SetRevivedSinceDeath(!message.CurrentActorData.IsDead && message.CurrentActorData.RevivedSinceDeath);
    characterComponent.SetPlayer(isPlayer);
    characterComponent.SetWeaponDrawn(message.CurrentActorData.IsWeaponDrawn);
    characterComponent.SetDragon(message.IsDragon);
    characterComponent.SetMount(message.IsMount);
    characterComponent.SetPlayerSummon(message.IsPlayerSummon);
    // Only a temporary actor: a placed reference is one and the same in every game already.
    if (isTemporary && message.QuestAlias.IsSet())
    {
        characterComponent.QuestAlias = message.QuestAlias;
        characterComponent.QuestAliasMadeBy = acMessage.pPlayer->GetId();
    }

    // Known before anyone else is sent the character, so no other game ever shows her on its own reference.
    if (!isCustom && message.IsFollower && !message.CurrentActorData.IsDead)
    {
        m_world.get<OwnerComponent>(cEntity).FollowerOfPlayerId = acMessage.pPlayer->GetId();
        spdlog::info("Follower: actor {:X} is now player {:X}'s", World::ToInteger(cEntity), acMessage.pPlayer->GetId());
    }

    auto& inventoryComponent = m_world.emplace<InventoryComponent>(cEntity);
    inventoryComponent.Content = message.CurrentActorData.InitialInventory;

    auto& actorValuesComponent = m_world.emplace<ActorValuesComponent>(cEntity);
    actorValuesComponent.CurrentActorValues = message.CurrentActorData.InitialActorValues;

    spdlog::debug("FormId: {:x}:{:x} - NpcId: {:x}:{:x} assigned to {:x}", gameId.ModId, gameId.BaseId, baseId.ModId, baseId.BaseId, acMessage.pPlayer->GetConnectionId());

    auto& movementComponent = m_world.emplace<MovementComponent>(cEntity);
    movementComponent.Tick = pServer->GetTick();
    movementComponent.Position = message.Position;
    movementComponent.Rotation = {message.Rotation.x, 0.f, message.Rotation.y};

    m_world.emplace<AnimationComponent>(cEntity);

    // If this is a player character store a ref and trigger an event
    if (isPlayer)
    {
        const auto pPlayer = acMessage.pPlayer;

        pPlayer->SetCharacter(cEntity);
        pPlayer->GetQuestLogComponent().QuestContent = message.QuestContent;
        characterComponent.PlayerId = pPlayer->GetId();

        auto& dispatcher = m_world.GetDispatcher();
        dispatcher.trigger(PlayerEnterWorldEvent(pPlayer));
    }

    AssignCharacterResponse response{};
    response.Cookie = message.Cookie;
    response.Owner = true;
    PopulateAssignmentResponse(cEntity, response);

    pServer->Send(acMessage.pPlayer->GetConnectionId(), response);

    auto& dispatcher = m_world.GetDispatcher();
    dispatcher.trigger(CharacterSpawnedEvent(cEntity));
}

void CharacterService::PopulateAssignmentResponse(const entt::entity aEntity, AssignCharacterResponse& aResponse) const noexcept
{
    aResponse.ServerId = World::ToInteger(aEntity);

    if (const auto* pOwnerComponent = m_world.try_get<OwnerComponent>(aEntity))
    {
        aResponse.OwnershipEpoch = pOwnerComponent->OwnershipEpoch;
        aResponse.FollowerOfPlayerId = ConnectedFollowerPlayer(m_world, *pOwnerComponent);
    }

    if (const auto* pActorValuesComponent = m_world.try_get<ActorValuesComponent>(aEntity))
        aResponse.AllActorValues = pActorValuesComponent->CurrentActorValues;

    if (const auto* pInventoryComponent = m_world.try_get<InventoryComponent>(aEntity))
        aResponse.CurrentInventory = pInventoryComponent->Content;

    if (const auto* pCharacterComponent = m_world.try_get<CharacterComponent>(aEntity))
    {
        aResponse.FactionsContent = pCharacterComponent->FactionsContent;
        aResponse.PlayerId = pCharacterComponent->PlayerId;
        aResponse.IsDead = pCharacterComponent->IsDead();
        aResponse.RevivedSinceDeath = pCharacterComponent->IsRevivedSinceDeath();
        aResponse.IsWeaponDrawn = pCharacterComponent->IsWeaponDrawn();
        aResponse.LeveledNpcPickId = pCharacterComponent->LeveledNpcPickId.Id;

        if (pCharacterComponent->LeveledNpcPickId)
        {
            spdlog::debug(
                "Including leveled NPC pick in assignment response for actor {:X}, pick: {:x}:{:x}, owner: {}, epoch: {}",
                aResponse.ServerId,
                aResponse.LeveledNpcPickId.ModId,
                aResponse.LeveledNpcPickId.BaseId,
                aResponse.Owner,
                aResponse.OwnershipEpoch);
        }
    }

    if (const auto* pMovementComponent = m_world.try_get<MovementComponent>(aEntity))
        aResponse.Position = pMovementComponent->Position;

    if (const auto* pCellIdComponent = m_world.try_get<CellIdComponent>(aEntity))
    {
        aResponse.CellId = pCellIdComponent->Cell;
        aResponse.WorldSpaceId = pCellIdComponent->WorldSpaceId;
    }

    if (auto* pAnimationComponent = m_world.try_get<AnimationComponent>(aEntity))
        aResponse.ActionsToReplay = pAnimationComponent->ActionsReplayCache.FormRefinedReplayChain();
}

const char* CharacterService::GetOwnershipTransferReasonName(const OwnershipTransferReason aReason) noexcept
{
    switch (aReason)
    {
    case OwnershipTransferReason::LeaderClaim:
        return "party leader claim";
    case OwnershipTransferReason::Mount:
        return "mounting";
    case OwnershipTransferReason::Relinquish:
        return "owner relinquished control";
    case OwnershipTransferReason::OwnerUnavailable:
        return "owner became unavailable";
    case OwnershipTransferReason::KillingBlow:
        return "killing blow on a protected NPC";
    case OwnershipTransferReason::HeldInHand:
        return "claim of an NPC in a player's hand";
    }

    return "unknown reason";
}

bool CharacterService::CanClaimOwnership(Player* apPlayer, const entt::entity aEntity, const uint32_t aExpectedOwnershipEpoch, const OwnershipTransferReason aReason,
                                         const bool aFollower) const noexcept
{
    const uint32_t serverId = World::ToInteger(aEntity);
    const char* pReasonName = GetOwnershipTransferReasonName(aReason);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto it = view.find(aEntity);
    if (it == view.end())
    {
        spdlog::info("Rejected {} from player {:X} because actor {:X} is unavailable", pReasonName, apPlayer->GetId(), serverId);
        return false;
    }
    // A temporary actor (no form id on the server) can be claimed only as a dead body, so others can drag it.
    // Or for a killing blow, which makes it one.
    if (!m_world.try_get<FormIdComponent>(aEntity) && !view.get<CharacterComponent>(*it).IsDead() && aReason != OwnershipTransferReason::KillingBlow)
    {
        spdlog::info("Rejected {} from player {:X} because actor {:X} is temporary and alive", pReasonName, apPlayer->GetId(), serverId);
        return false;
    }

    const auto& ownerComponent = view.get<OwnerComponent>(*it);
    const auto& characterComponent = view.get<CharacterComponent>(*it);
    const auto& cellIdComponent = view.get<CellIdComponent>(*it);
    Player* const pCurrentOwner = ownerComponent.GetOwner();
    const uint32_t currentOwnerId = pCurrentOwner ? pCurrentOwner->GetId() : 0;

    // Logged at info so a refused claim on a dragged body says why (live-body-grab).
    const auto reject = [&](const char* apReason)
    {
        spdlog::info("Rejected {} from player {:X} for {} {:X}: {} (requested epoch {}, current owner {:X}, current epoch {})", pReasonName, apPlayer->GetId(),
                     characterComponent.IsDead() ? "dead body" : "actor", serverId, apReason, aExpectedOwnershipEpoch, currentOwnerId, ownerComponent.OwnershipEpoch);
        return false;
    };

    if (aExpectedOwnershipEpoch == 0 || ownerComponent.OwnershipEpoch != aExpectedOwnershipEpoch)
        return reject("the ownership epoch is stale");

    if (!pCurrentOwner || pCurrentOwner == apPlayer)
        return reject("the player already owns the actor");

    if (characterComponent.IsMount() || characterComponent.IsPlayer())
        return reject("the actor cannot be claimed");

    // Not for the leader's claim: its game claims only actors loaded next to it, wherever the server last had them.
    if (aReason != OwnershipTransferReason::LeaderClaim && !apPlayer->GetCellComponent().IsInRange(cellIdComponent, characterComponent.IsDragon()))
        return reject("the actor is out of range");

    // A living follower stays with its player's game while that player is connected, whoever else has her in a save.
    // Her body goes to whoever grabs it, as anybody's does.
    if (const uint32_t cFollowerOf = ConnectedFollowerPlayer(m_world, ownerComponent); !characterComponent.IsDead() && cFollowerOf && cFollowerOf != apPlayer->GetId())
        return reject("it is another player's follower");

    // A flying dragon stays with its owner until it lands or dies; flight is not handed over and it would fall.
    if (characterComponent.IsDragon() && pCurrentOwner && pCurrentOwner != apPlayer)
        if (const auto* pMovement = m_world.try_get<MovementComponent>(aEntity); pMovement && pMovement->Flying)
            return reject("it is a dragon flying in its owner's game");

    // A player's killing blow on a protected NPC: the game lets only its own player kill one, so it goes to the killer's game.
    // Party or not, leader or not; another player's follower was refused above.
    if (aReason == OwnershipTransferReason::KillingBlow)
        return characterComponent.IsDead() ? reject("it is already dead") : true;

    // A dead body goes to whoever grabs it, party or not, since only the owner sends its bones.
    // The epoch check above settles two players grabbing at once.
    if (characterComponent.IsDead())
        return true;

    // A living NPC in a player's hand goes to that player's game, party or not, as a body does.
    // The epoch check above settles two hands taking it at once.
    if (aReason == OwnershipTransferReason::HeldInHand)
        return true;

    auto& partyService = m_world.GetPartyService();
    if (!partyService.IsPlayerInParty(apPlayer) || (!aFollower && !partyService.IsPlayerLeader(apPlayer)))
        return reject(aFollower ? "the player is not in a party" : "the player is not the party leader");

    PartyService::Party* const pParty = partyService.GetPlayerParty(apPlayer);
    if (!pParty || std::find(pParty->Members.begin(), pParty->Members.end(), pCurrentOwner) == pParty->Members.end())
        return reject("the current owner is not in the party");

    return true;
}

bool CharacterService::TransferOwnership(Player* apPlayer, const entt::entity aEntity, const OwnershipTransferReason aReason, const bool aResetInvalidOwners) const noexcept
{
    const char* pReasonName = GetOwnershipTransferReasonName(aReason);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto it = view.find(aEntity);
    if (!apPlayer || it == view.end())
    {
        spdlog::warn("Cannot transfer ownership of actor {:X} for {} because the target is invalid", World::ToInteger(aEntity), pReasonName);
        return false;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);
    Player* const pOldOwner = ownerComponent.GetOwner();
    if (pOldOwner == apPlayer)
        return true;

    const uint32_t oldOwnerId = pOldOwner ? pOldOwner->GetId() : 0;
    const uint32_t oldEpoch = ownerComponent.OwnershipEpoch;
    uint32_t newEpoch = oldEpoch + 1;
    if (newEpoch == 0)
        newEpoch = 1;

    NotifyOwnershipTransfer notify{};
    notify.ServerId = World::ToInteger(aEntity);
    notify.OwnerPlayerId = apPlayer->GetId();
    notify.OwnershipEpoch = newEpoch;
    notify.CurrentActorData = BuildActorData(aEntity);
    notify.LeveledNpcPickId = view.get<CharacterComponent>(*it).LeveledNpcPickId.Id;
    // The fight its last owner reported, so the new owner's game carries it on instead of starting the character's AI afresh.
    notify.CombatTarget = m_world.GetPresenceService().FightOf(aEntity);

    ownerComponent.SetOwner(apPlayer);
    ownerComponent.OwnershipEpoch = newEpoch;
    // The new owner's reports are ordered on its own clock, which may run a little behind the old owner's.
    if (auto* pMovement = m_world.try_get<MovementComponent>(aEntity))
        pMovement->Tick = 0;
    if (aResetInvalidOwners)
        ownerComponent.InvalidOwners.clear();

    if (!GameServer::Get()->SendToPlayersInRange(notify, aEntity, pOldOwner))
        spdlog::error("Failed to broadcast ownership transfer for actor {:X}", notify.ServerId);

    // The former owner may already be out of range, so notify it directly as well.
    if (pOldOwner)
        pOldOwner->Send(notify);

    // Also tell the new owner directly when the actor is out of its range (a leader's claim), or it never sends for it.
    if (apPlayer != pOldOwner && !apPlayer->GetCellComponent().IsInRange(view.get<CellIdComponent>(*it), view.get<CharacterComponent>(*it).IsDragon()))
        apPlayer->Send(notify);

    spdlog::info(
        "Transferred ownership of actor {:X} from player {:X} to player {:X} for {} (epoch {} to {}){}",
        notify.ServerId, oldOwnerId, notify.OwnerPlayerId, pReasonName, oldEpoch, newEpoch,
        notify.CombatTarget ? fmt::format("; it fights actor {:X}", notify.CombatTarget) : std::string());

    return true;
}

void CharacterService::TransferToNextOwner(const entt::entity aEntity, const OwnershipTransferReason aReason) const noexcept
{
    const char* pReasonName = GetOwnershipTransferReasonName(aReason);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto it = view.find(aEntity);
    if (it == view.end())
    {
        spdlog::warn("Cannot select a new owner for actor {:X} after {} because the actor is missing", World::ToInteger(aEntity), pReasonName);
        return;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);
    const auto& characterComponent = view.get<CharacterComponent>(*it);
    const auto& cellIdComponent = view.get<CellIdComponent>(*it);

    // A living follower is never run by another game.
    // Left behind, she stays her player's while somebody can see her: her copy stands there until her game takes her up again when she loads.
    // With her player gone, or nobody near, she is removed, and each game has its own reference again.
    const Player* pOwner = ownerComponent.GetOwner();
    if (pOwner && !characterComponent.IsDead() && ConnectedFollowerPlayer(m_world, ownerComponent) == pOwner->GetId())
    {
        bool seen = false;
        for (Player* pPlayer : m_world.GetPlayerManager())
            seen = seen || (pPlayer != pOwner && !pPlayer->IsWatcher() && pPlayer->GetCellComponent().IsInRange(cellIdComponent, characterComponent.IsDragon()));
        if (aReason == OwnershipTransferReason::Relinquish && seen)
        {
            spdlog::info("Follower: actor {:X} left behind by player {:X}; stays theirs and stands where she is", World::ToInteger(aEntity), pOwner->GetId());
            return;
        }
        spdlog::info("Follower: actor {:X} removed after {}: nobody else runs player {:X}'s follower", World::ToInteger(aEntity), pReasonName, pOwner->GetId());
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(aEntity)));
        return;
    }

    // Declined owners are kept, so the actor cannot bounce between unloaded clients.
    for (Player* pPlayer : m_world.GetPresenceService().NextOwners(aEntity, ownerComponent, cellIdComponent, characterComponent.IsDragon(), std::chrono::steady_clock::now()))
        if (TransferOwnership(pPlayer, aEntity, aReason, false))
            return;

    spdlog::info("Removing actor {:X} after {} because no eligible owner remains", World::ToInteger(aEntity), pReasonName);
    m_world.GetPresenceService().LogRemovalWhileSeen(aEntity, pReasonName);
    m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(aEntity)));
}

ActorData CharacterService::BuildActorData(const entt::entity acEntity) const noexcept
{
    ActorData actorData{};

    const auto* pActorValuesComponent = m_world.try_get<ActorValuesComponent>(acEntity);
    if (pActorValuesComponent)
    {
        actorData.InitialActorValues = pActorValuesComponent->CurrentActorValues;
    }

    const auto* pInventoryComponent = m_world.try_get<InventoryComponent>(acEntity);
    if (pInventoryComponent)
    {
        actorData.InitialInventory = pInventoryComponent->Content;
    }

    actorData.IsDead = false;
    const auto* pCharacterComponent = m_world.try_get<CharacterComponent>(acEntity);
    if (pCharacterComponent)
    {
        actorData.IsDead = pCharacterComponent->IsDead();
        actorData.IsWeaponDrawn = pCharacterComponent->IsWeaponDrawn();
        actorData.RevivedSinceDeath = pCharacterComponent->IsRevivedSinceDeath();
    }

    return actorData;
}

void CharacterService::ProcessFactionsChanges() const noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenSnapshots = 2000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenSnapshots)
        return;

    lastSendTimePoint = now;

    const auto characterView = m_world.view<CellIdComponent, CharacterComponent, OwnerComponent>();

    TiltedPhoques::Map<Player*, NotifyFactionsChanges> messages;

    for (auto entity : characterView)
    {
        auto& characterComponent = characterView.get<CharacterComponent>(entity);
        auto& cellIdComponent = characterView.get<CellIdComponent>(entity);
        auto& ownerComponent = characterView.get<OwnerComponent>(entity);

        // If we have nothing new to send skip this
        if (!characterComponent.IsDirtyFactions())
            continue;

        for (auto pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer == ownerComponent.GetOwner())
                continue;

            if (!cellIdComponent.IsInRange(pPlayer->GetCellComponent(), characterComponent.IsDragon()))
                continue;

            auto& message = messages[pPlayer];
            auto& change = message.Changes[World::ToInteger(entity)];

            change = characterComponent.FactionsContent;
        }

        characterComponent.SetDirtyFactions(false);
    }

    for (auto [pPlayer, message] : messages)
    {
        if (!message.Changes.empty())
            pPlayer->Send(message);
    }
}

void CharacterService::OnClashRequest(const PacketEvent<ClashRequest>& acMessage) const noexcept
{
    const ClashRequest& packet = acMessage.Packet;
    const auto character = acMessage.pPlayer->GetCharacter();
    const auto other = static_cast<entt::entity>(packet.OtherId);
    if (!character || !m_world.valid(other))
        return;

    NotifyClash notify{};
    notify.FromId = World::ToInteger(*character);
    notify.OtherId = packet.OtherId;
    notify.OtherSide = packet.OtherSide;
    notify.OwnSide = packet.OwnSide;
    notify.Point = packet.Point;
    notify.Speed = packet.Speed;
    notify.Tick = packet.Tick;
    // To everyone near the weapon that was met, its owner included, but not back to the sender.
    if (!GameServer::Get()->SendToPlayersInRange(notify, other, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::OnArrowNockedRequest(const PacketEvent<ArrowNockedRequest>& acMessage) const noexcept
{
    // Always the sender's own character: a player can only say what is on their own bow.
    const auto character = acMessage.pPlayer->GetCharacter();
    if (!character || !m_world.valid(*character))
        return;

    NotifyArrowNocked notify{};
    notify.ServerId = World::ToInteger(*character);
    notify.Nocked = acMessage.Packet.Nocked;
    notify.InHand = acMessage.Packet.InHand;
    notify.HandSide = acMessage.Packet.HandSide;
    notify.HandOffset = acMessage.Packet.HandOffset;
    notify.HandRotation = acMessage.Packet.HandRotation;
    if (!GameServer::Get()->SendToPlayersInRange(notify, *character, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}
