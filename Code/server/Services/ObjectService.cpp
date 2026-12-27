#include <Services/ObjectService.h>

#include <GameServer.h>
#include <World.h>
#include <Components.h>

#include <Events/CharacterRemoveEvent.h>
#include <Events/PlayerLeaveCellEvent.h>
#include <Events/PlayerLeaveEvent.h>

#include <Messages/ActivateRequest.h>
#include <Messages/NotifyActivate.h>
#include <Messages/LockChangeRequest.h>
#include <Messages/NotifyLockChange.h>
#include <Messages/AssignObjectsRequest.h>
#include <Messages/AssignObjectsResponse.h>
#include <Messages/ScriptAnimationRequest.h>
#include <Messages/NotifyScriptAnimation.h>
#include <Messages/RequestReferenceEnable.h>
#include <Messages/NotifyReferenceEnable.h>
#include <Messages/RequestTurningPiece.h>
#include <Messages/NotifyTurningPiece.h>
#include <Services/PartyService.h>
#include <Structs/DoorState.h>
#include <Structs/TurningPiecePosition.h>
#include <TurningPieceRecord.h>

namespace
{
// A door's state after the last activation the server passed on, kept apart from the per-cell object entities.
// Those are made only from the opener's own cell and go when that cell empties, so a door opened from the next cell over was never kept.
struct DoorRecord
{
    uint8_t State{};
    //! Where its opener stood; the record goes once no player has that place in range.
    CellIdComponent Where{};
};
Map<GameId, DoorRecord> s_doorStates;

// The pieces of puzzles used or found in this session.
Map<GameId, TurningPieceRecord> s_turningPieces;

/**
 * Check if a player's game has the place of an object loaded.
 * Outdoors that is every player near its user, not only those in that very cell: the user's game had it loaded to use it.
 *
 * @param apPlayer The player.
 * @param acObjectCell The object's cell.
 * @param acUserCell Where the player who used it stands.
 * @return True when the object is loaded in that player's game.
 */
bool HasObjectLoaded(const Player* apPlayer, const GameId& acObjectCell, const CellIdComponent& acUserCell) noexcept
{
    const CellIdComponent& cCell = apPlayer->GetCellComponent();
    return cCell.Cell == acObjectCell || (!acUserCell.IsInInteriorCell() && !cCell.IsInInteriorCell() && acUserCell.IsInRange(cCell, false));
}
} // namespace

ObjectService::ObjectService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
{
    m_leaveCellConnection = aDispatcher.sink<PlayerLeaveCellEvent>().connect<&ObjectService::OnPlayerLeaveCellEvent>(this);
    m_assignObjectConnection = aDispatcher.sink<PacketEvent<AssignObjectsRequest>>().connect<&ObjectService::OnAssignObjectsRequest>(this);
    m_activateConnection = aDispatcher.sink<PacketEvent<ActivateRequest>>().connect<&ObjectService::OnActivate>(this);
    m_lockChangeConnection = aDispatcher.sink<PacketEvent<LockChangeRequest>>().connect<&ObjectService::OnLockChange>(this);
    m_scriptAnimationConnection = aDispatcher.sink<PacketEvent<ScriptAnimationRequest>>().connect<&ObjectService::OnScriptAnimationRequest>(this);
    m_referenceEnableConnection = aDispatcher.sink<PacketEvent<RequestReferenceEnable>>().connect<&ObjectService::OnReferenceEnableRequest>(this);
    m_turningPieceConnection = aDispatcher.sink<PacketEvent<RequestTurningPiece>>().connect<&ObjectService::OnTurningPiece>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&ObjectService::OnPlayerLeave>(this);
}

