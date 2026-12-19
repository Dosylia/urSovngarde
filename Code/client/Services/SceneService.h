#pragma once

#include <Copies/SceneActionBook.h>
#include <Events/EventDispatcher.h>
#include <Games/Events.h>

#include <mutex>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct PartyLeftEvent;
struct NotifySceneActionDone;
struct BGSScene;
struct BGSSceneAction;

/**
 * @brief Keeps the party's copies of a quest scene moving.
 *
 * Every game plays the party's scenes itself.
 * A scene's phase without conditions ends once its actions are complete, and a package action completes only in the game that runs its NPC.
 * So each game tells the others when a package of an NPC it runs is complete, and they mark that action complete in their own scene.
 * Without it their scene stays in that phase for good, and its NPCs hold up every later scene that needs them.
 */
class SceneService final : public BSTEventSink<TESSceneEvent>, BSTEventSink<TESScenePhaseEvent>, BSTEventSink<TESLoadGameEvent>
{
public:
    /**
     * Listen for the game's scenes, the frame's update, the other games' words and the end of the party.
     *
     * @param aWorld The client's world.
     * @param aDispatcher Where the client's events and messages come from.
     * @param aTransport The connection to the server.
     */
    SceneService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~SceneService() = default;

    TP_NOCOPYMOVE(SceneService);

private:
    //! Something a scene did, kept in order for the next update: the game's scene events can come from another thread.
    struct SceneNote
    {
        enum class Kind : uint8_t
        {
            kBegin,
            kPhase,
            kActionDone,
            kEnd,
            kLoad
        };

        Kind What{};
        uint32_t SceneId{};
        uint32_t ActionIndex{}; // kActionDone only
        uint32_t ActorId{}; // kActionDone only: the NPC whose package it is
    };

    //! Where a playing scene stands, to say once when it waits long.
    struct Standing
    {
        uint32_t Phase{UINT32_MAX};
        std::chrono::steady_clock::time_point Since{};
        bool Said{};
    };

    BSTEventResult OnEvent(const TESSceneEvent* apEvent, const EventDispatcher<TESSceneEvent>*) override;
    BSTEventResult OnEvent(const TESScenePhaseEvent* apEvent, const EventDispatcher<TESScenePhaseEvent>*) override;
    BSTEventResult OnEvent(const TESLoadGameEvent* apEvent, const EventDispatcher<TESLoadGameEvent>*) override;

    /**
     * Ten times a second: tell the party what is complete here, carry out its words, and name a scene that waits long.
     *
     * @param acEvent The frame's update.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    /**
     * Take another game's word that a scene's package action is complete.
     *
     * @param acMessage The scene and the action.
     */
    void OnSceneActionDone(const NotifySceneActionDone& acMessage) noexcept;
    /**
     * Forget what was told and heard with the connection.
     *
     * @param acEvent The end of the connection.
     */
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;
    /**
     * Forget what was told and heard with the party.
     *
     * @param acEvent The end of the party.
     */
    void OnPartyLeft(const PartyLeftEvent& acEvent) noexcept;

    /**
     * Keep something a scene did for the next update.
     *
     * @param aNote What it did.
     */
    void Keep(const SceneNote& aNote) noexcept;
    /**
     * Go through what the scenes did since the last update, in order.
     */
    void TakeNotes() noexcept;
    /**
     * Tell the party about each complete package action of a playing scene.
     *
     * @param apScene The scene.
     */
    void TellDoneActions(BGSScene* apScene) noexcept;
    /**
     * Tell the party that a package action is complete, if this game runs its NPC.
     * It is told at once, and again every few seconds while the scene plays, for a player who was not there or has loaded a save since.
     *
     * @param aSceneId The scene.
     * @param aActionIndex The action's index in the scene.
     * @param aActorId The NPC whose package it is.
     */
    void TellActionDone(uint32_t aSceneId, uint32_t aActionIndex, uint32_t aActorId) noexcept;
    /**
     * Mark an action complete on another game's word.
     *
     * @param acWord The word.
     * @return True once the action is complete here; false while it has yet to start.
     */
    bool CarryOut(const SceneActionBook::Word& acWord) noexcept;
    /**
     * Log once when a scene stands in a phase for long on a package, with the NPC and who runs it.
     *
     * @param apScene The scene.
     * @param aStanding Where it stood at the last look.
     */
    void WatchStanding(BGSScene* apScene, Standing& aStanding) const noexcept;
    /**
     * Check whether the server has this game run an actor.
     *
     * @param aActorId The actor.
     * @return True when its state is this game's to say.
     */
    [[nodiscard]] bool IsRunHere(uint32_t aActorId) const noexcept;

    World& m_world;
    TransportService& m_transport;

    std::mutex m_notesLock;
    Vector<SceneNote> m_notes{};
    //! The scenes seen playing, by form id. Read and written on the main update only, like the book.
    Map<uint32_t, Standing> m_playing{};
    SceneActionBook m_book;
    std::chrono::steady_clock::time_point m_nextLook{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_actionDoneConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_partyLeftConnection;
};
