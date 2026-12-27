#pragma once

#include <Events/PacketEvent.h>
#include <Structs/ActorData.h>
#include <Structs/ActionEvent.h>
#include <Messages/ServerReferencesMoveRequest.h>

struct UpdateEvent;
struct CharacterInteriorCellChangeEvent;
struct CharacterSpawnedEvent;
struct World;
struct AssignCharacterRequest;
struct AssignCharacterResponse;
struct CharacterSpawnRequest;
struct ClientReferencesMoveRequest;
struct RequestFactionsChanges;
struct GridCellCoords;
struct RequestOwnershipTransfer;
struct CharacterRemoveEvent;
struct CharacterExteriorCellChangeEvent;
struct RequestOwnershipClaim;
struct RequestFollowerState;
struct OwnershipTransferEvent;
struct MountRequest;
struct NewPackageRequest;
struct RequestRespawn;
struct ClashRequest;
struct ArrowNockedRequest;
struct SyncExperienceRequest;
struct DialogueRequest;
struct SubtitleRequest;
struct Player;
struct CellIdComponent;
struct RequestActionEvents;
struct ReferenceUpdate;
struct AnimationComponent;

/**
 * @brief Manages player and actor state.
 */
struct CharacterService
{
    CharacterService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~CharacterService() noexcept = default;

    TP_NOCOPYMOVE(CharacterService);

    static void Serialize(World& aRegistry, entt::entity aEntity, CharacterSpawnRequest* apSpawnRequest) noexcept;

protected:
    enum class OwnershipTransferReason : uint8_t
    {
        LeaderClaim,
        Mount,
        Relinquish,
        OwnerUnavailable,
        KillingBlow,
        HeldInHand
    };

    void OnUpdate(const UpdateEvent& acEvent) const noexcept;
    void OnCharacterExteriorCellChange(const CharacterExteriorCellChangeEvent& acEvent) const noexcept;
    void OnCharacterInteriorCellChange(const CharacterInteriorCellChangeEvent& acEvent) const noexcept;
    void OnAssignCharacterRequest(const PacketEvent<AssignCharacterRequest>& acMessage) const noexcept;
    void OnOwnershipTransferRequest(const PacketEvent<RequestOwnershipTransfer>& acMessage) const noexcept;
    void OnOwnershipTransferEvent(const OwnershipTransferEvent& acEvent) const noexcept;
    void OnOwnershipClaimRequest(const PacketEvent<RequestOwnershipClaim>& acMessage) const noexcept;
    void OnFollowerStateRequest(const PacketEvent<RequestFollowerState>& acMessage) const noexcept;
    void OnCharacterRemoveEvent(const CharacterRemoveEvent& acEvent) const noexcept;
    void OnCharacterSpawned(const CharacterSpawnedEvent& acEvent) const noexcept;
    void OnReferencesMoveRequest(const PacketEvent<ClientReferencesMoveRequest>& acMessage) const noexcept;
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
    void RelayHeldBones(Player* apHolder, entt::entity aEntity, uint64_t aTick, const ReferenceUpdate& acUpdate) const noexcept;
    void OnActionEventsRequest(const PacketEvent<RequestActionEvents>& acMessage) const noexcept;
    /**
     * Keep a character's actions as its owner sent them, but for those a script cancels: the current one, and the history a player who comes into range later is sent.
     * A draw or a sheathe also sets its weapon state at once: its owner's game tells it only twice a second, and a copy made in between would come with the old one.
     *
     * @param aEntity The character.
     * @param aAnimationComponent Its animation component.
     * @param acActions The actions.
     * @return The actions kept.
     */
    Vector<ActionEvent> KeepActions(entt::entity aEntity, AnimationComponent& aAnimationComponent, const Vector<ActionEvent>& acActions) const noexcept;
    void OnFactionsChanges(const PacketEvent<RequestFactionsChanges>& acMessage) const noexcept;
    void OnMountRequest(const PacketEvent<MountRequest>& acMessage) const noexcept;
    void OnNewPackageRequest(const PacketEvent<NewPackageRequest>& acMessage) const noexcept;
    void OnRequestRespawn(const PacketEvent<RequestRespawn>& acMessage) const noexcept;
    void OnClashRequest(const PacketEvent<ClashRequest>& acMessage) const noexcept;
    void OnArrowNockedRequest(const PacketEvent<ArrowNockedRequest>& acMessage) const noexcept;
    void OnSyncExperienceRequest(const PacketEvent<SyncExperienceRequest>& acMessage) const noexcept;
    void OnDialogueRequest(const PacketEvent<DialogueRequest>& acMessage) const noexcept;
    void OnSubtitleRequest(const PacketEvent<SubtitleRequest>& acMessage) const noexcept;

