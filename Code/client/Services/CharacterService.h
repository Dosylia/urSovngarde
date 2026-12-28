#pragma once
#include "Structs/Inventory.h"
#include "Structs/ActorData.h"
#include <Copies/QuestTwins.h>

struct NotifyClash;
struct NotifyArrowNocked;
struct ActorAddedEvent;
struct ActorRemovedEvent;
struct UpdateEvent;
struct ConnectedEvent;
struct DisconnectedEvent;
struct EquipmentChangeEvent;
struct FormIdComponent;
struct ActionEvent;
struct AssignCharacterResponse;
struct CharacterSpawnRequest;
struct ServerReferencesMoveRequest;
struct NotifyActionEvents;
struct NotifyInventoryChanges;
struct NotifyEquipmentChanges;
struct NotifyFactionsChanges;
struct NotifyRemoveCharacter;
struct NotifyOwnershipTransfer;
struct SpellCastEvent;
struct NotifySpellCast;
struct InterruptCastEvent;
struct NotifyInterruptCast;
struct AddTargetEvent;
struct NotifyAddTarget;
struct ProjectileLaunchedEvent;
struct NotifyProjectileLaunch;
struct MountEvent;
struct NotifyMount;
struct InitPackageEvent;
struct NotifyNewPackage;
struct NotifyRespawn;
struct BeastFormChangeEvent;
struct AddExperienceEvent;
struct NotifySyncExperience;
struct DialogueEvent;
struct NotifyDialogue;
struct SubtitleEvent;
struct NotifySubtitle;
struct NotifyActorTeleport;
struct PartyJoinedEvent;
struct PartyLeadChangedEvent;

struct Actor;
struct World;
struct TransportService;
struct RemoteComponent;
struct InterpolationComponent;

/**
 * @brief Handles actors and players.
 */
struct CharacterService
{
    CharacterService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~CharacterService() noexcept = default;

    TP_NOCOPYMOVE(CharacterService);

    static void DeleteTempActor(const uint32_t aFormId) noexcept;

    // Why this game asks for an actor another game runs: the server has its own rule for each.
    enum class ClaimReason : uint8_t
    {
        // The party leader's claim, the player's own follower, or a body a hand moves.
        Ordinary,
        // This player's killing blow on a protected NPC.
        KillingBlow,
        // A hand of this player holds the living NPC.
        Held
    };

    // Asks the server for an actor another game runs; false when no request went out.
    bool RequestOwnership(uint32_t aFormId, uint32_t aServerId, entt::entity aEntity, ClaimReason aReason = ClaimReason::Ordinary) const noexcept;
    // This player's killing blow on another player's protected NPC: asks for it, and kills it once it is this game's.
    void ClaimForKillingBlow(uint32_t aFormId) noexcept;
    // Revives a dead actor for every game: a copy here is asked for first, and revived once this game owns it.
    void ReviveActor(uint32_t aFormId) noexcept;
    // An actor switched back on soon after it left the server: discovery still knows it and will not find it again.
    void AnnounceAgain(uint32_t aFormId) noexcept;
    // Its life follows its owner's from now on, even where this game's save has it dead.
    void FollowOwnersLife(uint32_t aFormId) noexcept;
    // The leader's game switched this actor on here: that game announces it, and this one waits a few seconds for it.
    void LeaderSwitchedOn(uint32_t aFormId) noexcept;
    /**
     * This game's own script switched an actor on, as a party member: the leader's game, when the leader is here too, gets to announce it first.
     * Both games run the same quest script, and the NPCs near the leader are run by the leader's game.
     *
     * @param aFormId The actor, switched on just now.
     */
    void SwitchedOnByOwnScript(uint32_t aFormId) noexcept;
    // Revives the bodies that asked to while switched off, once they are on and have their 3D.
    void RunRevivalsOnSwitchOn() noexcept;
    /**
     * A loaded game has each reference as its save has it, so what is disabled now is not this game's hiding.
     * One still enabled is hidden again by the ghost checks, and enabling one the save disabled would be wrong.
     * The server is sent what the player now carries, after the inventory changes already waiting to be sent.
     */
    void OnGameLoaded() noexcept;

