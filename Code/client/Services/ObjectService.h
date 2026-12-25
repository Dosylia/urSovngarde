#pragma once

#include <Events/EventDispatcher.h>
#include <Games/Events.h>
#include <Services/LockSendRules.h>

struct ServerTimeSettings;
struct DisconnectedEvent;
struct World;
struct ActivateEvent;
struct TransportService;
struct NotifyActivate;
struct LockChangeEvent;
struct NotifyLockChange;
struct CellChangeEvent;
struct ScriptAnimationEvent;
struct AssignObjectsResponse;
struct NotifyScriptAnimation;
struct ReferenceEnableEvent;
struct NotifyReferenceEnable;
struct ScriptDoorEvent;
struct UpdateEvent;

/**
 * @brief Handles objects in the environment.
 */
class ObjectService final : public BSTEventSink<TESActivateEvent>
{
public:
    ObjectService(World&, entt::dispatcher&, TransportService&);

    // The leader's switch of a placed actor another plugin handed over, for every game of the party.
    void SwitchActor(uint32_t aFormId, bool aEnabled) noexcept;

    /**
     * Tell whether this game's scripts moved a door while it does not lead the party, so the door stays where they put it here.
     *
     * @param aFormId The door's form id.
     * @return True for such a door.
     */
    [[nodiscard]] bool IsDoorMovedHere(uint32_t aFormId) const noexcept { return m_doorsMovedHere.contains(aFormId); }

private:
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnCellChange(const CellChangeEvent&) noexcept;
    void OnAssignObjectsResponse(const AssignObjectsResponse&) noexcept;
    /**
     * An activation in this game: run it when it was held back to be run here, and send it when one of this game's own actors made it.
     * A copy's activation is not sent, as its owner's game reports its own.
     * An activation whose object or user the game deleted before this update is dropped.
     *
     * @param acEvent The activation: the object, who used it, and a door's state before it.
     */
    void OnActivate(const ActivateEvent& acEvent) noexcept;
    void OnActivateNotify(const NotifyActivate&) noexcept;
    /**
     * Send a lock this game set to the other players, when its cell is loaded here and its state is not the one last known (LockSendRules).
     * Every lock the game sets is remembered, sent or not, so a later change is judged against the lock as it really is.
     *
     * @param acEvent The lock as the game set it, and whether its cell was loaded then.
     */
    void OnLockChange(const LockChangeEvent& acEvent) noexcept;
    /**
     * Set a lock as another game has it, and remember that state, so a later re-lock here to the same state is not sent.
     *
     * @param acMessage The lock as the other game set it.
     */
    void OnLockChangeNotify(const NotifyLockChange& acMessage) noexcept;
    void OnScriptAnimationEvent(const ScriptAnimationEvent&) noexcept;
    void OnNotifyScriptAnimation(const NotifyScriptAnimation&) noexcept;
    /**
     * A reference was switched on or off in this game: send the leader's switch to the party, and let the leader's game announce an actor a member's script switched on.
     * Only the leader's game runs the party's quests (a member cannot start a siege), so only its switches are shared.
     * A member's own switches, including the ones it applies from the leader, stay its own.
     *
     * @param acEvent The reference, and whether it is on now.
     */
    void OnReferenceEnableEvent(const ReferenceEnableEvent& acEvent) noexcept;
    void OnNotifyReferenceEnable(const NotifyReferenceEnable&) noexcept;
    void OnScriptDoorEvent(const ScriptDoorEvent&) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    bool ApplyReferenceEnable(uint32_t aFormId, bool aEnabled) noexcept;

    BSTEventResult OnEvent(const TESActivateEvent*, const EventDispatcher<TESActivateEvent>*) override;

    entt::entity CreateObjectEntity(const uint32_t acFormId, const uint32_t acServerId) noexcept;

    World& m_world;
    TransportService& m_transport;

    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_cellChangeConnection;
    entt::scoped_connection m_onActivateConnection;
    entt::scoped_connection m_activateConnection;
    entt::scoped_connection m_lockChangeConnection;
    entt::scoped_connection m_lockChangeNotifyConnection;
    entt::scoped_connection m_assignObjectConnection;
    entt::scoped_connection m_scriptAnimationConnection;
    entt::scoped_connection m_scriptAnimationNotifyConnection;
    entt::scoped_connection m_referenceEnableConnection;
    entt::scoped_connection m_referenceEnableNotifyConnection;
    entt::scoped_connection m_scriptDoorConnection;
    entt::scoped_connection m_updateConnection;

    // References this game's scripts switched while it leads the party, sent at the next update: form id and enabled, in order.
    Vector<std::pair<uint32_t, bool>> m_enableChanges;
    // The leader's switches for references not in this game yet (their cell not loaded), tried again every 2 s.
    Map<uint32_t, bool> m_enableWaiting;
    double m_enableRetry = 0.0;
    // Doors this game's scripts moved while it does not lead the party, by form id.
    // The state the server keeps follows only uses of a door, so it does not know of these.
    Set<uint32_t> m_doorsMovedHere;
    // Each lock's state as last set here, heard from another game, or given by the server at a cell entry, this session, by form id (LockSendRules).
    // A re-lock here to the state another game set is then the state already known, and is not sent.
    Map<uint32_t, LockSendRules::LockState> m_lockKnown;
};