// TODO(cosideci): the cell handling of objects need to be revamped.
// We already store the location and worldspace of the mod through CellIdComponent.
// Clients need a message saying the entity was destroyed.
void ObjectService::OnPlayerLeaveCellEvent(const PlayerLeaveCellEvent& acEvent) noexcept
{
    // A door state nobody can see any more is forgotten: its cell may reset, or a script may move the door, before anyone comes back.
    for (auto it = s_doorStates.begin(); it != s_doorStates.end();)
    {
        bool cSeen = false;
        for (Player* pPlayer : m_world.GetPlayerManager())
            cSeen = cSeen || it->second.Where.IsInRange(pPlayer->GetCellComponent(), false);
        it = cSeen ? std::next(it) : s_doorStates.erase(it);
    }

    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer->GetCellComponent().Cell == acEvent.OldCell)
            return;
    }

    auto objectView = m_world.view<ObjectComponent, CellIdComponent>();
    Vector<entt::entity> toDestroy;

    for (auto entity : objectView)
    {
        const auto& cellIdComponent = objectView.get<CellIdComponent>(entity);

        if (cellIdComponent.Cell != acEvent.OldCell)
            continue;

        toDestroy.push_back(entity);
    }

    for (auto& entity : toDestroy)
    {
        m_world.destroy(entity);
    }
}

// NOTE: this whole system kinda relies on all objects in a cell being static.
// This is fine for containers and doors, but if this system is expanded, think of temporaries.
void ObjectService::OnAssignObjectsRequest(const PacketEvent<AssignObjectsRequest>& acMessage) noexcept
{
    auto view = m_world.view<FormIdComponent, ObjectComponent, InventoryComponent>();

    AssignObjectsResponse response;

    for (const ObjectData& object : acMessage.Packet.Objects)
    {
        const auto iter = std::find_if(
            std::begin(view), std::end(view),
            [view, id = object.Id](auto entity)
            {
                const auto& formIdComponent = view.get<FormIdComponent>(entity);
                return formIdComponent.Id == id;
            });

        if (iter != std::end(view))
        {
            ObjectData objectData;
            objectData.ServerId = World::ToInteger(*iter);

            auto& formIdComponent = view.get<FormIdComponent>(*iter);
            objectData.Id = formIdComponent.Id;

            auto& objectComponent = view.get<ObjectComponent>(*iter);
            objectData.CurrentLockData = objectComponent.CurrentLockData;

            auto& inventoryComponent = view.get<InventoryComponent>(*iter);
            objectData.CurrentInventory = inventoryComponent.Content;

            objectData.IsSenderFirst = false;
            if (const auto cRecord = s_doorStates.find(formIdComponent.Id); cRecord != s_doorStates.end())
                objectData.DoorOpenState = cRecord->second.State;

            response.Objects.push_back(objectData);
        }
        else
        {
            const auto cEntity = m_world.create();

            m_world.emplace<FormIdComponent>(cEntity, object.Id);

            auto& objectComponent = m_world.emplace<ObjectComponent>(cEntity, acMessage.pPlayer);
            objectComponent.CurrentLockData = object.CurrentLockData;

            m_world.emplace<CellIdComponent>(cEntity, object.CellId, object.WorldSpaceId, object.CurrentCoords);
            auto& inventoryComp = m_world.emplace<InventoryComponent>(cEntity);
            inventoryComp.Content = object.CurrentInventory;

            ObjectData objectData;
            objectData.Id = object.Id;
            objectData.ServerId = World::ToInteger(cEntity);
            objectData.IsSenderFirst = true;
            if (const auto cRecord = s_doorStates.find(object.Id); cRecord != s_doorStates.end())
                objectData.DoorOpenState = cRecord->second.State;

            response.Objects.push_back(objectData);
        }
    }

    if (!response.Objects.empty())
        acMessage.pPlayer->Send(response);
}