    void OnActorAdded(const ActorAddedEvent& acEvent) noexcept;
    void OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept;
    void OnUpdate(const UpdateEvent& acUpdateEvent) noexcept;
    void OnConnected(const ConnectedEvent& acConnectedEvent) const noexcept;
    void OnDisconnected(const DisconnectedEvent& acDisconnectedEvent) const noexcept;
    void OnAssignCharacter(const AssignCharacterResponse& acMessage) noexcept;
    /**
     * Make or update this game's copy of a character another game runs, from the server's spawn message.
     * A character already known here is corrected where it went stale.
     * Otherwise its copy is picked or made now (the reference itself, a stand-in or a new actor) and finished once it has its 3D.
     *
     * @param acMessage The spawn message.
     */
    void OnCharacterSpawn(const CharacterSpawnRequest& acMessage) const noexcept;
    void OnReferencesMoveRequest(const ServerReferencesMoveRequest& acMessage) const noexcept;
    void OnNotifyActionEvents(const NotifyActionEvents& acMessage) const noexcept;
    /**
     * Keep an action this game's actor performed, to send with its next movement, or before the actor has its animation component, in its early buffer.
     *
     * @param acActionEvent The action, with its moment on the server's clock.
     */
    void OnActionEvent(const ActionEvent& acActionEvent) const noexcept;
    void OnFactionsChanges(const NotifyFactionsChanges& acEvent) const noexcept;
    void OnOwnershipTransfer(const NotifyOwnershipTransfer& acMessage) noexcept;
    void OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) const noexcept;
    void OnNotifyClash(const NotifyClash& acMessage) const noexcept;
    void OnNotifyArrowNocked(const NotifyArrowNocked& acMessage) const noexcept;
    void SendClashes() noexcept;
    void OnMountEvent(const MountEvent& acEvent) const noexcept;
    void OnNotifyMount(const NotifyMount& acMessage) const noexcept;
    void OnInitPackageEvent(const InitPackageEvent& acEvent) const noexcept;
    void OnNotifyNewPackage(const NotifyNewPackage& acMessage) const noexcept;
    void OnNotifyRespawn(const NotifyRespawn& acMessage) const noexcept;
    void OnBeastFormChange(const BeastFormChangeEvent& acEvent) const noexcept;
    void OnAddExperienceEvent(const AddExperienceEvent& acEvent) noexcept;
    void OnNotifySyncExperience(const NotifySyncExperience& acMessage) noexcept;
    /**
     * Send a line a shared character speaks in this game to the other players, with its scene when it has one.
     * The same line spoken twice within a second goes once.
     *
     * @param acEvent The spoken line.
     */
    void OnDialogueEvent(const DialogueEvent& acEvent) noexcept;
    void OnNotifyDialogue(const NotifyDialogue& acMessage) noexcept;
    /**
     * Send a subtitle a shared character shows in this game to the other players, with its scene when it has one.
     *
     * @param acEvent The subtitle.
     */
    void OnSubtitleEvent(const SubtitleEvent& acEvent) noexcept;
    void OnNotifySubtitle(const NotifySubtitle& acMessage) noexcept;
    void OnNotifyActorTeleport(const NotifyActorTeleport& acMessage) noexcept;
    /**
     * As party leader, take up every actor this game has: another game's are asked for as they come near (ProcessNewEntity).
     */
    void ClaimAllActors() const noexcept;
    /**
     * A party joined as its leader takes over the actors around this player.
     *
     * @param acEvent The party joined.
     */
    void OnPartyJoinedEvent(const PartyJoinedEvent& acEvent) noexcept;
    /**
     * A lead that passed to this player takes over the actors around them, as joining as leader does.
     * The claims wait kLeadTakeoverAfter: a leader who left has its actors handed on after the news of the new lead, and a claim made before is refused.
     *
     * @param acEvent The lead passing to another player.
     */
    void OnPartyLeadChanged(const PartyLeadChangedEvent& acEvent) noexcept;
    /**
     * Claim the actors around this player once a lead taken over is due (OnPartyLeadChanged), and this player still leads.
     */
    void RunLeadTakeover() noexcept;

    /**
     * Bring an actor this game now has into the shared world.
     * Another game's: as party leader, it is asked for once it is near this player and not riding (RunLeaderClaims); this player's own follower at once.
     * This game's own: announced to the server, unless it is a ghost, a removed copy or one given to another player.
     *
     * @param aEntity The actor's entity.
     */
    void ProcessNewEntity(entt::entity aEntity) const noexcept;

#ifdef SKYRIMVR
    /**
     * Take the health off the dead bodies near the player, and lay down one that has stood still over two looks.
     * A dead body with health gets back up, and stands with no ragdoll while the game still lets a player search it; a save keeps it so.
     * A body a spell is raising is left alone: it counts as dead for its first moments, with the health the spell gave it back.
     * From the start of a frame on the main thread: no job is rebuilding a body then.
     */
    void LayDownStandingBodies() noexcept;
