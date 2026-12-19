#include <TiltedOnlinePCH.h>

#include <Services/SceneService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/PartyLeftEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/NotifySceneActionDone.h>
#include <Messages/RequestSceneActionDone.h>

#include <Services/PartyService.h>
#include <Services/QuestService.h>
#include <Services/TransportService.h>

#include <Forms/TESQuest.h>
#include <Games/ActorExtension.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

namespace
{
//! The type of a scene or phase event that says it begins; any other says it ends.
constexpr uint32_t kBeginEvent = 0;
constexpr auto kLookEvery = std::chrono::milliseconds(100);
//! A phase that waits this long on a package is named in the log: a walk across a courtyard takes less.
constexpr auto kLongWait = std::chrono::seconds(45);

/**
 * Find the NPC a scene's action is for.
 *
 * @param apScene The scene.
 * @param apAction The action.
 * @return The NPC; null when its quest alias is empty, or is this player.
 */
Actor* ActorOf(BGSScene* apScene, const BGSSceneAction* apAction) noexcept
{
    Actor* pActor = Cast<Actor>(apScene->owningQuest ? apScene->owningQuest->GetAliasedRef(apAction->actorId) : nullptr);
    // Each game's own player fills the player's alias, so nobody else can speak for it.
    return pActor == PlayerCharacter::Get() ? nullptr : pActor;
}

/**
 * Check whether an action is a package that is complete here.
 *
 * @param apAction The action; null is not.
 * @return True for a complete package action.
 */
bool IsDonePackage(const BGSSceneAction* apAction) noexcept
{
    return apAction && apAction->GetType() == BGSSceneAction::Type::kPackage && apAction->IsComplete();
}

/**
 * Find a scene whose quest the party shares.
 *
 * @param aSceneId The scene's form id.
 * @return The scene; null when there is none, or its quest is never shared.
 */
BGSScene* SharedScene(uint32_t aSceneId) noexcept
{
    BGSScene* pScene = Cast<BGSScene>(TESForm::GetById(aSceneId));
    return pScene && pScene->owningQuest && !QuestService::IsNonSyncableQuest(pScene->owningQuest) ? pScene : nullptr;
}
} // namespace

/**
 * Listen for the game's scenes, the frame's update, the other games' words and the end of the party.
 *
 * @param aWorld The client's world.
 * @param aDispatcher Where the client's events and messages come from.
 * @param aTransport The connection to the server.
 */
SceneService::SceneService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&SceneService::OnUpdate>(this);
    m_actionDoneConnection = aDispatcher.sink<NotifySceneActionDone>().connect<&SceneService::OnSceneActionDone>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&SceneService::OnDisconnected>(this);
    m_partyLeftConnection = aDispatcher.sink<PartyLeftEvent>().connect<&SceneService::OnPartyLeft>(this);

    auto* pEventList = EventDispatcherManager::Get();
    pEventList->sceneEvent.RegisterSink(this);
    pEventList->scenePhaseEvent.RegisterSink(this);
    pEventList->loadGameEvent.RegisterSink(this);
}

BSTEventResult SceneService::OnEvent(const TESSceneEvent* apEvent, const EventDispatcher<TESSceneEvent>*)
{
    Keep({apEvent->type == kBeginEvent ? SceneNote::Kind::kBegin : SceneNote::Kind::kEnd, apEvent->sceneFormId});
    return BSTEventResult::kOk;
}

BSTEventResult SceneService::OnEvent(const TESScenePhaseEvent* apEvent, const EventDispatcher<TESScenePhaseEvent>*)
{
    // A scene already playing when this game loaded is first seen here.
    Keep({SceneNote::Kind::kPhase, apEvent->sceneFormId});
    if (apEvent->type == kBeginEvent)
        return BSTEventResult::kOk;

    // The last phase's end also ends the scene, and the game then clears what its actions did: read it now.
    BGSScene* pScene = Cast<BGSScene>(TESForm::GetById(apEvent->sceneFormId));
    if (!pScene)
        return BSTEventResult::kOk;
    for (const BGSSceneAction* pAction : pScene->actions)
    {
        if (!IsDonePackage(pAction) || !pAction->IsInPhase(apEvent->phaseIndex))
            continue;
        if (const Actor* pActor = ActorOf(pScene, pAction))
            Keep({SceneNote::Kind::kActionDone, pScene->formID, pAction->GetIndex(), pActor->formID});
    }
    return BSTEventResult::kOk;
}

