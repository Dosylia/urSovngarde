#pragma once

#include <Events/PacketEvent.h>

struct World;
struct PlayerLeaveCellEvent;
struct PlayerLeaveEvent;
struct ActivateRequest;
struct LockChangeRequest;
struct AssignObjectsRequest;
struct ScriptAnimationRequest;
struct RequestReferenceEnable;
struct RequestTurningPiece;

/**
 * @brief Manages (interactive) objects and relays interactions with said objects.
 */
class ObjectService
{
public:
    ObjectService(World& aWorld, entt::dispatcher& aDispatcher);

private:
    void OnPlayerLeaveCellEvent(const PlayerLeaveCellEvent& acEvent) noexcept;
    void OnAssignObjectsRequest(const PacketEvent<AssignObjectsRequest>&) noexcept;
    void OnActivate(const PacketEvent<ActivateRequest>&) const noexcept;
    void OnLockChange(const PacketEvent<LockChangeRequest>&) const noexcept;
    void OnScriptAnimationRequest(const PacketEvent<ScriptAnimationRequest>&) noexcept;
    void OnReferenceEnableRequest(const PacketEvent<RequestReferenceEnable>&) noexcept;
    /**
     * Keep where a piece of a puzzle stands, and bring the games that have it elsewhere to that.
     * One that counts goes to everyone near it, the sender too, so two players who use it together end with the same.
     * One a game decided always counts, and one as found on coming in as TurningPieceRecord::GivesWayTo says; otherwise the sender is told where it stands.
     * A gate that something else than the puzzle moved is no longer kept.
     *
     * @param acMessage The piece, where it stands in the sender's game, and why it is sent.
     */
    void OnTurningPiece(const PacketEvent<RequestTurningPiece>& acMessage) const noexcept;
    /**
     * Forget where the pieces of puzzles stand once the last player leaves, watchers aside: the next session may play another save.
     *
     * @param acEvent The player who leaves.
     */
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) const noexcept;

    World& m_world;

    entt::scoped_connection m_leaveCellConnection;
    entt::scoped_connection m_assignObjectConnection;
    entt::scoped_connection m_activateConnection;
    entt::scoped_connection m_lockChangeConnection;
    entt::scoped_connection m_scriptAnimationConnection;
    entt::scoped_connection m_referenceEnableConnection;
    entt::scoped_connection m_turningPieceConnection;
    entt::scoped_connection m_leaveConnection;
};