void ObjectService::OnActivate(const PacketEvent<ActivateRequest>& acMessage) const noexcept
{
    // A door's state is kept, so a player who enters its cell later gets the door as it was left.
    if (const uint8_t cAfter = DoorState::AfterActivation(acMessage.Packet.PreActivationOpenState))
    {
        s_doorStates[acMessage.Packet.Id] = DoorRecord{cAfter, acMessage.pPlayer->GetStandingCell()};
        spdlog::debug("Doors: {:X}:{:X} left in door state {} by an activation", acMessage.Packet.Id.ModId, acMessage.Packet.Id.BaseId, cAfter);
    }

    NotifyActivate notifyActivate;
    notifyActivate.Id = acMessage.Packet.Id;
    notifyActivate.ActivatorId = acMessage.Packet.ActivatorId;
    notifyActivate.PreActivationOpenState = acMessage.Packet.PreActivationOpenState;

    const CellIdComponent cSenderCell = acMessage.pPlayer->GetStandingCell();
    for (auto pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer != acMessage.pPlayer && HasObjectLoaded(pPlayer, acMessage.Packet.CellId, cSenderCell))
            pPlayer->Send(notifyActivate);
    }
}

/**
 * Keep where a piece of a puzzle stands, and bring the games that have it elsewhere to that.
 * One that counts goes to everyone near it, the sender too, so two players who use it together end with the same.
 * One a game decided always counts, and one as found on coming in as TurningPieceRecord::GivesWayTo says; otherwise the sender is told where it stands.
 * A gate that something else than the puzzle moved is no longer kept.
 *
 * @param acMessage The piece, where it stands in the sender's game, and why it is sent.
 */
void ObjectService::OnTurningPiece(const PacketEvent<RequestTurningPiece>& acMessage) const noexcept
{
    const RequestTurningPiece& cPacket = acMessage.Packet;
    if (!TurningPiecePosition::IsValid(cPacket.Position))
        return;
    const auto cKept = s_turningPieces.find(cPacket.Id);
    if (cPacket.Why == RequestTurningPiece::Reason::Forgotten)
    {
        // Another game may have told it anew since.
        if (cKept != s_turningPieces.end() && cKept->second.Position == cPacket.Position)
            s_turningPieces.erase(cKept);
        return;
    }
    const CellIdComponent cSenderCell = acMessage.pPlayer->GetStandingCell();
    NotifyTurningPiece notify{};
    notify.Id = cPacket.Id;

    bool othersHere = false;
    for (const Player* pPlayer : m_world.GetPlayerManager())
        othersHere = othersHere || (pPlayer != acMessage.pPlayer && HasObjectLoaded(pPlayer, cPacket.CellId, cSenderCell));

    const uint32_t cSender = acMessage.pPlayer->GetId();
    const bool cDecided = cPacket.Why == RequestTurningPiece::Reason::Decided;
    const bool cAsked = cPacket.Why == RequestTurningPiece::Reason::Asked;
    if (cKept == s_turningPieces.end() && cAsked)
        return;
    if (cKept != s_turningPieces.end() && !cDecided)
    {
        const bool cStandsRight = cKept->second.Position == cPacket.Position;
        if (cStandsRight || !cKept->second.GivesWayTo(cSender, othersHere))
        {
            notify.Position = cKept->second.Position;
            // One who asks learns from the answer that the gate is shared at all.
            if (!cStandsRight || cAsked)
                acMessage.pPlayer->Send(notify);
            return;
        }
    }

    s_turningPieces[cPacket.Id] = TurningPieceRecord{cPacket.Position, cSender, cDecided};
    notify.Position = cPacket.Position;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (HasObjectLoaded(pPlayer, cPacket.CellId, cSenderCell))
            pPlayer->Send(notify);
    }
}

/**
 * Forget where the pieces of puzzles stand once the last player leaves, watchers aside: the next session may play another save.
 *
 * @param acEvent The player who leaves.
 */
void ObjectService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) const noexcept
{
    if (m_world.GetPlayerManager().ListPlayingIds(acEvent.pPlayer).empty())
        s_turningPieces.clear();
}