BSTEventResult SceneService::OnEvent(const TESLoadGameEvent*, const EventDispatcher<TESLoadGameEvent>*)
{
    Keep({SceneNote::Kind::kLoad});
    return BSTEventResult::kOk;
}

/**
 * Keep something a scene did for the next update.
 *
 * @param aNote What it did.
 */
void SceneService::Keep(const SceneNote& aNote) noexcept
{
    std::scoped_lock _{m_notesLock};
    m_notes.push_back(aNote);
}

/**
 * Ten times a second: tell the party what is complete here, carry out its words, and name a scene that waits long.
 */
void SceneService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextLook)
        return;
    m_nextLook = cNow + kLookEvery;

    TakeNotes();
    if (!m_transport.IsOnline() || !m_world.GetPartyService().IsInParty())
        return;

    for (auto it = m_playing.begin(); it != m_playing.end();)
    {
        BGSScene* pScene = SharedScene(it->first);
        if (!pScene || !pScene->isPlaying)
        {
            it = m_playing.erase(it);
            continue;
        }
        TellDoneActions(pScene);
        WatchStanding(pScene, it.value());
        ++it;
    }

    const auto cIsPlaying = [](uint32_t aSceneId)
    {
        const BGSScene* pScene = SharedScene(aSceneId);
        return pScene && pScene->isPlaying;
    };
    m_book.Settle(cNow, [this](const SceneActionBook::Word& acWord) { return CarryOut(acWord); }, cIsPlaying);
}

/**
 * Go through what the scenes did since the last update, in order.
 */
void SceneService::TakeNotes() noexcept
{
    Vector<SceneNote> notes;
    {
        std::scoped_lock _{m_notesLock};
        notes.swap(m_notes);
    }

    for (const SceneNote& cNote : notes)
    {
        switch (cNote.What)
        {
        case SceneNote::Kind::kBegin:
            m_book.Begin(cNote.SceneId);
            m_playing[cNote.SceneId] = Standing{};
            break;
        case SceneNote::Kind::kPhase: m_playing.try_emplace(cNote.SceneId); break;
        case SceneNote::Kind::kActionDone: TellActionDone(cNote.SceneId, cNote.ActionIndex, cNote.ActorId); break;
        case SceneNote::Kind::kEnd:
            m_book.End(cNote.SceneId);
            m_playing.erase(cNote.SceneId);
            break;
        case SceneNote::Kind::kLoad: m_book.Clear(); break;
        }
    }
}

/**
 * Tell the party about each complete package action of a playing scene.
 *
 * @param apScene The scene.
 */
void SceneService::TellDoneActions(BGSScene* apScene) noexcept
{
    for (const BGSSceneAction* pAction : apScene->actions)
    {
        if (!IsDonePackage(pAction))
            continue;
        if (const Actor* pActor = ActorOf(apScene, pAction))
            TellActionDone(apScene->formID, pAction->GetIndex(), pActor->formID);
    }
}

/**
 * Tell the party that a package action is complete, if this game runs its NPC.
 * It is told at once, and again every few seconds while the scene plays, for a player who was not there or has loaded a save since.
 *
 * @param aSceneId The scene.
 * @param aActionIndex The action's index in the scene.
 * @param aActorId The NPC whose package it is.
 */
