#pragma once

#include <World.h>
#include <Events/EventDispatcher.h>
#include <Games/Events.h>
#include <Structs/WarState.h>

struct NotifyQuestUpdate;
struct NotifyWarState;
struct DisconnectedEvent;
struct PartyLeftEvent;
struct UpdateEvent;

struct TESQuest;

/**
 * @brief Syncs quest starts, stops and stages across the party
 *
 * Every client runs the party's quests itself (scripts, scenes, dialogue), and only starts, stops and stages are
 * shared. Anything else a quest holds (aliases, script properties) only matches when the stage fragments produce it.
 *
 * Sending: TESQuestStartStopEvent and TESQuestStageEvent go out as RequestQuestUpdate, only in a party. Failed starts,
 * quests without stages and those in kNonSyncableQuestIds are never sent, and the server drops None/Miscellaneous ones
 * unless bEnableMiscQuestSync is set.
 *
 * Relaying: the server sends updates to the rest of the party as NotifyQuestUpdate. Members' scripts often reach the
 * same stage on their own, so it relays each once, from whoever reaches it first, until the quest next starts or stops.
 *
 * Applying: stages go through ScriptSetStage so their fragments run (and a stopped quest restarts), skipping those
 * already reached, except that a member runs them again on a quest that allows repeated stages. Stops skip scripts.
 * ScopedQuestOverride keeps the events this fires from being sent back.
 *
 * Pacing: a stage's scripts run a moment after it is set, and a later stage can pick its own scripts by what they set.
 * So in every game a stage that comes while the one before it still runs its scripts waits for it, for two seconds at most;
 * a loading screen hands on all the stages the other game reached meanwhile at once.
 *
 * Scenes: setting a stage a playing scene waits on can end its phase early, skipping its lines and scripts and leaving
 * the quest stuck. So the leader, whose world the party follows, holds member stages that the running or next phase checks and
 * queues later ones behind them. Members do not wait for scenes.
 *
 * The civil war: its battle quests run on the leader only, so a member's game never runs the scripts that give a hold to
 * the winner and move the journal on. The leader sends who owns each hold and the state of each objective, and a member
 * sets the same on its own quest and holds.
 */
