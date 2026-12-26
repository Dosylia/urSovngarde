#pragma once

#include <Events/EventDispatcher.h>
#include <Games/Events.h>
#include <Messages/NotifyHealthChangeBroadcast.h>

struct World;

struct ConnectedEvent;
struct DisconnectedEvent;
struct ActorRemovedEvent;
struct UpdateEvent;
struct HealthChangeEvent;

struct TransportService;
struct NotifyActorValueChanges;
struct NotifyActorMaxValueChanges;
struct NotifyHealthChangeBroadcast;
struct NotifyDeathStateChange;
struct ClashEvent;

struct Actor;
struct LocalComponent;

/**
 * @brief Broadcast and apply actor values and death state.
 *
 * Responsible for periodically checking whether actor values of local actors have changed since
 * the previous frame, and if so, broadcast those values to other players within range.
 * This service is also responsible for applying incoming actor value changes.
 * Health is synced separately from other actor values, since health changes
 * need to be synced immediately.
 *
 * This service is also responsible for syncing the death states of individual actors.
 * The death state is perdiocally checked and compared to cached death states.
 */
struct ActorValueService
{
public:
    ActorValueService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~ActorValueService() noexcept = default;

    TP_NOCOPYMOVE(ActorValueService);

    // Repeats a copy's revival until it lasts.
    static void WatchCopyRevival(uint32_t aFormId) noexcept;

    // While this game applies another player's blow to an actor it runs, that player's copy here; 0 otherwise.
    // Only on the thread applying it, inside the game's own handling of that health change, which names no attacker.
    static uint32_t BlowAttacker() noexcept;

    /**
     * Tell the server of each actor this game runs that died or came back to life since the last update.
     * It is called every update right before the actors' places are sent: a dead body's is up to a metre above where it stood (AnimationSystem::SerializeMovement).
     * A copy moved there before it hears of the death stands in the air for a moment.
     */
    void RunDeathStateUpdates() noexcept;

private:
    enum ValueType : uint8_t
    {
        kValue,
        kMaxValue
    };

    /**
     * @brief Creates actor values components for new local components.
     */
    void OnLocalComponentAdded(entt::registry& aRegistry, entt::entity aEntity) noexcept;
    /**
     * @brief Clears actor values components on disconnect.
     */
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    /**
     * @brief Removes actor values component on reference removed.
     */
    void OnActorRemoved(const ActorRemovedEvent&) noexcept;
    /**
     * @brief Checks whether health, death state and actor values should be broadcasted.
     */
    void OnUpdate(const UpdateEvent&) noexcept;
    /**
     * @brief Receives remote actor values changes and applies them locally.
     */
    void OnActorValueChanges(const NotifyActorValueChanges& acMessage) const noexcept;
    /**
     * @brief Receives remote max actor values changes and applies them locally.
     */
    void OnActorMaxValueChanges(const NotifyActorMaxValueChanges& acMessage) const noexcept;
    /**
     * @brief Processes health value changes.
     *
     * If the health changes are small, it will be cached and sent out on update.
     */
    void OnHealthChange(const HealthChangeEvent&) noexcept;
    /**
     * @brief Receives health value changes and applies them locally.
     */
    void OnHealthChangeBroadcast(const NotifyHealthChangeBroadcast& acMessage) noexcept;
    void ApplyHealthChange(const NotifyHealthChangeBroadcast& acMessage) noexcept;
    //! The defender's rule: this player's clashes, and the other players' hits held until they are seen here.
    void OnClash(const ClashEvent& acEvent) noexcept;
    void RunHeldHits() noexcept;
    /**
     * @brief Receives death state changes and applies them locally.
     */
    void OnDeathStateChange(const NotifyDeathStateChange& acEvent) const noexcept;

    /**
     * @brief Checks and broadcasts new actor values.
     *
     * If the current (max) actor values have changed compared to the previously cached actor values,
     * the new actor values will be broadcasted to the other clients in range.
     */
    void RunActorValuesUpdates() noexcept;
    /**
     * @brief Checks and broadcasts small health changes.
     *
     * If the small health member variable has collected any health changes, this function
     * broadcasts those changes to the other clients.
     */
    void RunSmallHealthUpdates() noexcept;
    /**
     * Tell the server that an actor this game runs is dead or alive.
     *
     * @param acLocal The actor's local component, which holds its server id and ownership epoch.
     * @param aIsDead True for a death, false for a life.
     */
    void SendDeathState(const LocalComponent& acLocal, bool aIsDead) noexcept;
    /**
     * Send again the death of an NPC this game runs, when another player's blow lands on it already dead here.
     * This is a guard: that player's copy can still stand, and the death it missed reaches it this way, whatever lost it.
     * A flurry of blows sends it at most once a second per NPC.
     *
     * @param apActor The NPC, dead here before the blow.
     * @param aServerId Its server id.
     * @param aAttackerPlayerId The player whose blow landed.
     */
    void ResendDeathAfterBlow(Actor* apActor, uint32_t aServerId, uint32_t aAttackerPlayerId) noexcept;

    /**
     * @brief Checks and broadcasts actor values.
     * @see RunActorValuesUpdates()
     */
    void BroadcastActorValues() noexcept;
    /**
     * @brief Creates actor values component for actor and caches the initial actor values.
     */
    void CreateActorValuesComponent(entt::entity aEntity, Actor* apActor) noexcept;

    /**
     * Note a blow on another game's NPC in this game, so its owner's older health does not undo it (CopyHealthCorrection).
     *
     * @param aFormId The copy's form id.
     */
    void NoteHitHere(uint32_t aFormId) noexcept;
    /**
     * Count the seconds since a blow on a copy in this game.
     *
     * @param aFormId The copy's form id.
     * @return The seconds; a large number when none was noted.
     */
    float SecondsSinceHitHere(uint32_t aFormId) const noexcept;

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;

    //! @brief Server ids and collected health changes.
    Map<uint32_t, float> m_smallHealthChanges;
    //! Those of spells, which go with no tick: no weapon can block them.
    Map<uint32_t, float> m_smallSpellChanges;
    //! Other players' hits on this player, held until this game shows them (RunHeldHits).
    Vector<NotifyHealthChangeBroadcast> m_heldHits;
    //! This player's clashes: the other player's copy and when, on the server's clock.
    Vector<std::pair<uint32_t, uint64_t>> m_clashes;
    //! Actors this game runs that a blow sent or taken as a change reached since the last broadcast.
    Set<uint32_t> m_healthResends;
    //! Form ids of NPCs whose death a blow sent again, and when it may be sent again (ResendDeathAfterBlow).
    Map<uint32_t, std::chrono::steady_clock::time_point> m_deathResends;
    //! Form ids of other games' NPCs a blow in this game reached, and when (NoteHitHere).
    Map<uint32_t, std::chrono::steady_clock::time_point> m_hitsHere;
};