#endif
    /**
     * Switch off the copies queued since the last frame (FrameStartSwitchOff): removed copies, and copies whose ragdoll falls away under the ground (FallStop).
     * While a save load is asked for they wait for it, as the load deletes them.
     * Called on the main thread at the start of a frame.
     */
    static void DisableQueuedCopies() noexcept;
    //! Draws or sheathes a remote copy's weapon in two passes, as for a copy that arrives (ApplyCachedWeaponDraws).
    //! aForce: drawn even if the copy's state already says so, as on arrival, for a draw whose animation this game never played.
    void QueueWeaponDraw(const uint32_t aFormId, const bool aDrawn, const bool aForce = false) noexcept
    {
        WeaponDrawData data(aDrawn);
        data.m_correction = !aForce;
        data.m_forced = aForce;
        m_weaponDrawUpdates[aFormId] = data;
    }
    //! Whether a weapon draw or sheathe is queued for that copy.
    [[nodiscard]] bool IsWeaponDrawQueued(const uint32_t aFormId) const noexcept { return m_weaponDrawUpdates.find(aFormId) != m_weaponDrawUpdates.end(); }

private:
    //! False when the cell to move to could not be found.
    bool MoveActor(const Actor* apActor, const GameId& acWorldSpaceId, const GameId& acCellId, const Vector3_NetQuantize& acPosition) const noexcept;

    void RequestServerAssignment(entt::entity aEntity) const noexcept;
    void RunNotAnnounced() const noexcept;
    //! Remember this game's own temporary actors with a server character as the connection ends, to take them back after the next connect.
    void RememberOwnActorsAtDisconnect() const noexcept;
    //! Announce this game's own actors whose characters the server has not sent back since the connect.
    void RunHandedAwayAfterConnect() const noexcept;
    /**
     * Release a tracked actor's server character: handed on to another player, or as deleted when this game did away with it.
     *
     * @param aEntity Its entity.
     * @param aFormId Its form id.
     * @param apActor The actor itself, null once the game has freed it.
     * @param aGoneForEveryone True to release it as deleted whatever its state (QuestTwins).
     */
    void CancelServerAssignment(entt::entity aEntity, uint32_t aFormId, Actor* apActor, bool aGoneForEveryone = false) const noexcept;
    /**
     * Release a tracked actor's server character and stop tracking it here.
     *
     * @param aEntity Its entity.
     * @param aFormId Its form id.
     * @param apActor The actor, or null once the game has freed it.
     * @param aGoneForEveryone True to release it as deleted for everybody (CancelServerAssignment).
     */
    void StopTracking(entt::entity aEntity, uint32_t aFormId, Actor* apActor, bool aGoneForEveryone) const noexcept;
    /**
     * Hide this game's own actor behind another game's actor for the same quest alias (QuestTwins), as a ghost.
     *
     * @param acGiveWay The actor and its twin.
     */
    void GiveWayToQuestTwin(const QuestTwins::GiveWay& acGiveWay) const noexcept;
    //! Every two seconds: this game's own actors that give way to the party leader's for the same quest alias.
    void RunQuestTwins() const noexcept;
    void DeleteRemoteEntityComponents(entt::entity aEntity) const noexcept;
    void ClaimCopyId(entt::entity aEntity, uint32_t aFormId) const noexcept;
    void DeclineOwnership(uint32_t aServerId, uint32_t aOwnershipEpoch) const noexcept;
    void ReconcileActorData(entt::entity aEntity, Actor* apActor, uint32_t aOwnershipEpoch, const ActorData& acActorData, bool aApplyInventory, bool aIsLocalOwner) noexcept;

    /**
     * Make the copy for a character whose spawn waits for this game, from the spawn message it keeps.
     * A placed reference whose stand-in copy is gone gets a new stand-in.
     *
     * @param aEntity The character's entity, waiting for its 3D.
     * @return The copy, or null when it cannot be made yet; it is asked again every five seconds.
     */
    Actor* CreateCharacterForEntity(entt::entity aEntity) const noexcept;
    ActorData BuildActorData(Actor* apActor) const noexcept;
    //! @param apOwnerEquipment The owner's equipment, put back on a copy once its rebuild completes; null when this game owns it.
    void ApplyLeveledNpcPick(Actor* apActor, const GameId& acPickId, const Inventory* apOwnerEquipment = nullptr) const noexcept;
    void RestoreConformedWeapons(Actor* apActor) noexcept;
    // This player's followers owned by another player, asked for back once they are near this player.
    void RunFollowerReclaims() const noexcept;
    /**
     * As party leader, look once a second for the copies to ask for (ClaimWhenNear): each once it has its 3D, is near this player and has not ridden for a while.
     * One that came far from this player is asked for when it comes near; one riding in its owner's game or drawing a cart there, once that has ended (RiderClaimRule).
     * None is asked for right after an arrival: the server would grant it 10 s later, when the NPC may have got on a ride.
     */
    void RunLeaderClaims() const noexcept;
    /**
     * Ask for a living NPC another game runs once one of this player's HIGGS hands has held it for a moment, so that this game sends what the hand does to it.
     *
     * @param aEntity The NPC's entity.
     * @param apActor The NPC.
     * @param acRemote Its remote component.
     * @param acInterpolation Its playback of its owner's reports, with the bones its owner sends.
     */
    void AskForHeldNpc(entt::entity aEntity, Actor* apActor, const RemoteComponent& acRemote, const InterpolationComponent& acInterpolation) const noexcept;
    // Tells the server who became, or stopped being, this player's follower.
    void RunFollowerReports() const noexcept;
    // Announces references that a stand-in stopped hiding, which discovery may not find again.
    void RunReleasedGhosts() const noexcept;
    void ProcessLeveledConforms() noexcept;

    void RunLocalUpdates() const noexcept;
    void RunEnemyMeterUpdates() noexcept;
    void RunRemotePlayerDiag() noexcept;
    void RunOrphanedRemoteDiag() noexcept;
    void RunWeaponTouch() noexcept;