class QuestService final : public BSTEventSink<TESQuestStartStopEvent>,
                           BSTEventSink<TESQuestStageEvent>,
                           BSTEventSink<TESQuestStageItemDoneEvent>,
                           BSTEventSink<TESSceneEvent>,
                           BSTEventSink<TESSceneActionEvent>,
                           BSTEventSink<TESScenePhaseEvent>,
                           BSTEventSink<TESTopicInfoEvent>,
                           BSTEventSink<TESLoadGameEvent>
{
public:
    QuestService(World&, entt::dispatcher&);
    ~QuestService() = default;

    static bool IsNonSyncableQuest(TESQuest* apQuest);

    /**
     * Tell whether a quest is of a kind each player has for themselves: untyped and miscellaneous quests, which the server shares only when told to.
     *
     * @param apQuest The quest.
     * @return True for such a quest.
     */
    static bool IsPlayersOwnKind(const TESQuest* apQuest) noexcept;

    /**
     * Read the civil war as this game has it: who holds each hold, and the war quest's objectives.
     *
     * @param aState Where it goes.
     * @return False while nothing can be read: a load running, the main menu, the war quest not running here, a war form missing.
     */
    static bool ReadWar(WarState& aState) noexcept;
    static void DebugDumpQuests();
    static bool StopQuest(uint32_t aformId);

    struct HeldStages
    {
        // Stages other games reached that are not applied here yet, in the order they go (HoldStage)
        Vector<uint16_t> Stages{};
        struct AppliedStage
        {
            uint16_t Stage;
            std::chrono::steady_clock::time_point At;
        };

        // Applied stages none of whose fragments has reported done yet, with when each was applied
        Vector<AppliedStage> Applied{};
        // When a stage was last held, applied or done waiting for.
        // After a long time without, the rest are applied (see FlushHeldStages).
        std::chrono::steady_clock::time_point LastProgress{};
    };

private:
    void OnConnected(const ConnectedEvent&) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnPartyLeft(const PartyLeftEvent&) noexcept;

    BSTEventResult OnEvent(const TESQuestStartStopEvent*, const EventDispatcher<TESQuestStartStopEvent>*) override;
    BSTEventResult OnEvent(const TESQuestStageEvent*, const EventDispatcher<TESQuestStageEvent>*) override;
    BSTEventResult OnEvent(const TESQuestStageItemDoneEvent*, const EventDispatcher<TESQuestStageItemDoneEvent>*) override;
    BSTEventResult OnEvent(const TESSceneEvent*, const EventDispatcher<TESSceneEvent>*) override;
    BSTEventResult OnEvent(const TESSceneActionEvent*, const EventDispatcher<TESSceneActionEvent>*) override;
    BSTEventResult OnEvent(const TESScenePhaseEvent*, const EventDispatcher<TESScenePhaseEvent>*) override;
    BSTEventResult OnEvent(const TESTopicInfoEvent*, const EventDispatcher<TESTopicInfoEvent>*) override;
    BSTEventResult OnEvent(const TESLoadGameEvent*, const EventDispatcher<TESLoadGameEvent>*) override;

    /**
     * Start, advance or stop a quest here as another game of the party did.
     * A stage waits behind the ones before it until their scripts have run, and in the leader's game also while a playing scene checks it.
     *
     * @param aUpdate The quest, what happened to it and its stage.
     */
    void OnQuestUpdate(const NotifyQuestUpdate& aUpdate) noexcept;
    /**
     * Follow the party leader's civil war in this member's game, forward only.
     * The holds take the leader's owners and the journal's war objectives gain the leader's flags.
     * When the leader's war is behind this game's (an objective is completed or failed in this game but not in the leader's), its holds are left alone, as they would undo this game's own wins.
     * No objective loses a flag, and no hold is taken back while the leader's war is behind.
     *
     * @param acMessage The leader's war, as the server relays it.
     */
    void OnWarState(const NotifyWarState& acMessage) noexcept;
    // On the leader, in a party: sends the war when it changes, and every so often for whoever fell behind.
    void SendWarState() noexcept;
    /**
     * Forget what this member set from the leader's war, and which of the leader's states it found behind, so that the next state the leader sends is looked at afresh.
     */
    void ForgetAppliedWarState() noexcept;
    /**
     * Keep a stage another game reached until it can be applied here (OnUpdate releases it).
     * Behind a stage whose scripts still run it goes last, in the order the other game ran them.
     * Behind one a scene holds, a lower stage goes first, so that it is not held up with it.
     *
     * @param apQuest The quest.
     * @param aStage The stage.
     * @param aSceneId The playing scene that checks the stage, or 0 when it waits behind the stages before it.
     * @param aPhase That scene's phase.
     */
    void HoldStage(TESQuest* apQuest, uint16_t aStage, uint32_t aSceneId, uint32_t aPhase) noexcept;
    // Applies every quest's held stages in order, without waiting for scenes: the server relays a stage only once, so dropping them would lose them.
    void FlushHeldStages(const char* acpReason) noexcept;
    // The quest's held stages, while it has stages to apply or fragments to wait for. Drops the stages that can't be
    // applied anymore.
    HeldStages* GetHeldStages(uint32_t aQuestFormId, TESQuest* apQuest) noexcept;

    World& m_world;
    // Keyed by quest form ID
    Map<uint32_t, HeldStages> m_heldStages{};

    WarState m_sentWarState{};
    // What this member last set or chose not to set from the leader's war, so that nothing is tried, and announced in the journal, again and again.
    WarState m_appliedWarState{};
    // The leader's last state found behind this game's war, so that it is logged once and not every time it comes again.
    WarState m_behindWarState{};
    std::chrono::steady_clock::time_point m_nextWarCheck{};
    std::chrono::steady_clock::time_point m_nextWarSend{};

    entt::scoped_connection m_joinedConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_leftConnection;
    entt::scoped_connection m_questUpdateConnection;
    entt::scoped_connection m_warStateConnection;
};