    void CreateCharacter(const PacketEvent<AssignCharacterRequest>& acMessage) const noexcept;
    void PopulateAssignmentResponse(entt::entity aEntity, AssignCharacterResponse& aResponse) const noexcept;
    static const char* GetOwnershipTransferReasonName(OwnershipTransferReason aReason) noexcept;
    bool CanClaimOwnership(Player* apPlayer, entt::entity aEntity, uint32_t aExpectedOwnershipEpoch, OwnershipTransferReason aReason, bool aFollower = false) const noexcept;
    bool TransferOwnership(Player* apPlayer, entt::entity aEntity, OwnershipTransferReason aReason, bool aResetInvalidOwners = true) const noexcept;
    void TransferToNextOwner(entt::entity aEntity, OwnershipTransferReason aReason) const noexcept;
    //! Makes the actor this player's follower if nobody else's stands in the way, and gives her to their game, then tells the others if anything changed.
    //! With aGrantAgain a game that has her on the server is granted her once more: it asked because it declined the first grant, with her not yet loaded.
    void MakeFollowerOf(Player* apPlayer, entt::entity aEntity, bool aGrantAgain = false) const noexcept;
    void TakeFollower(Player* apPlayer, entt::entity aEntity) const noexcept;
    //! Gives a follower to her player's game; true when she changed hands.
    //! If the rules for claims refuse, she goes back to aPreviousFollower, as she stays with the game that has her.
    bool GiveFollowerToPlayer(Player* apPlayer, entt::entity aEntity, uint32_t aPreviousFollower, bool aGrantAgain = false) const noexcept;
    //! Sends the character afresh to everybody in range but its owner and its follower's player, who then show it as what it now is.
    void ResendToViewers(entt::entity aEntity) const noexcept;
    //! Takes an actor off an owner who has gone silent or out of range and gives it to a player who can see it.
    void HandOffAbandonedActors() const noexcept;
    ActorData BuildActorData(const entt::entity acEntity) const noexcept;

    void ProcessFactionsChanges() const noexcept;
    //! Hands the party leader the NPCs its game asked for right after an arrival, once the grace period is over.
    void ProcessPendingLeaderClaims() const noexcept;
    //! Queues a party leader's claim made within 10 s of its arrival; false when it can go at once.
    bool HoldUntilSettled(Player* apLeader, entt::entity aEntity, uint32_t aOwnershipEpoch) const noexcept;
    //! Removes an NPC from the views of players its move took it out of range of, and sends it to those it came into range of.
    void UpdateViewsAfterMove(const Player* apOwner, entt::entity aEntity, const CellIdComponent& acBefore, const CellIdComponent& acNow, bool aIsDragon) const noexcept;

private:
    World& m_world;

    // A party leader's claim held back after their arrival (a load): who, which actor, at which epoch, and when.
    struct PendingLeaderClaim
    {
        uint32_t PlayerId;
        entt::entity Entity;
        uint32_t OwnershipEpoch;
        std::chrono::steady_clock::time_point ReadyAt;
    };
    mutable Vector<PendingLeaderClaim> m_pendingLeaderClaims;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_exteriorCellChangeEventConnection;
    entt::scoped_connection m_interiorCellChangeEventConnection;
    entt::scoped_connection m_characterAssignRequestConnection;
    entt::scoped_connection m_transferOwnershipConnection;
    entt::scoped_connection m_ownershipTransferEventConnection;
    entt::scoped_connection m_claimOwnershipConnection;
    entt::scoped_connection m_followerStateConnection;
    entt::scoped_connection m_removeCharacterConnection;
    entt::scoped_connection m_characterSpawnedConnection;
    entt::scoped_connection m_referenceMovementSnapshotConnection;
    entt::scoped_connection m_factionsChangesConnection;
    entt::scoped_connection m_mountConnection;
    entt::scoped_connection m_newPackageConnection;
    entt::scoped_connection m_requestRespawnConnection;
    entt::scoped_connection m_clashConnection;
    entt::scoped_connection m_arrowNockedConnection;
    entt::scoped_connection m_syncExperienceConnection;
    entt::scoped_connection m_dialogueConnection;
    entt::scoped_connection m_subtitleConnection;
    entt::scoped_connection m_actionEventsConnection;
};