private:
    /**
     * Run the copies of other games' characters: their places, actions and faces, and the 3D step of the ones whose 3D just came.
     * The 3D step gives a copy its inventory, factions and life as in its owner's game, and clears its wait for that step (ActorExtension::AwaitingFirst3D).
     */
    void RunRemoteUpdates() noexcept;
    void RunFactionsUpdates() const noexcept;
    /**
     * Make or place the copies that wait for their 3D, for the characters that belong beside this player now (IsWaitingCharacterHere).
     * Nothing is done while a loading screen is up.
     */
    void RunSpawnUpdates() const noexcept;
    void RunExperienceUpdates() noexcept;
    /**
     * Draw or sheathe the copies queued for it, each in two passes: the game's own weapon drawing does not always take at once.
     *
     * @param acUpdateEvent The update, for the time since the last one.
     */
    void ApplyCachedWeaponDraws(const UpdateEvent& acUpdateEvent) noexcept;

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;

    // Protected NPCs this player landed a killing blow on, by server id, until when they are killed once this game owns them.
    TiltedPhoques::Map<uint32_t, std::chrono::steady_clock::time_point> m_killingBlows;
    // Bodies asked for to be revived, by server id, until when they are revived once this game owns them.
    TiltedPhoques::Map<uint32_t, std::chrono::steady_clock::time_point> m_revivals;

    float m_cachedExperience = 0.f;

    // TODO: revamp this, read the local anim var like vampire lord?
    /** A draw or sheathe queued for a copy, given to it in two passes (ApplyCachedWeaponDraws). */
    struct WeaponDrawData
    {
        WeaponDrawData() = default;
        WeaponDrawData(bool aDrawWeapon)
            : m_drawWeapon(aDrawWeapon)
        {
        }

        double m_timer = 0.0;
        bool m_drawWeapon = false;
        bool m_isFirstPass = true;
        // Asked for a copy already in view (QueueWeaponDraw), not one that just arrived: a copy already drawn is left as it is.
        bool m_correction = false;
        // Drawn even if its state says so; once that draw has started, the second pass only retries a draw that was undone.
        bool m_forced = false;
        // The first pass asked for the draw and the game did not start it (WeaponDrawRules::IsDrawDone).
        bool m_firstNeverStarted = false;
        // The owner's moment of the last action replayed when this was queued; 0 for none.
        uint64_t m_actionTickWhenQueued = 0;
    };

    Map<uint32_t, WeaponDrawData> m_weaponDrawUpdates{};

    /**
     * Queue the weapon of a copy that just got its 3D and its inventory: drawn or sheathed as its owner has it by now (WeaponDrawRules::AtArrival).
     *
     * @param aEntity The copy's entity.
     * @param aFormId The copy.
     * @param aCameDrawn The state the copy was made with.
     */
    void QueueArrivalDraw(entt::entity aEntity, uint32_t aFormId, bool aCameDrawn) noexcept;

    /**
     * Bring what is queued for a copy that arrived up to its owner's newest actions (WeaponDrawRules).
     * When its owner has drawn or sheathed since, the queued state is changed to that one and given anew.
     *
     * @param aFormId The copy.
     * @param aData What is queued for it.
     * @return False when the copy has played its owner's own draw or sheathe since, so nothing is left to force.
     */
    bool RefreshQueuedDraw(uint32_t aFormId, WeaponDrawData& aData) const noexcept;

    //! How long after this player takes the lead the actors around them are claimed.
    static constexpr std::chrono::seconds kLeadTakeoverAfter{3};
    //! When that claim is due; the clock's zero while none is.
    std::chrono::steady_clock::time_point m_claimAllAt{};

    // A full inventory that came while the actor had no loaded AI process here (ReconcileActorData).
    // The game's equip code reads that process, so the inventory waits until the actor has one (ApplyPendingInventories).
    // It is kept for the copy it came for: the same actor under the same server id and ownership epoch.
    struct PendingInventory
    {
        Inventory Content;
        const Actor* pActor = nullptr;
        uint32_t ServerId = 0;
        uint32_t OwnershipEpoch = 0;
        bool AsOwner = false; // it came with this game's take-over of the actor (SetActorInventory's aAsOwner)
    };
    // Actor form ID -> its waiting inventory.
    Map<uint32_t, PendingInventory> m_pendingInventories{};
    void ApplyPendingInventories() noexcept;
    // Whether the entity on this form id is still the copy a waiting inventory came for.
    bool IsSameCopy(uint32_t aFormId, const PendingInventory& acPending) const noexcept;
    /**
     * Find the inventory a copy is still to be given: its spawn request's while it waits for its 3D, or one that waits for its AI process (m_pendingInventories).
     *
     * @param aServerId The copy's server id.
     * @param aOwnershipEpoch The ownership epoch the copy has to be at.
     * @return The inventory, or null when the copy waits for none.
     */
    Inventory* FindWaitingInventory(uint32_t aServerId, uint32_t aOwnershipEpoch) noexcept;
    /**
     * Apply an item its owner's game gave or took to the inventory the copy is still to be given, which would undo the change otherwise.
     *
     * @param acMessage The item change.
     */
    void OnNotifyInventoryChanges(const NotifyInventoryChanges& acMessage) noexcept;
    /**
     * Apply what its owner's game has the character wear to the inventory the copy is still to be given.
     * Without this the copy puts on what it wore as it was spawned: a body dressed or undressed by a script in its first moment shows the old clothes, or none.
     *
     * @param acMessage The equipment change, with all the owner's character wears after it.
     */
    void OnNotifyEquipmentChanges(const NotifyEquipmentChanges& acMessage) noexcept;
    entt::scoped_connection m_inventoryChangesConnection;
    entt::scoped_connection m_equipmentChangesConnection;

    // Actor form ID -> pick form ID. The active stage lives in ActorExtension.
    // Written from const message handlers, drained by ProcessLeveledConforms.
    mutable Map<uint32_t, uint32_t> m_pendingLeveledConforms{};
    // Actor form ID -> the owner's equipment, for the copies in m_pendingLeveledConforms.
    mutable Map<uint32_t, Inventory> m_conformEquipment{};
    // Actor form ID -> the owner's last leveled pick for that remote actor.
    // ProcessLeveledConforms checks it again, since the game can re-roll the actor on its own.
    mutable Map<uint32_t, uint32_t> m_ownerLeveledPicks{};

    entt::scoped_connection m_referenceAddedConnection;
    entt::scoped_connection m_referenceRemovedConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_actionConnection;
    entt::scoped_connection m_factionsConnection;
    entt::scoped_connection m_ownershipTransferConnection;
    entt::scoped_connection m_removeCharacterConnection;
    entt::scoped_connection m_clashConnection;
    entt::scoped_connection m_arrowNockedConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_assignCharacterConnection;
    entt::scoped_connection m_characterSpawnConnection;
    entt::scoped_connection m_referenceMovementSnapshotConnection;
    entt::scoped_connection m_actionEventsConnection;
    entt::scoped_connection m_mountConnection;
    entt::scoped_connection m_notifyMountConnection;
    entt::scoped_connection m_initPackageConnection;
    entt::scoped_connection m_newPackageConnection;
    entt::scoped_connection m_notifyRespawnConnection;
    entt::scoped_connection m_beastFormChangeConnection;
    entt::scoped_connection m_addExperienceEventConnection;
    entt::scoped_connection m_syncExperienceConnection;
    entt::scoped_connection m_dialogueEventConnection;
    entt::scoped_connection m_dialogueSyncConnection;
    entt::scoped_connection m_subtitleEventConnection;
    entt::scoped_connection m_subtitleSyncConnection;
    entt::scoped_connection m_actorTeleportConnection;
    entt::scoped_connection m_partyJoinedConnection;
    entt::scoped_connection m_partyLeadChangedConnection;
};