void ObjectService::OnLockChange(const PacketEvent<LockChangeRequest>& acMessage) const noexcept
{
    NotifyLockChange notifyLockChange;
    notifyLockChange.Id = acMessage.Packet.Id;
    notifyLockChange.IsLocked = acMessage.Packet.IsLocked;
    notifyLockChange.LockLevel = acMessage.Packet.LockLevel;

    auto objectView = m_world.view<FormIdComponent, ObjectComponent>();

    const auto iter = std::find_if(
        std::begin(objectView), std::end(objectView),
        [objectView, id = acMessage.Packet.Id](auto entity)
        {
            const auto& formIdComponent = objectView.get<FormIdComponent>(entity);
            return formIdComponent.Id == id;
        });

    if (iter != std::end(objectView))
    {
        auto& objectComponent = objectView.get<ObjectComponent>(*iter);
        objectComponent.CurrentLockData.IsLocked = acMessage.Packet.IsLocked;
        objectComponent.CurrentLockData.LockLevel = acMessage.Packet.LockLevel;
    }

    // A locked door is no longer open as an activation left it: a later arrival must not open it.
    if (acMessage.Packet.IsLocked)
        s_doorStates.erase(acMessage.Packet.Id);

    const CellIdComponent cSenderCell = acMessage.pPlayer->GetStandingCell();
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer != acMessage.pPlayer && HasObjectLoaded(pPlayer, acMessage.Packet.CellId, cSenderCell))
            pPlayer->Send(notifyLockChange);
    }
}

void ObjectService::OnScriptAnimationRequest(const PacketEvent<ScriptAnimationRequest>& acMessage) noexcept
{
    auto& packet = acMessage.Packet;

    NotifyScriptAnimation message{};
    message.FormID = packet.FormID;
    message.Animation = packet.Animation;
    message.EventName = packet.EventName;

    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        pPlayer->Send(message);
    }
}

void ObjectService::OnReferenceEnableRequest(const PacketEvent<RequestReferenceEnable>& acMessage) noexcept
{
    // Only the party leader's game runs the quests whose scripts switch the world's references (a siege's camps and barricades).
    // Its members run none of them, so they get the result from here; a member's own switches stay its own.
    auto& partyService = m_world.GetPartyService();
    PartyService::Party* pParty = partyService.GetPlayerParty(acMessage.pPlayer);
    if (!pParty || !partyService.IsPlayerLeader(acMessage.pPlayer) || acMessage.Packet.Changes.empty())
        return;

    // Kept per party, so a member who joins later gets them too (PartyService::SendPartyJoinedEvent).
    for (const auto& change : acMessage.Packet.Changes)
        pParty->ReferenceEnabled[change.Id] = change.Enabled;

    NotifyReferenceEnable notify{};
    notify.Changes = acMessage.Packet.Changes;
    for (Player* pMember : pParty->Members)
    {
        if (pMember != acMessage.pPlayer)
            pMember->Send(notify);
    }

    // A character switched off leaves the server: a spawn sent to a game coming into range would switch it back on there.
    TiltedPhoques::Vector<uint32_t> switchedOff;
    const auto characters = m_world.view<FormIdComponent, CharacterComponent>();
    for (const auto cEntity : characters)
    {
        const auto cSwitch = pParty->ReferenceEnabled.find(characters.get<FormIdComponent>(cEntity).Id);
        if (cSwitch != pParty->ReferenceEnabled.end() && !cSwitch->second)
            switchedOff.push_back(World::ToInteger(cEntity));
    }
    for (const uint32_t cServerId : switchedOff)
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(cServerId));

    // At most one line every 10 s, with how many came since the last.
    static std::chrono::steady_clock::time_point s_nextLog{};
    static size_t s_since = 0;
    s_since += acMessage.Packet.Changes.size();
    if (const auto cNow = std::chrono::steady_clock::now(); cNow >= s_nextLog)
    {
        s_nextLog = cNow + std::chrono::seconds(10);
        spdlog::info("ReferenceEnable: {} reference(s) switched by the leader, player {}, relayed to {} member(s); the party keeps {}", s_since, acMessage.pPlayer->GetId(),
                     pParty->Members.size() - 1, pParty->ReferenceEnabled.size());
        s_since = 0;
    }
}