void SceneService::TellActionDone(uint32_t aSceneId, uint32_t aActionIndex, uint32_t aActorId) noexcept
{
    if (!m_transport.IsOnline() || !m_world.GetPartyService().IsInParty() || !SharedScene(aSceneId) || !IsRunHere(aActorId))
        return;

    RequestSceneActionDone request{};
    if (!m_world.GetModSystem().GetServerModId(aSceneId, request.SceneId))
        return;
    const SceneActionBook::Telling cTelling = m_book.NoteDoneHere(aSceneId, aActionIndex, std::chrono::steady_clock::now());
    if (cTelling == SceneActionBook::Telling::kNotNow)
        return;

    request.ActionIndex = aActionIndex;
    m_transport.Send(request);
    if (cTelling == SceneActionBook::Telling::kFirstTime)
        spdlog::info("SceneSync: package action {} of scene {:X} is complete for {:X}, run here; told the party", aActionIndex, aSceneId, aActorId);
}

/**
 * Take another game's word that a scene's package action is complete.
 *
 * @param acMessage The scene and the action.
 */
void SceneService::OnSceneActionDone(const NotifySceneActionDone& acMessage) noexcept
{
    const uint32_t cSceneId = m_world.GetModSystem().GetGameId(acMessage.SceneId);
    if (SharedScene(cSceneId))
        m_book.NoteDoneElsewhere(cSceneId, acMessage.ActionIndex, std::chrono::steady_clock::now());
}

/**
 * Mark an action complete on another game's word.
 *
 * @param acWord The word.
 * @return True once the action is complete here; false while it has yet to start.
 */
bool SceneService::CarryOut(const SceneActionBook::Word& acWord) noexcept
{
    BGSScene* pScene = SharedScene(acWord.SceneId);
    if (!pScene)
        return true;

    for (BGSSceneAction* pAction : pScene->actions)
    {
        if (!pAction || pAction->GetIndex() != acWord.ActionIndex)
            continue;
        if (pAction->IsComplete())
            return true;
        if (!pAction->IsRunning())
            return false;

        const Actor* pActor = ActorOf(pScene, pAction);
        pAction->MarkComplete();
        spdlog::info("SceneSync: package action {} of scene {:X} set complete here in phase {}, as it is in the game that runs its NPC ({:X} here)", acWord.ActionIndex,
                     acWord.SceneId, pScene->currentPhaseIndex, pActor ? pActor->formID : 0);
        return true;
    }
    return true;
}

/**
 * Log once when a scene stands in a phase for long on a package, with the NPC and who runs it.
 *
 * @param apScene The scene.
 * @param aStanding Where it stood at the last look.
 */
void SceneService::WatchStanding(BGSScene* apScene, Standing& aStanding) const noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    const uint32_t cPhase = apScene->currentPhaseIndex;
    if (aStanding.Phase != cPhase)
        aStanding = {cPhase, cNow, false};
    if (aStanding.Said || cNow - aStanding.Since < kLongWait || cPhase >= apScene->phases.length)
        return;

    aStanding.Said = true;
    // A phase with conditions waits for them, not for its packages.
    if (!apScene->phases[cPhase] || apScene->phases[cPhase]->HasCompletionConditions())
        return;
    for (const BGSSceneAction* pAction : apScene->actions)
    {
        if (!pAction || pAction->GetType() != BGSSceneAction::Type::kPackage || !pAction->BlocksPhase(cPhase))
            continue;
        const Actor* pActor = ActorOf(apScene, pAction);
        spdlog::info("SceneSync: scene {:X} has stood in phase {} for {} s, waiting on package action {} of {:X}, run {}", apScene->formID, cPhase, kLongWait.count(),
                     pAction->GetIndex(), pActor ? pActor->formID : 0, pActor && IsRunHere(pActor->formID) ? "here" : "by another game or by none");
    }
}

/**
 * Check whether the server has this game run an actor.
 *
 * @param aActorId The actor.
 * @return True when its state is this game's to say.
 */
bool SceneService::IsRunHere(uint32_t aActorId) const noexcept
{
    return Utils::FindById<FormIdComponent>(m_world.view<FormIdComponent, LocalComponent>(), aActorId).has_value();
}

/**
 * Forget what was told and heard with the connection.
 */
void SceneService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_book.Clear();
}

/**
 * Forget what was told and heard with the party.
 */
void SceneService::OnPartyLeft(const PartyLeftEvent&) noexcept
{
    m_book.Clear();
}
