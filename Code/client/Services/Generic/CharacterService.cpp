#include "Forms/TESObjectCELL.h"
#include <Interface/Menus/ContainerMenuRefresh.h>
#include <Helpers/GameScreens.h>
#include <Helpers/Throttle.h>
#include <Helpers/PerfScope.h>
#include <Copies/CopyRegistry.h>
#include <Copies/NpcHitDiag.h>
#include <Copies/Takeover.h>
#include <Copies/HeldElsewhere.h>
#include <Copies/QuestTwins.h>
#include <Copies/PlayerLook.h>
#include "Forms/TESWorldSpace.h"
#include "Services/PapyrusService.h"
#include <Services/PartyService.h>
#include <Services/Generic/ServerInventory.h>

#include <Services/ActorValueService.h>
#include <Services/CharacterService.h>
#include <Services/WeaponDrawRules.h>
#include <Audit/FightAudit.h>
#include <Audit/SpeechAudit.h>
#include <Services/CombatService.h>
#include <Services/QuestService.h>
#include <Services/TransportService.h>
#include <Services/InventoryService.h>
#include <Services/DiscoveryService.h>
#include <Copies/RecentDeletes.h>
#include <Copies/SceneLines.h>
#include <Copies/FrameStartSwitchOff.h>
#include <Copies/CopyRemovalDiag.h>
#include <SaveLoad.h>
#include <CrashHandler.h>
#include <unordered_set>
#include <Copies/CopyRemovalPolicy.h>
#include <Copies/HeldClaimRule.h>
#include <Copies/RiderClaimRule.h>

#include <Games/References.h>
#include <Games/Misc/SubtitleManager.h>

#include <Forms/TESNPC.h>
#include <Forms/TESObjectWEAP.h>
#include <Interface/UI.h>
#include <Forms/TESQuest.h>

#include <BranchInfo.h>
#include <Components.h>
#include <Copies/DeadAtOwner.h>

#include <Systems/InterpolationSystem.h>
#include <Systems/AnimationSystem.h>
#include <Systems/CacheSystem.h>
#include <Systems/FaceGenSystem.h>
#include <Systems/LeveledNpcSystem.h>

#include <Events/ActorAddedEvent.h>
#include <Events/ActorRemovedEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/PartyLeadChangedEvent.h>
#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/MountEvent.h>
#include <Events/InitPackageEvent.h>
#include <Events/BeastFormChangeEvent.h>
#include <Events/AddExperienceEvent.h>
#include <Events/DialogueEvent.h>
#include <Events/SubtitleEvent.h>
#include <Events/MoveActorEvent.h>
#include <Events/PartyJoinedEvent.h>

#include <Structs/ActionEvent.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/AssignCharacterRequest.h>
#include <Messages/AssignCharacterResponse.h>
#include <Messages/RequestHealthChangeBroadcast.h>
#include <Messages/ServerReferencesMoveRequest.h>
#include <Messages/ClientReferencesMoveRequest.h>
#include <Messages/RequestActionEvents.h>
#include <Messages/NotifyActionEvents.h>
#include <MovementPacker.h>
#include <Messages/ClashRequest.h>
#include <Messages/NotifyClash.h>
#include <Messages/NotifyArrowNocked.h>
#include <Messages/ArrowNockedRequest.h>
#include <Events/ClashEvent.h>
#include <Messages/CharacterSpawnRequest.h>
#include <Messages/RequestFactionsChanges.h>
#include <Messages/NotifyFactionsChanges.h>
#include <Messages/NotifyRemoveCharacter.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/NotifyEquipmentChanges.h>
#include <Systems/SpawnReveal.h>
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

#include <World.h>
#include <PlayerCopyHealth.h>
#include <Games/Memory.h>
#include <Forms/ActorValueInfo.h>
#include <Games/TES.h>
#include <AI/AIProcess.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Games/Skyrim/VR/VRBodySync.h>

namespace
{
// Followers of this player that another player's follower hides while it is far from here: server id -> reference.
// No copy is on its way for them, so they come back when the server no longer has that character.
TiltedPhoques::Map<uint32_t, uint32_t> s_hiddenFollowers;

// References that stopped being ghosts, to be announced: discovery does not raise one again whose 3D came back quickly.
TiltedPhoques::Vector<uint32_t> s_releasedGhosts;

// Released while the game's disable was still on its way: enabled once it has landed, or it would stay disabled, and in a save too.
// It stays marked as hidden until then, so a save made in between writes it as enabled.
struct PendingGhostEnable
{
    uint32_t FormId{};
    std::chrono::steady_clock::time_point GiveUpAt{};
};
TiltedPhoques::Vector<PendingGhostEnable> s_pendingGhostEnables;

// No longer hidden by this game: enables it now, or once when its disable has landed. One this game did not hide is left alone.
void StopHiding(Actor* apGhost) noexcept
{
    auto* pExtension = apGhost->GetExtension();
    if (!pExtension || !pExtension->IsHiddenHere())
        return;
    if (apGhost->IsDisabled())
    {
        pExtension->SetHiddenHere(false);
        apGhost->EnableImpl();
    }
    else
        s_pendingGhostEnables.push_back({apGhost->formID, std::chrono::steady_clock::now() + std::chrono::seconds(60)});
}

// Hides a ghost in this game only: the save guard (Actor.cpp) writes it to a save as enabled.
// One disabled already is left alone: it is disabled by this game's own save or scripts, and nothing here enables it again.
// The game's disable lands a little later, so one just asked for is not asked for again.
void HideGhost(Actor* apGhost) noexcept
{
    constexpr auto cDisableLandsWithin = std::chrono::seconds(3);
    static TiltedPhoques::Map<uint32_t, std::chrono::steady_clock::time_point> s_askedAt;

    if (apGhost->IsDisabled())
        return;
    const auto cNow = std::chrono::steady_clock::now();
    auto* pExtension = apGhost->GetExtension();
    if (const auto asked = s_askedAt.find(apGhost->formID); pExtension && pExtension->IsHiddenHere() && asked != s_askedAt.end() && cNow - asked->second < cDisableLandsWithin)
        return;
    s_askedAt[apGhost->formID] = cNow;
    apGhost->Disable();
    if (pExtension)
        pExtension->SetHiddenHere(true);
}

// What the server was last told about a follower of this player: server id -> state.
struct FollowerReport
{
    bool Told{false};
    uint8_t Differs{0}; // checks in a row where the game says otherwise
    uint64_t Visit{0};
};
TiltedPhoques::Map<uint32_t, FollowerReport> s_followerReports;

// Temporary actors this game made that now belong to another player and are out of view: server id -> local actor.
// The server sends such an actor back as a character without a reference, so every client makes a copy of it.
// The client that made it remembers it here, does not announce it again, and takes it back as that same actor.
// Otherwise one creature becomes two, and an actor/copy pair crashes on travel (`live-copy-abandon`).
// The actors this game still runs or shows at a disconnect are added, since the server gives their characters to another player meanwhile.
// A record lasts until the server removes the character, or, after a reconnect, until the server has not sent it back in time (RunHandedAwayAfterConnect).
struct HandedAway
{
    uint32_t FormId{};
    uint32_t BaseFormId{}; // 0 when the actor was already gone from the game when it was let go
};
TiltedPhoques::Map<uint32_t, HandedAway> s_handedAway;

// The records there were at the last connect, and when the ones the server has not sent back by then are dropped.
TiltedPhoques::Vector<uint32_t> s_handedAwayAtConnect;
std::chrono::steady_clock::time_point s_handedAwayDropAt;

// Whether the phase waits on a package of an NPC remote here.
// Packages only complete on the client running the NPC's AI, so this copy of the scene can't get past the phase on its own.
static bool IsPhaseStuckOnRemotePackage(BGSScene* apScene, uint32_t aPhaseIndex) noexcept
{
    // A phase with completion conditions ends once they pass, even mid-action, so this copy catches up within milliseconds.
    const BGSScenePhase* pPhase = apScene->phases[aPhaseIndex];
    if (!pPhase || pPhase->HasCompletionConditions())
        return false;

    for (BGSSceneAction* pAction : apScene->actions)
    {
        if (!pAction || pAction->GetType() != BGSSceneAction::Type::kPackage || !pAction->BlocksPhase(aPhaseIndex))
            continue;

        Actor* pActor = Cast<Actor>(apScene->owningQuest ? apScene->owningQuest->GetAliasedRef(pAction->actorId) : nullptr);
        ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
        if (pExtension && pExtension->IsRemote())
            return true;
    }

    return false;
}

// Whether the local copy of the line's scene voices it itself or already did, so the sender's would cut it off and end the phase early.
// A copy stuck in an earlier phase on a remote NPC's package never reaches the line, so it plays the sender's.
static bool IsLineVoicedByLocalScene(Actor* apActor, const GameId& acSceneId, uint32_t aScenePhase) noexcept
{
    BGSScene* pScene = apActor->GetCurrentScene();
    if (!acSceneId || !pScene || !pScene->isPlaying || pScene->formID != World::Get().GetModSystem().GetGameId(acSceneId))
        return false;

    // At or past the sender's phase. A phase index past the end means the scene is starting or ending here.
    const uint32_t cPhase = pScene->currentPhaseIndex;
    if (cPhase >= aScenePhase || cPhase >= pScene->phases.length)
        return true;

    return !IsPhaseStuckOnRemotePackage(pScene, cPhase);
}

// The game's first call for a voice line only starts loading its lip file, and plays nothing.
// So a line is asked for again once that file has loaded, which also moves the NPC's mouth.
struct PendingLine
{
    String File;
    GameId SceneId;
    uint32_t ScenePhase{};
    std::chrono::steady_clock::time_point AskedAt{};
};
// By server id: a copy's form id can pass to another actor while a line waits.
TiltedPhoques::Map<uint32_t, PendingLine> s_pendingLines;

// A scene line left to this game's own copy of the scene, played after all if that scene says nothing here.
// A copy runs no AI, so its scene can sit in a phase without voicing the line until its owner's game says the step before is complete.
struct SceneLine
{
    String File;
    uint32_t SceneId{};
    std::chrono::steady_clock::time_point HeardAt{};
};
TiltedPhoques::Map<uint32_t, SceneLine> s_sceneLines;

// By scene form id: when a sender's line last played for a scene that stayed silent here.
TiltedPhoques::Map<uint32_t, std::chrono::steady_clock::time_point> s_silentScenes;

bool StartLine(Actor* apActor, const char* acpFile) noexcept
{
    // The game's speak call reads the speaker's AI process for its lip sync without checking it.
    // An actor switched on or rebuilt a moment ago can have none yet, so its line waits.
    if (!apActor->currentProcess)
        return false;

    constexpr uint32_t cNoSound = 0xFFFFFFFF;
    uint32_t soundHandle[3]{};
    apActor->SpeakSound(acpFile, soundHandle);
    const bool cStarted = soundHandle[0] != cNoSound;
    // The speak hook does not see a replayed line, so the sync audit hears it here.
    if (cStarted)
        SpeechAudit::NoteLine(apActor->formID, acpFile, SpeechAudit::kPlayed);
    return cStarted;
}

// Reads the load state of the actor's lip file the way the game's own dialogue does (0x14066da92).
bool IsLipLoading(const Actor* apActor) noexcept
{
    constexpr size_t cLipEntry = 0x3B8;
    constexpr size_t cLoadState = 0xC;
    constexpr uint32_t cLoadStateBits = 0x70000000;
    constexpr uint32_t cQueued = 0x10000000;
    constexpr uint32_t cLoading = 0x20000000;

    const uint8_t* const pHighData = apActor->GetHighProcessData();
    if (!pHighData)
        return false;

    const uint8_t* pEntry = *reinterpret_cast<const uint8_t* const*>(pHighData + cLipEntry);
    if (!pEntry)
        return false;

    const uint32_t cState = *reinterpret_cast<const uint32_t*>(pEntry + cLoadState) & cLoadStateBits;
    return cState == cQueued || cState == cLoading;
}

// Whether the actor's voice plays here: the handle the game's speak call keeps in the high process data (0x14065a5c0), asked of the audio manager.
bool IsVoicePlaying(const Actor* apActor) noexcept
{
    using TIsPlaying = bool(const uint32_t* apHandle);
    POINTER_SKYRIMSE(TIsPlaying, s_isPlaying, 67620, 66359);
    constexpr size_t cVoiceHandle = 0x2FC;

    const uint8_t* const pHigh = apActor->GetHighProcessData();
    if (!pHigh || !s_isPlaying.Get())
        return false;

    const uint32_t cHandle[3]{*reinterpret_cast<const uint32_t*>(pHigh + cVoiceHandle), 0, 0};
    return s_isPlaying.Get()(cHandle);
}

void RunPendingLines() noexcept
{
    constexpr auto cLipWait = std::chrono::seconds(1);
    constexpr auto cGiveUpAfter = std::chrono::seconds(3);
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = s_pendingLines.begin(); it != s_pendingLines.end();)
    {
        const PendingLine& cLine = it->second;
        Actor* pActor = Utils::GetByServerId<Actor>(it->first);
        if (!pActor || !pActor->GetNiNode() || pActor->actorState.IsDeadOrDying() || IsLineVoicedByLocalScene(pActor, cLine.SceneId, cLine.ScenePhase))
        {
            // A line this game's own scene voices is heard there through the speak hook.
            if (pActor && (!pActor->GetNiNode() || pActor->actorState.IsDeadOrDying()))
                SpeechAudit::NoteLine(pActor->formID, cLine.File.c_str(), SpeechAudit::kNotHeardHere);
            it = s_pendingLines.erase(it);
            continue;
        }

        const auto cWaited = std::chrono::duration_cast<std::chrono::milliseconds>(cNow - cLine.AskedAt);
        if (cWaited < cLipWait && IsLipLoading(pActor))
        {
            ++it;
            continue;
        }

        if (StartLine(pActor, cLine.File.c_str()))
        {
            spdlog::info("Dialogue: {:X} says {}; started here after {} ms", pActor->formID, cLine.File.c_str(), cWaited.count());
            it = s_pendingLines.erase(it);
        }
        else if (cWaited > cGiveUpAfter)
        {
            spdlog::warn("Dialogue: {:X} says {}; the game had not started it after {} ms, so it is dropped", pActor->formID, cLine.File.c_str(), cWaited.count());
            SpeechAudit::NoteLine(pActor->formID, cLine.File.c_str(), SpeechAudit::kNotStarted);
            it = s_pendingLines.erase(it);
        }
        else
            ++it;
    }
}

/**
 * Say a scene line from its speaker's game on the copy here, and leave the copy's own part in the scene as it is.
 *
 * @param apActor The copy.
 * @param aServerId Its server id.
 * @param acFile The voice file.
 */
void SayOnCopy(Actor* apActor, const uint32_t aServerId, const String& acFile) noexcept
{
    // No scene id for the wait: it would otherwise be left to this game's scene.
    if (!StartLine(apActor, acFile.c_str()))
        s_pendingLines[aServerId] = PendingLine{acFile, GameId{}, 0, std::chrono::steady_clock::now()};
}

// A scene line left to this game's scene: if the scene speaks here, it voices the line; if it stays silent, the sender's line plays.
// Judged by any line of the scene rather than this file: a copy can say another variant, or say it a little before or after the sender.
void RunSceneLines() noexcept
{
    constexpr auto cSpokeWithin = std::chrono::seconds(6);         // before the sender's line arrived: a scene running a little ahead
    constexpr auto cFirstWait = std::chrono::seconds(3);           // a scene not yet seen silent, or a copy still talking
    constexpr auto cSilentWait = std::chrono::milliseconds(800);   // a scene that stayed silent for its last line
    constexpr auto cSilentFor = std::chrono::seconds(30);
    constexpr float cVoiceReach = 4096.f;
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = s_sceneLines.begin(); it != s_sceneLines.end();)
    {
        const SceneLine& cLine = it->second;
        const auto cWaited = cNow - cLine.HeardAt;
        Actor* pActor = Utils::GetByServerId<Actor>(it->first);
        if (SceneLines::SceneSpokeSince(cLine.SceneId, cLine.HeardAt - cSpokeWithin))
        {
            spdlog::info("Dialogue: {:X} says {}; this scene speaks here too, so it voices the line", pActor ? pActor->formID : 0, cLine.File.c_str());
            s_silentScenes.erase(cLine.SceneId);
            it = s_sceneLines.erase(it);
            continue;
        }

        const auto cSilent = s_silentScenes.find(cLine.SceneId);
        const bool cKnownSilent = cSilent != s_silentScenes.end() && cNow - cSilent->second < cSilentFor;
        const bool cTalking = pActor && IsVoicePlaying(pActor);
        if (cWaited < (cKnownSilent && !cTalking ? cSilentWait : cFirstWait))
        {
            ++it;
            continue;
        }

        const PlayerCharacter* pPlayer = PlayerCharacter::Get();
        bool said = false;
        if (pActor && pPlayer && pActor->GetNiNode() && !pActor->actorState.IsDeadOrDying())
        {
            const float cDistance = glm::distance(static_cast<glm::vec3>(pActor->position), static_cast<glm::vec3>(pPlayer->position));
            if (cDistance < cVoiceReach)
            {
                spdlog::info("Dialogue: {:X} says {}; this scene said nothing here for {} ms, so the sender's line plays", pActor->formID, cLine.File.c_str(),
                             std::chrono::duration_cast<std::chrono::milliseconds>(cWaited).count());
                s_silentScenes[cLine.SceneId] = cNow;
                SayOnCopy(pActor, it->first, cLine.File);
                said = true;
            }
        }
        if (pActor && !said)
            SpeechAudit::NoteLine(pActor->formID, cLine.File.c_str(), SpeechAudit::kNotHeardHere);
        it = s_sceneLines.erase(it);
    }
}

// References standing here whose teleport was refused, and when.
// The server sends that teleport right before it takes a character through a door and out of this player's view.
TiltedPhoques::Map<uint32_t, std::chrono::steady_clock::time_point> s_teleportsRefused;

// Actors found with no cell, which nothing would announce later.
TiltedPhoques::Vector<entt::entity> s_notAnnounced;

// Whether this actor is one that was handed away, and as which server character.
bool IsHandedAway(const Actor* apActor, uint32_t& aServerId) noexcept
{
    for (const auto& [serverId, entry] : s_handedAway)
    {
        if (entry.FormId != apActor->formID)
            continue;
        if (entry.BaseFormId != 0 && (!apActor->baseForm || apActor->baseForm->formID != entry.BaseFormId))
            continue;
        aServerId = serverId;
        return true;
    }
    return false;
}

// Copies this client still had when its last connection ended: form id -> base form id.
// The clean-up on connect deletes them instead of announcing them to the server as new characters.
// The base is kept because the game reuses freed ids; an id also leaves this map when the game removes the actor.
TiltedPhoques::Map<uint32_t, uint32_t> s_lastConnectionCopies;

// Removed copies the game still holds handles on: disabled, and freed once the game lets go (CopyRemovalPolicy.h).
// The list never holds more than kMaxWaiting, whatever the game does, so copies cannot pile up.
// RecentDeletes records every deletion, so the crash handler can tell when a register points at a freed copy.
/** A removed copy on the waiting list. */
struct WaitingCopy
{
    uint32_t FormId{};
    uint32_t Handle{}; // tells this copy from a later actor on the same form id
    std::chrono::steady_clock::time_point QueuedAt{};
    CopyRemovalDiag::RemovalPath QueuedBy{}; // TEMPORARY: the removal that queued it, for the CopyWait line
};

TiltedPhoques::Vector<WaitingCopy> s_waitingCopies;

/**
 * Put a removed copy on the waiting list: it is queued to be switched off at the start of the next frame, and freed once the game lets go of it (RunWaitingCopies).
 *
 * @param apActor The copy; never null.
 * @param aFormId Its form id.
 * @param aQueuedBy The removal that queues it.
 */
void QueueWaitingCopy(const Actor* apActor, const uint32_t aFormId, const CopyRemovalDiag::RemovalPath aQueuedBy) noexcept
{
    FrameStartSwitchOff::Queue(apActor);
    s_waitingCopies.push_back(WaitingCopy{aFormId, apActor->GetHandle().handle.iBits, std::chrono::steady_clock::now(), aQueuedBy});
}

// The copies whose switch-off already waits for the save load asked for, so each is logged once.
std::vector<uint32_t> s_leftToLoad;

/**
 * Leave queued switch-offs to the save load asked for, which deletes every copy itself.
 * They go back to the queue: after the load their handles find nothing, and a load that does not go ahead lets them be switched off then.
 *
 * @param acHandles The queued handles, each once.
 */
void LeaveSwitchOffsToLoad(const std::vector<uint32_t>& acHandles) noexcept
{
    for (const uint32_t cHandle : acHandles)
    {
        if (std::find(s_leftToLoad.begin(), s_leftToLoad.end(), cHandle) != s_leftToLoad.end())
            continue;
        s_leftToLoad.push_back(cHandle);
        if (const Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(cHandle)))
            spdlog::info("CopyOff: {:X} left as it is: a save load was asked for, and the load deletes it", pActor->formID);
    }
    FrameStartSwitchOff::PutBack(acHandles);
}

/**
 * Check whether this game itself switched a copy off: it is off, and our own code did not switch it off (ActorExtension::OffByOurCode).
 * A script on the copy's base can do that as its 3D loads, such as the Headsman's DefaultDisableSelfOnLoad once the player is past Helgen.
 *
 * @param apActor The copy; never null.
 * @return True when it is off and our code did not switch it off.
 */
bool IsSwitchedOffByThisGame(Actor* apActor) noexcept
{
    const ActorExtension* pExtension = apActor->GetExtension();
    return apActor->IsDisabled() && pExtension && !pExtension->OffByOurCode;
}

/**
 * Have the server send a removed copy's character again by announcing the cell again, unless this game itself switched the copy off.
 * A copy gone with its cell (a load door) or switched off by our own code (FallStop, a base rebuilt) comes back that way.
 * One a script of this game switched off would come back only to be switched off again, round after round.
 *
 * @param aFormId The removed copy.
 * @param aOffByThisGame True when this game itself switched it off (IsSwitchedOffByThisGame, read before it was removed).
 */
void ReannounceUnlessOffByThisGame(const uint32_t aFormId, const bool aOffByThisGame) noexcept
{
    if (aOffByThisGame)
    {
        spdlog::info("Reannounce: copy {:X} was switched off by this game itself, not by its cell unloading or by our code; its character is not asked for again",
                     aFormId);
        return;
    }
    DiscoveryService::RequestCellReannounce();
}

// The waiting entry of that actor, by handle as well as id, or null when it is not waiting to be freed.
WaitingCopy* FindWaitingCopy(const Actor* apActor) noexcept
{
    if (s_waitingCopies.empty())
        return nullptr;
    const uint32_t cHandle = apActor->GetHandle().handle.iBits;
    const auto it = std::find_if(s_waitingCopies.begin(), s_waitingCopies.end(),
                                 [apActor, cHandle](const WaitingCopy& acWaiting) { return acWaiting.FormId == apActor->formID && acWaiting.Handle == cHandle; });
    return it != s_waitingCopies.end() ? &*it : nullptr;
}

Actor* RememberOwnCopy(Actor* apActor) noexcept
{
    if (!apActor)
        return nullptr;

    // A waiting copy on this id is gone: its entry must not take the mark off the new one.
    std::erase_if(s_waitingCopies, [cFormId = apActor->formID](const WaitingCopy& acWaiting) { return acWaiting.FormId == cFormId; });
    CopyRegistry::AddOwnCopy(apActor->formID);
    return apActor;
}

struct BaseMatch
{
    bool Differs = false;       // the owner's base is not this side's base
    bool Foreign = false;       // and it is another kind of creature
    TESNPC* pOwnerBase = nullptr;
};

// Compares the owner's base with the local one: a differing base is "foreign" when it is another kind of creature.
// Same name means same kind: a levelled list mixes humanoid races freely (Nord and Breton bandits share one graph).
// Only when the names differ does the race decide (Elk vs Deer is foreign; Dragon vs Blood Dragon is not).
// Two people are never foreign, whatever their races: a stand-in made from the owner's pick would lose the name its reference shows.
// Races come from Actor::race and TESNPC::raceForm; if those disagree for the local actor, the race is not trusted.
BaseMatch CompareBase(World& aWorld, Actor* apActor, const GameId& acRemoteBaseId, const bool aLog) noexcept
{
    BaseMatch match{};
    if (acRemoteBaseId == GameId{})
        return match;

    const uint32_t cRemoteBaseId = aWorld.GetModSystem().GetGameId(acRemoteBaseId);

    // The owner sends a temporary levelled actor as its original NPC: the same original here is the same NPC.
    if (const TESNPC* pOriginal = LeveledNpcSystem::GetOriginalBase(apActor); pOriginal && pOriginal->formID == cRemoteBaseId)
        return match;

    const TESNPC* pLocalBase = Cast<TESNPC>(apActor->baseForm);
    if (pLocalBase && pLocalBase->IsTemporary())
        pLocalBase = pLocalBase->GetTemplateBase();

    if (!cRemoteBaseId || !pLocalBase || pLocalBase->formID == cRemoteBaseId)
        return match;

    TESNPC* pRemoteBase = Cast<TESNPC>(TESForm::GetById(cRemoteBaseId));
    if (!pRemoteBase)
        return match;

    match.Differs = true;
    match.pOwnerBase = pRemoteBase;

    const char* pLocalName = pLocalBase->fullName.value.AsAscii();
    const char* pRemoteName = pRemoteBase->fullName.value.AsAscii();

    const bool sameName = std::strcmp(pLocalName ? pLocalName : "", pRemoteName ? pRemoteName : "") == 0;

    const char* pHow;
    if (sameName)
    {
        match.Foreign = false;
        pHow = "name";
    }
    else if (apActor->race && pLocalBase->raceForm.race == apActor->race && pRemoteBase->raceForm.race)
    {
        match.Foreign = pRemoteBase->raceForm.race != apActor->race && !(Actor::IsPersonRace(apActor->race) && Actor::IsPersonRace(pRemoteBase->raceForm.race));
        pHow = "race";
    }
    else
    {
        match.Foreign = true;
        pHow = "name, race unreadable";
    }

    if (aLog)
        spdlog::info("Base form differs on reference {:X}: owner has {:X} ({}), this side {:X} ({}); {} (decided by {})", apActor->formID, cRemoteBaseId,
                     pRemoteName ? pRemoteName : "?", pLocalBase->formID, pLocalName ? pLocalName : "?",
                     match.Foreign ? "another kind of creature" : "same kind, synced normally", pHow);

    return match;
}

// Fallback when no copy could be made: the local creature is adopted but never fed the owner's animation data.
// That data belongs to a graph it does not have; without it the creature slides instead of freezing.
void MarkForeignGraph(World& aWorld, const entt::entity aEntity, Actor* apActor, const GameId& acRemoteBaseId) noexcept
{
    if (!CompareBase(aWorld, apActor, acRemoteBaseId, true).Foreign)
        return;

    if (auto* pAnimation = aWorld.try_get<RemoteAnimationComponent>(aEntity))
        pAnimation->ForeignGraph = true;
    if (auto* pInterpolation = aWorld.try_get<InterpolationComponent>(aEntity))
        pInterpolation->ForeignGraph = true;
}

// The NPC record the owner's game sent by its server id, or null when this game has none.
TESNPC* SentNpc(World& aWorld, const GameId& acId) noexcept
{
    return Cast<TESNPC>(TESForm::GetById(aWorld.GetModSystem().GetGameId(acId)));
}

/**
 * Tell whether one of this game's own actors is the NPC the server sends, and not another one under a number used again, as after the server was restarted.
 *
 * @param aWorld The world.
 * @param acActor The actor.
 * @param acMessage The character the server sends.
 * @return True when it was made from the same NPC, and from the same pick of its level list; false for a player.
 */
bool IsActorOfSentNpc(World& aWorld, const Actor& acActor, const CharacterSpawnRequest& acMessage) noexcept
{
    const TESNPC* pSent = acMessage.IsPlayer ? nullptr : SentNpc(aWorld, acMessage.BaseId);
    const TESNPC* pBase = Cast<TESNPC>(acActor.baseForm);
    if (!pSent || !pBase)
        return false;

    // A levelled actor's base is made at run time, so its owner sends the NPC it was made from, or the template of its base.
    const bool cSameNpc = pBase == pSent || LeveledNpcSystem::GetOriginalBase(&acActor) == pSent || (pBase->IsTemporary() && pBase->GetTemplateBase() == pSent);
    const TESNPC* pOwnPick = acActor.GetLeveledPick();
    const TESNPC* pSentPick = SentNpc(aWorld, acMessage.LeveledNpcPickId);
    return cSameNpc && (!pOwnPick || !pSentPick || pOwnPick == pSentPick);
}

// The base a copy of the owner's temporary actor is made from: the owner's leveled pick, else the template base.
// A leveled base with a pick is built the game's way, so the copy keeps what the pick does not give it.
// Example: a cart passenger "Miner" takes only its looks from a list that picked a Dawnguard soldier, and keeps its own name and outfit.
// A named base whose name differs from the pick's is kept: the pick is only where its stats come from.
// Example: Boethiah Cultist B0E87 takes its stats from Bandit Marauder 39D25 and must not appear as a bandit.
TESNPC* BaseForCopy(World& aWorld, const CharacterSpawnRequest& acMessage) noexcept
{
    TESNPC* pBase = SentNpc(aWorld, acMessage.BaseId);
    if (acMessage.LeveledNpcPickId == GameId{})
        return pBase;

    TESNPC* pPick = SentNpc(aWorld, acMessage.LeveledNpcPickId);
    const char* pBaseName = pBase ? pBase->fullName.value.AsAscii() : nullptr;
    const char* pPickName = pPick ? pPick->fullName.value.AsAscii() : nullptr;
    if (pPick && LeveledNpcSystem::IsLeveledNpcBase(pBase))
    {
        if (TESNPC* pBuilt = LeveledNpcSystem::BuildBase(pBase, pPick))
        {
            spdlog::info("Copy for server id {:X} built from its levelled base {:X} ({}) and the levelled pick {:X} ({})", acMessage.ServerId, pBase->formID,
                         pBaseName ? pBaseName : "?", pPick->formID, pPickName ? pPickName : "?");
            return pBuilt;
        }
    }

    if (pPick && pBase && pPick != pBase && pBaseName && *pBaseName && std::strcmp(pBaseName, pPickName ? pPickName : "") != 0)
    {
        spdlog::info("Copy for server id {:X} made from its own base {:X} ({}), not the levelled pick {:X} ({}) it takes its stats from", acMessage.ServerId, pBase->formID, pBaseName,
                     pPick->formID, pPickName ? pPickName : "?");
        return pBase;
    }
    return pPick ? pPick : pBase;
}

// A copy built from a levelled base keeps the owner's original NPC and pick, as the game's own levelled actors do.
// This game then sends both on when it runs the copy itself.
void KeepLeveledSource(World& aWorld, Actor* apCopy, const CharacterSpawnRequest& acMessage) noexcept
{
    if (!apCopy || !apCopy->baseForm || !apCopy->baseForm->IsTemporary() || acMessage.LeveledNpcPickId == GameId{})
        return;

    TESNPC* pBase = SentNpc(aWorld, acMessage.BaseId);
    TESNPC* pPick = SentNpc(aWorld, acMessage.LeveledNpcPickId);
    if (pPick && LeveledNpcSystem::IsLeveledNpcBase(pBase))
        apCopy->SetLeveledCreature(pBase, pPick);
}

// Bodies asked to be revived while switched off, by form id.
// A disabled actor has no 3D and the game's revival does not take, so each waits for its switch on.
TiltedPhoques::Vector<uint32_t> s_revivalsOnSwitchOn;

// Actors whose life follows their owner's whatever this game's save says: ones the leader's game switched on here.
// A plugin uses the same soldier battle after battle, so a body left from an earlier one is no death this game saw first.
// One its owner revived is marked by the server instead (RevivedSinceDeath), so that a game joining later knows it too.
std::unordered_set<uint32_t> s_lifeFollowsOwner;

// When an actor was last switched on here, and by which game.
struct SwitchedOn
{
    std::chrono::steady_clock::time_point At{};
    // By the leader's game; otherwise by this game's own script, with the leader here too.
    bool ByLeadersGame{};
};

// For a moment after its switch on, an actor is the leader's game's to announce: that game's plugin or quest placed it, or runs the same script.
// This game's actor then becomes its copy.
// Announced from here first, the leader's own becomes a copy for a moment and loses the first action it makes as it appears, such as a dragon's take-off.
TiltedPhoques::Map<uint32_t, SwitchedOn> s_switchedOn;
constexpr auto cWaitForLeader = 5s;

// Placed actors that were another game's copies here until this game let go of them: server id -> form id.
// A record lasts until the server removes the character or the connection ends, so the server still has each one listed.
TiltedPhoques::Map<uint32_t, uint32_t> s_droppedCopies;

/**
 * Remember that an actor was switched on here just now, so that the leader's game gets to announce it first (WaitsForLeader).
 *
 * @param aFormId The actor.
 * @param aByLeadersGame Whether the leader's game switched it on, not this game's own script.
 */
void NoteSwitchedOn(const uint32_t aFormId, const bool aByLeadersGame) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto entry = s_switchedOn.begin(); entry != s_switchedOn.end();)
        entry = cNow - entry->second.At > 1min ? s_switchedOn.erase(entry) : std::next(entry);
    s_switchedOn[aFormId] = SwitchedOn{cNow, aByLeadersGame};
}

/**
 * Check whether an actor did something here by itself within the last few seconds.
 *
 * @param aWorld The world.
 * @param apActor The actor.
 * @param aWithin How long ago at most.
 * @return True when this game carried out an action of its own for it in that time.
 */
bool ActedHereWithin(const World& aWorld, Actor* apActor, const std::chrono::milliseconds aWithin) noexcept
{
    const ActorExtension* pExtension = apActor ? apActor->GetExtension() : nullptr;
    if (!pExtension || pExtension->LatestAnimation.EventName.empty())
        return false;
    const uint64_t cNow = aWorld.GetTick();
    return cNow >= pExtension->LatestAnimation.Tick && cNow - pExtension->LatestAnimation.Tick <= static_cast<uint64_t>(aWithin.count());
}

/**
 * Give an actor that becomes another game's copy what its owner's actions are replayed with.
 * A dragon switched on here a moment ago may have perched by itself before its owner's game announced it, and a perched one refuses its owner's flight.
 * Only a dragon's graph stays stuck like that; a walking NPC's takes the next step, and a graph started anew would stand a seated one up.
 *
 * @param aWorld The world.
 * @param aEntity Its entity.
 * @param apActor The actor.
 * @param aJustSwitchedOn Whether it was switched on here and waited for its owner's game since.
 */
void SetUpReplay(World& aWorld, const entt::entity aEntity, Actor* apActor, const bool aJustSwitchedOn) noexcept
{
    AnimationSystem::Setup(aWorld, aEntity);
    aWorld.get<RemoteAnimationComponent>(aEntity).ResetBeforeFirstAction = aJustSwitchedOn && apActor->IsDragon() && ActedHereWithin(aWorld, apActor, cWaitForLeader);
}

/**
 * Check whether the party leader's copy stands loaded here, so that the leader's game has this place loaded too.
 *
 * @param aWorld The world.
 * @return True when it has its 3D here.
 */
bool IsLeaderHere(World& aWorld) noexcept
{
    const uint32_t cLeaderId = aWorld.GetPartyService().GetLeaderPlayerId();
    const auto view = aWorld.view<FormIdComponent, PlayerComponent, RemoteComponent>();
    return std::any_of(std::begin(view), std::end(view),
                       [view, cLeaderId](const entt::entity aEntity)
                       {
                           if (view.get<PlayerComponent>(aEntity).Id != cLeaderId)
                               return false;
                           Actor* pLeader = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(aEntity).Id));
                           return pLeader && pLeader->GetNiNode();
                       });
}

/**
 * Check whether an actor is still another game's on the server, after this game let go of its copy of it.
 *
 * @param aFormId The actor.
 * @return True when the server still has it.
 */
bool IsDroppedCopy(const uint32_t aFormId) noexcept
{
    return std::any_of(s_droppedCopies.begin(), s_droppedCopies.end(), [aFormId](const auto& acDropped) { return acDropped.second == aFormId; });
}

// True while the leader's game may still announce an actor switched on here; logs the wait's end when nothing came.
// A body here whose life follows its owner's waits for as long as it takes: announced from here, this game's save would make it the party's body.
// One this game's script switched off and on again is not waited for while the server still has it: no other game announces it again, and announced from here it is that game's copy at once.
bool WaitsForLeader(const Actor* apActor, const bool aIsLeader) noexcept
{
    const auto cIt = s_switchedOn.find(apActor->formID);
    if (cIt == s_switchedOn.end())
        return false;
    if (aIsLeader)
    {
        s_switchedOn.erase(cIt);
        return false;
    }
    if (!cIt->second.ByLeadersGame && IsDroppedCopy(apActor->formID))
    {
        spdlog::info("Actor {:X} was switched on by this game's own script and is still another game's on the server; announced at once", apActor->formID);
        return false;
    }
    constexpr auto cForever = std::chrono::steady_clock::time_point::max();
    if (cIt->second.At == cForever || std::chrono::steady_clock::now() - cIt->second.At < cWaitForLeader)
        return true;
    const auto cSeconds = std::chrono::duration_cast<std::chrono::seconds>(cWaitForLeader).count();
    if (apActor->IsDead() && s_lifeFollowsOwner.contains(apActor->formID))
    {
        spdlog::info("Actor {:X} is a body here, and the leader's game sent no character within {} s of its switch on; left for that game to announce", apActor->formID, cSeconds);
        cIt.value().At = cForever;
        return true;
    }
    spdlog::info("Actor {:X}: no character from the leader's game within {} s of its switch on; announced here", apActor->formID, cSeconds);
    s_switchedOn.erase(cIt);
    return false;
}

// A body whose 3D stands has no death left to play, so it goes straight into its ragdoll.
void LayDownBody(Actor* apActor) noexcept
{
    BSFixedString ragdoll("RagdollInstant");
    apActor->SendAnimationEvent(&ragdoll);
}

// An NPC dead in this game that its owner's game has alive: a death that game never saw, kept by its save.
// It is one killed behind a stand-in, or in a cell the other game did not have, or after its last save.
// Stood up here, it is a dead soldier walking again, a different one in each game.
// So a generic one stays dead here, as it lies; a unique one follows its owner, since a quest may have brought it back.
// So does one in s_lifeFollowsOwner, and one its owner's game revived since its last death (aRevivedAtOwner, the server's mark).
// That revive is a death the owner did see: a siege brings its soldiers back, and a body from an earlier siege is no reason to kill them.
// A kill made here where the owner did not see it, after that revive, is lost: the body stands up again, as it does at the owner.
bool IsDeadAgainstOwner(Actor* apActor, bool aDeadAtOwner, bool aRevivedAtOwner) noexcept
{
    if (aDeadAtOwner || !apActor || !apActor->IsDead())
        return false;
    if (apActor->GetExtension() && apActor->GetExtension()->IsPlayer())
        return false;
    if (aRevivedAtOwner)
    {
        spdlog::info("Death sync: {:X} is dead here, but its owner's game revived it since its last death; it follows its owner", apActor->formID);
        return false;
    }
    if (s_lifeFollowsOwner.contains(apActor->formID))
        return false;
    const auto* pBase = Cast<TESNPC>(apActor->baseForm);
    return pBase && !pBase->actorData.IsUnique();
}

// Its owner is sent a killing blow, the way this player's own killing blow on a copy goes, so that it dies there too.
// It goes straight to the server: a body is not one of this game's tracked actors, so a HealthChangeEvent finds no entity.
void SendKillingBlowToOwner(TransportService& aTransport, const Actor* apActor, uint32_t aServerId) noexcept
{
    if (aServerId == 0)
        return;
    constexpr float cKillingBlow = 100000.f;
    RequestHealthChangeBroadcast request{};
    request.Id = aServerId;
    request.DeltaHealth = -cKillingBlow;
    request.Tick = aTransport.GetClock().GetCurrentTick();
    aTransport.Send(request);
    spdlog::info("DeathWins: {:X} (server id {:X}) is dead here but alive in its owner's game; kept dead here, and its owner is sent a killing blow", apActor->formID,
                 aServerId);
}

// Spawns the owner's creature and turns the local one into a ghost.
// Returns null when no copy could be made; the caller then adopts the local creature.
Actor* StandInForForeignCreature(Actor* apLocal, TESNPC* apOwnerBase) noexcept
{
    Actor* pCopy = RememberOwnCopy(Actor::Create(apOwnerBase));
    if (!pCopy)
    {
        spdlog::warn("Ghost: could not create a copy of {:X} for reference {:X}, adopting the local creature instead", apOwnerBase->formID, apLocal->formID);
        return nullptr;
    }

    const TESNPC* pLocalBase = Cast<TESNPC>(apLocal->baseForm);
    if (pLocalBase && pLocalBase->IsTemporary())
        pLocalBase = pLocalBase->GetTemplateBase();

    CopyRegistry::SetStandIn(apLocal->formID, pCopy->formID);

    // Only a loaded creature is disabled now: one without 3D may be in the middle of being disposed of by the game.
    // Disabling it then crashes in the game's movement code (SkyrimVR.exe+0x714EB2).
    // One that is not loaded is disabled once it loads (ProcessNewEntity).
    const bool cLoaded = apLocal->GetNiNode() != nullptr && !apLocal->IsDeleted() && !apLocal->IsStillLoading();
    if (cLoaded)
        HideGhost(apLocal);

    spdlog::info("Ghost: reference {:X} rolled as {} ({:X}) here but the owner has {} ({:X}); copy {:X} stands in for it and the local one is {}", apLocal->formID,
                 pLocalBase ? pLocalBase->fullName.value.AsAscii() : "?", pLocalBase ? pLocalBase->formID : 0, apOwnerBase->fullName.value.AsAscii(), apOwnerBase->formID,
                 pCopy->formID, cLoaded ? "disabled" : "not loaded here (disabled once it loads)");
    return pCopy;
}

void EnableGhost(const uint32_t aGhostFormId) noexcept
{
    if (IsProcessExiting())
        return;

    Actor* pGhost = Cast<Actor>(TESForm::GetById(aGhostFormId));
    if (pGhost)
        StopHiding(pGhost);
    s_releasedGhosts.push_back(aGhostFormId);
    spdlog::info("Ghost: reference {:X} is a normal local creature again{}", aGhostFormId, pGhost ? "" : " (not loaded)");
}

/**
 * Leave a quest twin's ghost switched off as its stand-in is deleted by the game that ran it: no ghost any more, now off as this game's own.
 * Its hidden mark goes, so a save keeps it off. Only one switched off already: any other comes back as a ghost does, when its stand-in goes.
 *
 * @param aGhostFormId The ghost's form id.
 */
void LeaveGhostOff(const uint32_t aGhostFormId) noexcept
{
    Actor* pGhost = Cast<Actor>(TESForm::GetById(aGhostFormId));
    if (!pGhost || !pGhost->IsDisabled() || !pGhost->GetExtension())
    {
        spdlog::info("QuestTwins: the leader's actor that stood in for {:X} was deleted; this game's own is not switched off here, so it comes back", aGhostFormId);
        return;
    }
    CopyRegistry::ForgetGhost(aGhostFormId);
    pGhost->GetExtension()->SetHiddenHere(false);
    spdlog::info("QuestTwins: the leader's actor that stood in for {:X} was deleted by its game; this game's own stays switched off", aGhostFormId);
}

// Another player's follower is shown on a copy, and this game's own reference stays as its save has it.
// Null when no copy can be made or a save would keep her hidden; she is then shown on the reference, as any other NPC.
Actor* FollowerCopy(Actor* apLocal, TESNPC* apOwnerBase, const uint32_t aServerId, const uint32_t aPlayerId) noexcept
{
    if (!apOwnerBase || !Actor::IsSaveGuarded())
    {
        spdlog::warn("Follower: {:X} (server id {:X}) stays on this game's own reference: {}", apLocal->formID, aServerId, apOwnerBase ? "saves are not guarded" : "no base to copy");
        return nullptr;
    }
    Actor* pCopy = StandInForForeignCreature(apLocal, apOwnerBase);
    if (!pCopy)
        return nullptr;
    pCopy->GetExtension()->SetFollowerCopy(true);
    spdlog::info("Follower: {:X} (server id {:X}) is player {:X}'s; copy {:X} shows her, and this game's own reference is left as it is", apLocal->formID, aServerId, aPlayerId, pCopy->formID);
    return pCopy;
}

// Called for every temporary actor this client deletes: if it was a stand-in, its ghost comes back.
void ReleaseGhostOf(const uint32_t aCopyFormId) noexcept
{
    if (const auto cGhost = CopyRegistry::TakeGhostOfCopy(aCopyFormId))
        EnableGhost(*cGhost);
}

uint32_t OutstandingHandles(const Actor* apActor) noexcept
{
    return static_cast<uint32_t>(apActor->handleRefObject.refCount) & 0x3FF;
}

void FreeCopy(Actor* apActor, const uint32_t aFormId, const char* acpWhy) noexcept
{
    const uint32_t refWord = static_cast<uint32_t>(apActor->handleRefObject.refCount);
    RecentDeletes::Record(apActor, aFormId, refWord & 0x3FF, refWord, 0);
    // session-report.py parses this line; keep the colon before the reason.
    spdlog::info("Temporary Remote Deleted {:X}: {}", aFormId, acpWhy);
    apActor->Delete();
    CopyRegistry::ForgetOwnCopy(aFormId); // the game may give this id to an actor of its own next
}

void RunWaitingCopies() noexcept
{
    if (s_waitingCopies.empty())
        return;

    static std::chrono::steady_clock::time_point s_next;
    const auto now = std::chrono::steady_clock::now();
    if (now < s_next)
        return;
    s_next = now + 250ms;

    TiltedPhoques::Vector<WaitingCopy> stillWaiting;
    stillWaiting.reserve(s_waitingCopies.size());

    for (const WaitingCopy& waiting : s_waitingCopies)
    {
        // By handle: the game reuses a freed form id, and an id lookup would then free the actor that has it now.
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(waiting.Handle));
        const uint32_t waitedMs = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now - waiting.QueuedAt).count());
        if (!pActor || pActor->IsDeleted() || !pActor->IsTemporary())
        {
            // TEMPORARY: which waiting copies are found gone, and how soon after they were queued (live-copy-grid-edge).
            CopyRemovalDiag::LogGoneWhileWaiting(waiting.FormId, pActor, waiting.QueuedBy, waitedMs);
            CopyRegistry::ForgetOwnCopy(waiting.FormId);
            continue; // gone already, which is the outcome we wanted
        }

        const bool overBound = stillWaiting.size() >= CopyRemovalPolicy::kMaxWaiting;
        const uint32_t handles = OutstandingHandles(pActor);
        const auto reason = CopyRemovalPolicy::ReleaseReason(handles, waitedMs, overBound);

        if (reason != CopyRemovalPolicy::Released::NotYet)
        {
            FreeCopy(pActor, waiting.FormId, CopyRemovalPolicy::Describe(reason));

            // A copy freed while the game still holds it is the case the wait exists to prevent, so it gets its own warning.
            if (CopyRemovalPolicy::FreedWhileHeld(reason))
                spdlog::warn("CopyFreedHeld: {:X} freed after {} ms with {} handle(s) still outstanding -- {}",
                             waiting.FormId, waitedMs, handles, CopyRemovalPolicy::Describe(reason));
            continue;
        }

        // One that had no 3D when it was queued was left switched on; once its cell gives it 3D it is switched off.
        if (!pActor->IsDisabled() && pActor->GetNiNode() && !pActor->IsStillLoading())
            FrameStartSwitchOff::Queue(pActor);

        stillWaiting.push_back(waiting);
    }

    s_waitingCopies.swap(stillWaiting);
}

void ReleaseAllGhosts() noexcept
{
    for (const auto& [ghost, copy] : CopyRegistry::TakeAllGhosts())
        EnableGhost(ghost);
}

// A ghost disabled while its cell loads can get its 3D back from the game and fight, unknown to the server.
// So every two seconds a loaded ghost that is enabled again is disabled again.
// Only one with 3D that is not deleted and no longer loading is touched: disabling one the game is disposing of crashes (SkyrimVR.exe+0x714EB2).
void RunGhostChecks() noexcept
{
    static std::chrono::steady_clock::time_point s_nextCheck{};
    static TiltedPhoques::Map<uint32_t, uint32_t> s_redisabled; // ghost form id -> times disabled again
    const auto cNow = std::chrono::steady_clock::now();
    // The first check two seconds after a ghost appears, not in the frame it was hidden, when its disable has not landed yet.
    if (CopyRegistry::Ghosts().empty())
    {
        s_nextCheck = cNow + std::chrono::seconds(2);
        return;
    }
    if (cNow < s_nextCheck || IsProcessExiting())
        return;
    s_nextCheck = cNow + std::chrono::seconds(2);

    TiltedPhoques::Vector<uint32_t> noLongerFollowers;
    for (const auto& [ghost, copy] : CopyRegistry::Ghosts())
    {
        Actor* pGhost = Cast<Actor>(TESForm::GetById(ghost));
        // Hidden with no copy only as this player's follower: after a load of a save where she is not one, she is not hidden any more.
        if (pGhost && copy == 0 && !pGhost->IsPlayerFollower())
        {
            noLongerFollowers.push_back(ghost);
            continue;
        }
        if (!pGhost || pGhost->IsDisabled() || !pGhost->GetNiNode() || pGhost->IsDeleted() || pGhost->IsStillLoading())
            continue;
        HideGhost(pGhost);
        const uint32_t cTimes = ++s_redisabled[ghost];
        if (cTimes == 1 || cTimes % 10 == 0)
            spdlog::info("Ghost: reference {:X} was enabled again with its 3D while copy {:X} stands in; disabled again ({} times)", ghost, copy, cTimes);
    }

    for (const uint32_t cGhost : noLongerFollowers)
    {
        CopyRegistry::ForgetGhost(cGhost);
        EnableGhost(cGhost);
    }
}
//! The values a copy that is to be dead starts with: a little health, so that it lives until it is killed with its 3D.
//! With none it dies as they are set, with nothing played, and the kill finds it dead and leaves it on its feet.
//! Never for a body already dead here: no kill would come to take that health, and it gets back up.
ActorValues ValuesUntilKilled(const ActorValues& acValues) noexcept
{
    ActorValues values = acValues;
    if (auto it = values.ActorValuesList.find(ActorValueInfo::kHealth); it != values.ActorValuesList.end() && it->second <= 0.f)
        it.value() = 1.f;
    return values;
}

/**
 * Choose the values a copy takes from its owner's.
 * A copy that is to be dead and is still alive here gets ValuesUntilKilled; any other copy gets the owner's values as they are.
 *
 * @param acValues The owner's values.
 * @param aDeadAtOwner Whether the character is dead in its owner's game.
 * @param apActor The copy the values are for.
 * @return The values to set on the copy.
 */
ActorValues ValuesForCopy(const ActorValues& acValues, const bool aDeadAtOwner, Actor* apActor) noexcept
{
    return aDeadAtOwner && !apActor->IsDead() ? ValuesUntilKilled(acValues) : acValues;
}

//! The values a player's fresh copy starts with: visible, and health never below a quarter of its maximum.
//! The server's stored values for a respawning player can be the negative health from the death.
//! A copy that starts that low goes down before the owner's real health arrives; the owner's game decides deaths.
ActorValues StandingValues(const ActorValues& acValues, const uint32_t aFormId) noexcept
{
    ActorValues values = acValues;
    // Invisibility (54) travels with every other value; a copy born invisible stays invisible until a reconnect.
    if (auto inv = values.ActorValuesList.find(ActorValueInfo::kInvisibility); inv != values.ActorValuesList.end() && inv->second != 0.f)
    {
        spdlog::info("Remote player {:X} copy would have spawned invisible ({:.2f}); spawned visible instead", aFormId, inv->second);
        inv.value() = 0.f;
    }
    auto it = values.ActorValuesList.find(ActorValueInfo::kHealth);
    if (it == values.ActorValuesList.end())
        return values;
    const auto max = values.ActorMaxValuesList.find(ActorValueInfo::kHealth);
    const float floor = PlayerCopyHealth::LeastAtStart(max != values.ActorMaxValuesList.end() ? max->second : 0.f);
    if (it->second < floor)
    {
        spdlog::info("Remote player {:X} copy would have spawned with the owner's health {:.0f} (a copy that starts down never gets up); started at {:.0f} instead", aFormId, it->second, floor);
        it.value() = floor;
    }
    return values;
}

/**
 * Choose the values a copy takes from its spawn message.
 * A player's copy never starts down, and a body that is to be dead lives until it is killed with its 3D.
 *
 * @param acMessage The spawn message from the server.
 * @param apActor The copy the values are for.
 * @return The owner's values, adjusted for the copy.
 */
ActorValues SpawnValues(const CharacterSpawnRequest& acMessage, Actor* apActor) noexcept
{
    if (acMessage.IsPlayer)
        return StandingValues(acMessage.InitialActorValues, apActor->formID);
    return ValuesForCopy(acMessage.InitialActorValues, acMessage.IsDead, apActor);
}

/**
 * Set up a copy of another game's character from its spawn message.
 * The copy is marked remote, turned and placed in this player's cell, and given the owner's values.
 * An NPC copy is also marked as waiting for its 3D step, so a death before that step is logged (SpawnDeathDiag).
 * A player's copy is also marked as one, and its entity gets the player's component.
 *
 * @param aWorld The world that holds the character's entity.
 * @param aEntity The character's entity.
 * @param apActor The copy.
 * @param acMessage The spawn message from the server.
 * @param acPosition Where the copy is placed.
 */
void SetUpCopyFromSpawn(World& aWorld, const entt::entity aEntity, Actor* apActor, const CharacterSpawnRequest& acMessage, const NiPoint3& acPosition) noexcept
{
    apActor->GetExtension()->SetRemote(true);
    // Marked before its values, which a copy can die of, so a death before the 3D step is logged with its stack (SpawnDeathDiag).
    apActor->GetExtension()->AwaitingFirst3D = !acMessage.IsPlayer;
    apActor->rotation.x = acMessage.Rotation.x;
    apActor->rotation.z = acMessage.Rotation.y;
    apActor->MoveTo(PlayerCharacter::Get()->parentCell, acPosition);
    apActor->SetActorValues(SpawnValues(acMessage, apActor));

    apActor->GetExtension()->SetPlayer(acMessage.IsPlayer);
    if (acMessage.IsPlayer)
    {
        apActor->SetIgnoreFriendlyHit(true);
        apActor->SetPlayerRespawnMode();
        // The copy stays essential (it cannot die here), but may get up again once its owner's real health arrives.
        apActor->SetNoBleedoutRecovery(false);
        aWorld.emplace_or_replace<PlayerComponent>(aEntity, acMessage.PlayerId);
    }
}

/**
 * Kill a fresh copy or bring it back, so that it is dead or alive as in its owner's game.
 * A copy that is to be dead but has no 3D yet is left alive; the WaitingFor3D step kills it once it has its 3D.
 * Killed before that, it dies with nothing played, and that step then finds it dead and leaves it standing.
 *
 * @param apActor The copy.
 * @param aDeadAtOwner Whether the character is dead in its owner's game.
 */
void MatchOwnersLife(Actor* apActor, const bool aDeadAtOwner) noexcept
{
    if (apActor->IsDead() == aDeadAtOwner)
        return;
    if (!aDeadAtOwner)
        apActor->Respawn();
    else if (apActor->GetNiNode())
        apActor->Kill();
}

/**
 * Find the server id of a character that speaks, so that its line can be sent.
 * A speaker with no entity is not shared with the server, and is skipped without a word.
 * One with an entity but no server id yet is logged, as an error.
 *
 * @param aWorld The world that holds the characters' entities.
 * @param aFormId The speaker's form id.
 * @param acpCaller The calling function's name, for the log line.
 * @return The server id, or nothing when the line cannot be sent.
 */
std::optional<uint32_t> SpeakerServerId(World& aWorld, const uint32_t aFormId, const char* acpCaller) noexcept
{
    const auto cEntity = Utils::FindByFormId(aWorld.view<FormIdComponent>(entt::exclude<ObjectComponent>), aFormId);
    if (!cEntity)
        return std::nullopt;

    const auto cServerId = Utils::GetServerId(*cEntity);
    if (!cServerId)
        spdlog::error("{}: server id not found for form id {:X}", acpCaller, aFormId);
    return cServerId;
}

// Measurement: an NPC this game runs that travels while it lies down (bleedout, essential down, knocked down).
// Players saw downed essential NPCs slide along the floor; this says on whose game, and in which state.
// Called with each movement update of the NPC, ten to thirty times a second; one line per NPC at most every five seconds.
void NoteDownedTravel(uint32_t aFormId) noexcept
{
    struct Down
    {
        NiPoint3 From;
        std::chrono::steady_clock::time_point Since;
        std::chrono::steady_clock::time_point SaidAt;
    };
    static TiltedPhoques::Map<uint32_t, Down> s_down;

    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    const uint32_t cFlags = pActor ? pActor->actorState.flags1 : 0;
    const uint32_t cLife = ActorState::LifeStateOf(cFlags);
    const uint32_t cKnock = (cFlags >> 25) & 0x7; // KNOCK_STATE_ENUM: 0 normal, anything else on the way down or up
    const bool cDown = pActor && !pActor->actorState.IsDeadOrDying() && (pActor->actorState.IsBleedingOut() || cLife == LifeStates::kUnconscious || cKnock != 0);
    if (!cDown)
    {
        s_down.erase(aFormId);
        return;
    }

    const auto cNow = std::chrono::steady_clock::now();
    auto [it, fresh] = s_down.try_emplace(aFormId, Down{pActor->position, cNow, {}});
    if (fresh || cNow - it->second.Since < 1s)
        return;
    const NiPoint3 cAt = pActor->position;
    const float dx = cAt.x - it->second.From.x, dy = cAt.y - it->second.From.y, dz = cAt.z - it->second.From.z;
    const float cMoved = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (cMoved > 30.f && cNow - it->second.SaidAt > 5s)
    {
        it.value().SaidAt = cNow;
        spdlog::info("DownedTravel: own NPC {:X} moved {:.0f} units in {} ms while down (life state {}, knock state {}), now at ({:.0f})", aFormId, cMoved,
                     std::chrono::duration_cast<std::chrono::milliseconds>(cNow - it->second.Since).count(), cLife, cKnock, cAt);
    }
    it.value().From = cAt;
    it.value().Since = cNow;
}

// Whether an actor is in this player's loaded area: it has its 3D and its cell is attached.
bool IsActorLoadedHere(Actor* apActor) noexcept
{
    const TESObjectCELL* pCell = apActor ? apActor->GetParentCellEx() : nullptr;
    return pCell && pCell->IsAttached() && apActor->GetNiNode();
}

// Whether a place is in this player's loaded area: an interior cell attached here, or an exterior cell of the player's
// worldspace within the loaded grid (uGridsToLoad 5, which the server enforces: two cells either side of the centre).
bool IsPlaceLoadedHere(World& aWorld, const GameId& acWorldSpaceId, const GameId& acCellId, const Vector3_NetQuantize& acPosition) noexcept
{
    if (!acWorldSpaceId)
    {
        const auto* pCell = Cast<TESObjectCELL>(TESForm::GetById(aWorld.GetModSystem().GetGameId(acCellId)));
        return pCell && pCell->IsAttached();
    }

    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const TESWorldSpace* pPlayerWorldSpace = pPlayer ? pPlayer->GetWorldSpace() : nullptr;
    const TES* pTES = TES::Get();
    if (!pPlayerWorldSpace || !pTES || pPlayerWorldSpace->formID != aWorld.GetModSystem().GetGameId(acWorldSpaceId))
        return false;

    const GridCellCoords cCoordinates = GridCellCoords::CalculateGridCellCoords(acPosition);
    return std::abs(cCoordinates.X - pTES->centerGridX) <= 2 && std::abs(cCoordinates.Y - pTES->centerGridY) <= 2;
}

/**
 * Check whether a character whose copy waits for its 3D belongs beside this player, so that its copy is put in the player's cell.
 * Another player inside an interior goes by that interior, the cell the server last sent for them: it must be this player's cell.
 * Any other character goes by the loaded grid around this player outdoors, wider for a dragon, and waits while this player is indoors.
 * Not IsPlaceLoadedHere: a spawn message names no worldspace, and a dragon counts from farther away.
 *
 * @param aWorld The world, for the mod ids.
 * @param acSpawn The character's spawn message, with its cell as the server last sent it.
 * @param acPosition Where its owner last reported it.
 * @param apPlayerCell This player's cell.
 * @param aPlayerOutdoors True when this player is in a worldspace.
 * @param acPlayerGrid The centre of the loaded grid around this player.
 * @return True when its copy is to be put in this player's cell.
 */
bool IsWaitingCharacterHere(World& aWorld, const CharacterSpawnRequest& acSpawn, const glm::vec3& acPosition, const TESObjectCELL* apPlayerCell, bool aPlayerOutdoors,
                            const GridCellCoords& acPlayerGrid) noexcept
{
    // Only a player's: on each of their cell changes the server sends every other game their new cell or removes them, which keeps it current here.
    if (acSpawn.IsPlayer)
    {
        const auto* pCell = Cast<TESObjectCELL>(TESForm::GetById(aWorld.GetModSystem().GetGameId(acSpawn.CellId)));
        if (pCell && pCell->IsInterior())
            return pCell == apPlayerCell;
    }

    if (!aPlayerOutdoors)
        return false;

    // A dragon can fight well outside the 5x5 grid, so it is created at the server's wide range too.
    // Not a stand-in (FormId set): outside the loaded cells the game deletes it at once, and it would be remade every frame.
    const bool cIsDragon = acSpawn.IsDragon && acSpawn.FormId == GameId{};
    const GridCellCoords cCharacterCoords = GridCellCoords::CalculateGridCellCoords(acPosition.x, acPosition.y);
    return GridCellCoords::IsCellInGridCell(cCharacterCoords, acPlayerGrid, cIsDragon);
}

} // namespace

CharacterService::CharacterService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_referenceAddedConnection = m_dispatcher.sink<ActorAddedEvent>().connect<&CharacterService::OnActorAdded>(this);
    m_referenceRemovedConnection = m_dispatcher.sink<ActorRemovedEvent>().connect<&CharacterService::OnActorRemoved>(this);
    m_inventoryChangesConnection = m_dispatcher.sink<NotifyInventoryChanges>().connect<&CharacterService::OnNotifyInventoryChanges>(this);
    m_equipmentChangesConnection = m_dispatcher.sink<NotifyEquipmentChanges>().connect<&CharacterService::OnNotifyEquipmentChanges>(this);

    m_updateConnection = m_dispatcher.sink<UpdateEvent>().connect<&CharacterService::OnUpdate>(this);
    m_actionConnection = m_dispatcher.sink<ActionEvent>().connect<&CharacterService::OnActionEvent>(this);

    m_connectedConnection = m_dispatcher.sink<ConnectedEvent>().connect<&CharacterService::OnConnected>(this);
    m_disconnectedConnection = m_dispatcher.sink<DisconnectedEvent>().connect<&CharacterService::OnDisconnected>(this);

    m_assignCharacterConnection = m_dispatcher.sink<AssignCharacterResponse>().connect<&CharacterService::OnAssignCharacter>(this);
    m_characterSpawnConnection = m_dispatcher.sink<CharacterSpawnRequest>().connect<&CharacterService::OnCharacterSpawn>(this);
    m_referenceMovementSnapshotConnection = m_dispatcher.sink<ServerReferencesMoveRequest>().connect<&CharacterService::OnReferencesMoveRequest>(this);
    m_actionEventsConnection = m_dispatcher.sink<NotifyActionEvents>().connect<&CharacterService::OnNotifyActionEvents>(this);
    m_factionsConnection = m_dispatcher.sink<NotifyFactionsChanges>().connect<&CharacterService::OnFactionsChanges>(this);
    m_ownershipTransferConnection = m_dispatcher.sink<NotifyOwnershipTransfer>().connect<&CharacterService::OnOwnershipTransfer>(this);
    m_removeCharacterConnection = m_dispatcher.sink<NotifyRemoveCharacter>().connect<&CharacterService::OnRemoveCharacter>(this);
    m_clashConnection = m_dispatcher.sink<NotifyClash>().connect<&CharacterService::OnNotifyClash>(this);
    m_arrowNockedConnection = m_dispatcher.sink<NotifyArrowNocked>().connect<&CharacterService::OnNotifyArrowNocked>(this);

    m_mountConnection = m_dispatcher.sink<MountEvent>().connect<&CharacterService::OnMountEvent>(this);
    m_notifyMountConnection = m_dispatcher.sink<NotifyMount>().connect<&CharacterService::OnNotifyMount>(this);

    m_initPackageConnection = m_dispatcher.sink<InitPackageEvent>().connect<&CharacterService::OnInitPackageEvent>(this);
    m_newPackageConnection = m_dispatcher.sink<NotifyNewPackage>().connect<&CharacterService::OnNotifyNewPackage>(this);

    m_notifyRespawnConnection = m_dispatcher.sink<NotifyRespawn>().connect<&CharacterService::OnNotifyRespawn>(this);
    m_beastFormChangeConnection = m_dispatcher.sink<BeastFormChangeEvent>().connect<&CharacterService::OnBeastFormChange>(this);

    m_addExperienceEventConnection = m_dispatcher.sink<AddExperienceEvent>().connect<&CharacterService::OnAddExperienceEvent>(this);
    m_syncExperienceConnection = m_dispatcher.sink<NotifySyncExperience>().connect<&CharacterService::OnNotifySyncExperience>(this);

    m_dialogueEventConnection = m_dispatcher.sink<DialogueEvent>().connect<&CharacterService::OnDialogueEvent>(this);
    m_dialogueSyncConnection = m_dispatcher.sink<NotifyDialogue>().connect<&CharacterService::OnNotifyDialogue>(this);

    m_subtitleEventConnection = m_dispatcher.sink<SubtitleEvent>().connect<&CharacterService::OnSubtitleEvent>(this);
    m_subtitleSyncConnection = m_dispatcher.sink<NotifySubtitle>().connect<&CharacterService::OnNotifySubtitle>(this);

    m_actorTeleportConnection = m_dispatcher.sink<NotifyActorTeleport>().connect<&CharacterService::OnNotifyActorTeleport>(this);

    m_partyJoinedConnection = aDispatcher.sink<PartyJoinedEvent>().connect<&CharacterService::OnPartyJoinedEvent>(this);
    m_partyLeadChangedConnection = aDispatcher.sink<PartyLeadChangedEvent>().connect<&CharacterService::OnPartyLeadChanged>(this);
}

// A copy just made for this character has this form id, so no other character may still point at it.
// The game reuses a deleted actor's id, and a character whose copy is gone would otherwise drive the new actor.
void CharacterService::ClaimCopyId(const entt::entity aEntity, const uint32_t aFormId) const noexcept
{
    auto view = m_world.view<RemoteComponent>();
    for (const auto other : view)
    {
        if (other == aEntity)
            continue;
        auto& remoteComponent = view.get<RemoteComponent>(other);
        if (remoteComponent.CachedRefId != aFormId)
            continue;

        spdlog::warn("Copy id {:X} now belongs to server character {:X}; server character {:X} still pointed at it (its own copy is gone) and "
                     "gets a new one", aFormId, m_world.get<RemoteComponent>(aEntity).Id, remoteComponent.Id);
        remoteComponent.CachedRefId = 0;
        if (const auto* pFormId = m_world.try_get<FormIdComponent>(other); pFormId && pFormId->Id == aFormId)
            m_world.remove<FormIdComponent>(other);
    }
}

void CharacterService::DeleteRemoteEntityComponents(entt::entity aEntity) const noexcept
{
    m_world.remove<FaceGenComponent, InterpolationComponent, RemoteAnimationComponent, RemoteComponent, CacheComponent, WaitingFor3D, PlayerComponent>(aEntity);
}

void CharacterService::DeclineOwnership(const uint32_t aServerId, const uint32_t aOwnershipEpoch) const noexcept
{
    RequestOwnershipTransfer request{};
    request.ServerId = aServerId;
    request.OwnershipEpoch = aOwnershipEpoch;
    request.Reason = OwnershipReleaseReason::DeclineGrant;
    m_transport.Send(request);
}

void CharacterService::ReconcileActorData(
    const entt::entity aEntity, Actor* apActor, const uint32_t aOwnershipEpoch, const ActorData& acActorData, const bool aApplyInventory, const bool aIsLocalOwner) noexcept
{
    if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(aEntity))
    {
        pWaitingFor3D->SpawnRequest.InitialActorValues = acActorData.InitialActorValues;
        pWaitingFor3D->SpawnRequest.InventoryContent = acActorData.InitialInventory;
        pWaitingFor3D->SpawnRequest.IsDead = acActorData.IsDead;
        pWaitingFor3D->SpawnRequest.RevivedSinceDeath = acActorData.RevivedSinceDeath;
        pWaitingFor3D->SpawnRequest.IsWeaponDrawn = acActorData.IsWeaponDrawn;
        pWaitingFor3D->SpawnRequest.OwnershipEpoch = aOwnershipEpoch;
    }

    if (!apActor)
        return;

    // The server's mark, kept for an announcement from here (BuildActorData).
    if (ActorExtension* pExtension = apActor->GetExtension())
        pExtension->RevivedSinceDeath = acActorData.RevivedSinceDeath;

    apActor->SetActorValues(ValuesForCopy(acActorData.InitialActorValues, acActorData.IsDead, apActor));

    if (aApplyInventory)
    {
        // Equipping and unequipping read the actor's AI process: an actor not loaded here has none, and the game crashes on it.
        if (!apActor->HasLoadedProcess())
        {
            PendingInventory pending{acActorData.InitialInventory, apActor, 0, aOwnershipEpoch};
            if (const auto* pRemote = m_world.try_get<RemoteComponent>(aEntity))
                pending.ServerId = pRemote->Id;
            else if (const auto* pLocal = m_world.try_get<LocalComponent>(aEntity))
                pending.ServerId = pLocal->Id;
            m_pendingInventories[apActor->formID] = std::move(pending);
            spdlog::info("Inventory of {:X} kept until the actor is loaded here (no AI process yet)", apActor->formID);
        }
        else
        {
            m_pendingInventories.erase(apActor->formID);
            const Inventory currentInventory = apActor->GetActorInventory();
            if (currentInventory.Entries != acActorData.InitialInventory.Entries || currentInventory.CurrentMagicEquipment != acActorData.InitialInventory.CurrentMagicEquipment)
                apActor->SetActorInventory(acActorData.InitialInventory);
        }
    }

    if (apActor->IsDead() != acActorData.IsDead)
    {
        if (acActorData.IsDead)
        {
            // A copy still waiting for its 3D is killed by that step, so that it falls.
            // A body this game now owns has no such step left.
            if (aIsLocalOwner || !m_world.any_of<WaitingFor3D>(aEntity))
                apActor->Kill();
        }
        // An owner keeps its local death, and the death sync reports it.
        else if (aIsLocalOwner)
            spdlog::warn("Keeping actor {:X} dead although the server has it alive", apActor->formID);
        else if (IsDeadAgainstOwner(apActor, false, acActorData.RevivedSinceDeath))
        {
            const auto* pRemote = m_world.try_get<RemoteComponent>(aEntity);
            SendKillingBlowToOwner(m_transport, apActor, pRemote ? pRemote->Id : 0);
        }
        else
            apActor->Respawn();
    }

    if (aIsLocalOwner)
    {
        // A remote draw correction may still be queued when an ownership grant arrives.
        m_weaponDrawUpdates.erase(apActor->formID);

        if (apActor->actorState.IsWeaponDrawn() != acActorData.IsWeaponDrawn)
            apActor->SetWeaponDrawnEx(acActorData.IsWeaponDrawn);
    }
    else
    {
        WeaponDrawData draw(acActorData.IsWeaponDrawn);
        if (const auto* pAnimation = m_world.try_get<RemoteAnimationComponent>(aEntity))
            draw.m_actionTickWhenQueued = pAnimation->LastRanAction.Tick;
        m_weaponDrawUpdates[apActor->formID] = draw;
    }
}

/**
 * Ask the server for an actor another game runs, at the ownership epoch this game knows; the reason picks the server's rule.
 * False when no request went out: the actor is not loaded, is a player or a player's summon, or is not a copy here.
 */
bool CharacterService::RequestOwnership(const uint32_t aFormId, const uint32_t aServerId, const entt::entity aEntity, const ClaimReason aReason) const noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (!pActor)
    {
        spdlog::warn("Cannot request ownership of actor {:X} because its form {:X} is unavailable", aServerId, aFormId);
        return false;
    }

    ActorExtension* pExtension = pActor->GetExtension();
    if (pExtension->IsRemotePlayer())
    {
        spdlog::warn("Cannot request ownership of remote player actor {:X}", aServerId);
        return false;
    }

    if (pActor->IsPlayerSummon())
    {
        spdlog::warn("Cannot request ownership of remote player summon {:X}", aServerId);
        return false;
    }

    const auto* pRemoteComponent = m_world.try_get<RemoteComponent>(aEntity);
    if (!pRemoteComponent || pRemoteComponent->Id != aServerId || pRemoteComponent->OwnershipEpoch == 0)
        return false;

    RequestOwnershipClaim request;
    request.ServerId = aServerId;
    request.ExpectedOwnershipEpoch = pRemoteComponent->OwnershipEpoch;
    // The server lets a player claim their own follower whoever leads the party (see CanClaimOwnership).
    // A body is nobody's follower: it goes by the rules for bodies, flag or no flag.
    request.Follower = pActor->IsPlayerFollower() && !pActor->IsDead();
    request.KillingBlow = aReason == ClaimReason::KillingBlow;
    request.Held = aReason == ClaimReason::Held;

    if (!m_transport.Send(request))
        return false;

    return true;
}

void CharacterService::ClaimForKillingBlow(const uint32_t aFormId) noexcept
{
    constexpr auto cKillWithin = std::chrono::seconds(3);

    auto view = m_world.view<FormIdComponent, RemoteComponent>();
    const auto cActorEntity = Utils::FindByFormId(view, aFormId);
    if (!cActorEntity)
        return;

    const uint32_t cServerId = view.get<RemoteComponent>(*cActorEntity).Id;
    const auto cNow = std::chrono::steady_clock::now();
    if (const auto pending = m_killingBlows.find(cServerId); pending != m_killingBlows.end() && cNow < pending->second)
        return;

    if (!RequestOwnership(aFormId, cServerId, *cActorEntity, ClaimReason::KillingBlow))
        return;
    m_killingBlows[cServerId] = cNow + cKillWithin;
    spdlog::info("KillingBlow: {:X} (server id {:X}) is protected, so its owner's game cannot let this player kill it; asked for it, to kill it here", aFormId, cServerId);
}

// A revive does not take on an actor switched off, or one still without its 3D.
static bool CanTakeRevival(Actor* apActor) noexcept
{
    return !apActor->IsDisabled() && apActor->GetNiNode() && !apActor->IsStillLoading();
}

void CharacterService::ReviveActor(const uint32_t aFormId) noexcept
{
    constexpr auto cReviveWithin = std::chrono::seconds(3);

    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (!pActor || !pActor->IsDead())
        return;

    if (!CanTakeRevival(pActor))
    {
        if (std::find(s_revivalsOnSwitchOn.begin(), s_revivalsOnSwitchOn.end(), aFormId) == s_revivalsOnSwitchOn.end())
            s_revivalsOnSwitchOn.push_back(aFormId);
        return;
    }

    // Revived here directly: this game's own actor, whose word reaches every game, or a body dead only here.
    auto view = m_world.view<FormIdComponent, RemoteComponent>();
    const auto cActorEntity = Utils::FindByFormId(view, aFormId);
    if (!cActorEntity || !view.get<RemoteComponent>(*cActorEntity).DeadAtOwner)
    {
        pActor->Respawn();
        return;
    }

    const uint32_t cServerId = view.get<RemoteComponent>(*cActorEntity).Id;
    if (!RequestOwnership(aFormId, cServerId, *cActorEntity))
        return;
    m_revivals[cServerId] = std::chrono::steady_clock::now() + cReviveWithin;
    spdlog::info("Revive: {:X} (server id {:X}) is another game's, and only its owner's word reaches every game; asked for it, to revive it here", aFormId, cServerId);
}

void CharacterService::RunRevivalsOnSwitchOn() noexcept
{
    std::erase_if(s_revivalsOnSwitchOn, [this](const uint32_t aFormId)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
        if (!pActor || !pActor->IsDead())
            return true;
        if (!CanTakeRevival(pActor))
            return false;

        spdlog::info("Revive: {:X} is switched on, and revived as it asked to be", aFormId);
        ReviveActor(aFormId);
        return true;
    });
}

/**
 * A loaded game has each reference as its save has it, so what is disabled now is not this game's hiding.
 * One still enabled is hidden again by the ghost checks, and enabling one the save disabled would be wrong.
 * The server is sent what the player now carries, after the inventory changes already waiting to be sent.
 */
void CharacterService::OnGameLoaded() noexcept
{
    s_revivalsOnSwitchOn.clear();
    // A load sends no inventory changes, so the server still lists what the player had before it.
    m_world.GetRunner().Queue([&transport = m_transport] { ServerInventory::SendOwn(transport); });

    const auto forget = [](const uint32_t aFormId)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
        if (ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr)
            pExtension->SetHiddenHere(false);
    };

    for (const auto& [ghost, copy] : CopyRegistry::Ghosts())
        forget(ghost);
    for (const PendingGhostEnable& acPending : s_pendingGhostEnables)
        forget(acPending.FormId);
    s_pendingGhostEnables.clear();
}

/**
 * Switch off the copies queued since the last frame (FrameStartSwitchOff): removed copies, and copies whose ragdoll falls away under the ground (FallStop).
 * While a save load is asked for they wait for it, as the load deletes them.
 * Called on the main thread at the start of a frame.
 */
void CharacterService::DisableQueuedCopies() noexcept
{
    // Once the game has built a save load request, it carries out a switch-off only inside the load, after the load has deleted the copy, and crashes on it (SkyrimVR.exe+0x714EB2).
    const bool cLoadAsked = SaveLoad::IsLoadAsked();
    if (!cLoadAsked)
        s_leftToLoad.clear();

    std::vector<uint32_t> handles = FrameStartSwitchOff::TakeQueued();
    if (handles.empty() || IsProcessExiting())
        return;

    // A copy can be queued twice in a frame (removed by discovery, then by the server); its disable has not landed yet the second time.
    std::sort(handles.begin(), handles.end());
    handles.erase(std::unique(handles.begin(), handles.end()), handles.end());

    if (cLoadAsked)
    {
        LeaveSwitchOffsToLoad(handles);
        return;
    }

    for (const uint32_t cHandle : handles)
    {
        // By handle: the game reuses a freed form id.
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(cHandle));
        if (!pActor || pActor->IsDeleted() || !pActor->IsTemporary() || pActor->IsDisabled())
            continue;
        // One without 3D may be in the middle of being disposed of by the game, which disabling crashes; it waits unseen until it is freed.
        if (!pActor->GetNiNode() || pActor->IsStillLoading())
        {
            spdlog::info("CopyOff: {:X} left as it is: it has no 3D, so the game may be disposing of it", pActor->formID);
            continue;
        }
        // A loot window still open on it would let the player take items whose data the game frees with the copy.
        if (ContainerMenuRefresh::CloseIfShowing(pActor))
            spdlog::info("CopyOff: {:X} closed the container menu showing it before switching it off", pActor->formID);
        pActor->Disable();
#ifdef SKYRIMVR
        const char* cpLanded = pActor->IsDisabled() ? "disabled at once" : "the disable not landed yet";
        // TEMPORARY: where the copy stands as it is switched off (live-copy-grid-edge).
        const std::string cPlace = CopyRemovalDiag::DescribePlace(pActor);
        if (const uint32_t cThread = GetCurrentThreadId(); cThread == GameMainThreadId())
            spdlog::info("CopyOff: {:X} switched off at the start of a frame, on the main thread; {}; {}", pActor->formID, cpLanded, cPlace);
        else
            spdlog::info("CopyOff: {:X} switched off at the start of a frame, on thread {}; {}; {}", pActor->formID, cThread, cpLanded, cPlace);
#endif
    }
}

void CharacterService::FollowOwnersLife(const uint32_t aFormId) noexcept
{
    s_lifeFollowsOwner.insert(aFormId);
}

void CharacterService::LeaderSwitchedOn(const uint32_t aFormId) noexcept
{
    NoteSwitchedOn(aFormId, true);
    AnnounceAgain(aFormId);
}

/**
 * This game's own script switched an actor on, as a party member: the leader's game, when the leader is here too, gets to announce it first.
 * Both games run the same quest script, and the NPCs near the leader are run by the leader's game.
 *
 * @param aFormId The actor, switched on just now.
 */
void CharacterService::SwitchedOnByOwnScript(const uint32_t aFormId) noexcept
{
    // Applying the leader's switch here (ObjectService::ApplyReferenceEnable) reports a switch on too; that one is noted already.
    const auto cNoted = s_switchedOn.find(aFormId);
    if (cNoted != s_switchedOn.end() && cNoted->second.ByLeadersGame)
        return;
    if (IsLeaderHere(m_world))
        NoteSwitchedOn(aFormId, false);
}

void CharacterService::AnnounceAgain(const uint32_t aFormId) noexcept
{
    auto view = m_world.view<FormIdComponent>();
    const auto cActorEntity = Utils::FindByFormId(view, aFormId);
    if (cActorEntity && std::find(s_notAnnounced.begin(), s_notAnnounced.end(), *cActorEntity) == s_notAnnounced.end())
        s_notAnnounced.push_back(*cActorEntity);
}

void CharacterService::DeleteTempActor(const uint32_t aFormId) noexcept
{
    if (IsProcessExiting())
        return;

    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    // Gone already: what it stood in for is not left hidden.
    if (!pActor)
        ReleaseGhostOf(aFormId);
    if (pActor && pActor->IsTemporary())
    {
        const uint32_t refWord = static_cast<uint32_t>(pActor->handleRefObject.refCount);
        const uint32_t handles = refWord & 0x3FF;

        // Freeing a copy the game still holds is a use-after-free.
        // It is disabled and waits like a copy whose cell unloaded, until the game lets go of it (RunWaitingCopies).
        if (CopyRemovalPolicy::OnRemoved(handles, s_waitingCopies.size()) == CopyRemovalPolicy::Action::WaitDisabled)
        {
            spdlog::info("Temporary Remote Held {:X}: {} handle(s) still on it, disabled and queued ({} of {} slots used); the server removed it",
                         aFormId, handles, s_waitingCopies.size() + 1, CopyRemovalPolicy::kMaxWaiting);
            QueueWaitingCopy(pActor, aFormId, CopyRemovalDiag::RemovalPath::Server);
            ReleaseGhostOf(aFormId);
            return;
        }
        if (handles != 0)
            spdlog::warn("CopyFreedHeld: {:X} freed immediately with {} handle(s) still outstanding -- the waiting list was full ({} slots)", aFormId, handles,
                         CopyRemovalPolicy::kMaxWaiting);

        RecentDeletes::Record(pActor, aFormId, handles, refWord, RecentDeletes::kOnServersWord);
        pActor->Delete();
        CopyRegistry::ForgetOwnCopy(aFormId); // the game may give this id to an actor of its own next
        spdlog::info("\tDeleted actor {:X}", aFormId);
        ReleaseGhostOf(aFormId);
    }
}

// An actor without a cell when it was found is announced once it has one: discovery raises an actor only once.
void CharacterService::RunNotAnnounced() const noexcept
{
    if (s_notAnnounced.empty())
        return;

    static std::chrono::steady_clock::time_point s_next;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 1s;

    TiltedPhoques::Vector<entt::entity> entities;
    entities.swap(s_notAnnounced);
    if (!m_transport.IsOnline())
        return;

    for (const entt::entity cEntity : entities)
    {
        if (!m_world.valid(cEntity) || !m_world.all_of<FormIdComponent>(cEntity) || m_world.any_of<RemoteComponent, LocalComponent, WaitingForAssignmentComponent>(cEntity))
            continue;

        const Actor* pActor = Cast<Actor>(TESForm::GetById(m_world.get<FormIdComponent>(cEntity).Id));
        if (!pActor)
            continue;

        const bool cWaitedForLeader = s_switchedOn.contains(pActor->formID);
        if (WaitsForLeader(pActor, m_world.GetPartyService().IsLeader()) || !pActor->parentCell)
        {
            s_notAnnounced.push_back(cEntity);
            continue;
        }

        if (!cWaitedForLeader)
            spdlog::info("Actor {:X} has a cell now; announced to the server", pActor->formID);
        ProcessNewEntity(cEntity);
    }
}

/**
 * Remember this game's own temporary actors that have a server character, as the connection ends.
 * The game keeps them, and the server gives their characters to another player.
 * On the next connect, each is taken back as that same actor when the server sends its character, instead of being announced as a new one.
 */
void CharacterService::RememberOwnActorsAtDisconnect() const noexcept
{
    uint32_t remembered = 0;
    const auto remember = [&remembered](const uint32_t aFormId, const uint32_t aServerId)
    {
        // A copy this client made is not the game's own: it goes on the next connect (s_lastConnectionCopies).
        if (!TESForm::IsTemporaryId(aFormId) || CopyRegistry::IsOwnCopy(aFormId))
            return;
        const Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
        if (!pActor || pActor->IsDeleted() || !pActor->baseForm)
            return;
        s_handedAway[aServerId] = HandedAway{aFormId, pActor->baseForm->formID};
        ++remembered;
    };

    const auto localView = m_world.view<FormIdComponent, LocalComponent>();
    for (const entt::entity cEntity : localView)
        remember(localView.get<FormIdComponent>(cEntity).Id, localView.get<LocalComponent>(cEntity).Id);

    const auto remoteView = m_world.view<FormIdComponent, RemoteComponent>();
    for (const entt::entity cEntity : remoteView)
        remember(remoteView.get<FormIdComponent>(cEntity).Id, remoteView.get<RemoteComponent>(cEntity).Id);

    if (remembered)
        spdlog::info("HandedAway: {} temporary actor(s) of this game's own remembered at the disconnect, to be taken back as the same actors after the next connect", remembered);
}

/**
 * Announce this game's own actors whose characters the server has not sent back since the connect.
 * A restarted server, or a character removed while this game was away, sends nothing, and the actor would never be in sync again.
 */
void CharacterService::RunHandedAwayAfterConnect() const noexcept
{
    if (s_handedAwayAtConnect.empty() || std::chrono::steady_clock::now() < s_handedAwayDropAt || !m_transport.IsOnline())
        return;

    TiltedPhoques::Vector<uint32_t> serverIds;
    serverIds.swap(s_handedAwayAtConnect);

    const auto view = m_world.view<FormIdComponent>();
    for (const uint32_t cServerId : serverIds)
    {
        // Gone from the map: the server sent it back, or removed it.
        const auto handed = s_handedAway.find(cServerId);
        if (handed == s_handedAway.end())
            continue;
        const uint32_t cOwnId = handed->second.FormId;
        s_handedAway.erase(handed);

        const auto cOwnEntity = Utils::FindByFormId(view, cOwnId);
        if (!cOwnEntity || m_world.any_of<RemoteComponent, LocalComponent, WaitingForAssignmentComponent>(*cOwnEntity))
            continue;

        spdlog::info("HandedAway: server character {:X} was not sent back since the connect; actor {:X} is announced as a new character", cServerId, cOwnId);
        ProcessNewEntity(*cOwnEntity);
    }
}

void CharacterService::OnActorAdded(const ActorAddedEvent& acEvent) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(acEvent.FormId));

    if (acEvent.FormId == 0x14)
    {
        pActor->GetExtension()->SetPlayer(true);
    }

    entt::entity entity;

    const auto view = m_world.view<RemoteComponent>();
    // Matches the id and, for a copy this client made, the base too: the game reuses ids (see ClaimCopyId).
    const auto it = std::find_if(
        std::begin(view), std::end(view),
        [&acEvent, view, pActor](entt::entity entity)
        {
            auto& remoteComponent = view.get<RemoteComponent>(entity);
            if (remoteComponent.CachedRefId != acEvent.FormId)
                return false;
            if (remoteComponent.CachedBaseId != 0 && (!pActor || !pActor->baseForm || pActor->baseForm->formID != remoteComponent.CachedBaseId))
                return false;
            return true;
        });

    if (it != std::end(view))
    {
        // An actor the game made again for a known copy starts with a fresh extension: the owner's word on its death is copied over.
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(acEvent.FormId)))
        {
            pActor->GetExtension()->SetRemote(true);
            DeadAtOwner::SetOnActor(pActor, view.get<RemoteComponent>(*it).DeadAtOwner);
        }

        entity = *it;
    }
    else
        entity = m_world.create();

    m_world.emplace_or_replace<FormIdComponent>(entity, acEvent.FormId);
    auto& earlyActions = m_world.emplace_or_replace<EarlyAnimationBufferComponent>(entity).Actions;
    // Any NPC that appears can act before it is found here: that action is kept, and sent with the later ones if this game comes to run it.
    // A dragon a script switches on takes off at once, and its copies never heard of it.
    constexpr auto cJustBefore = 2s;
    if (pActor && ActedHereWithin(m_world, pActor, cJustBefore))
        earlyActions.push_back(pActor->GetExtension()->LatestAnimation);

    ProcessNewEntity(entity);
}

void CharacterService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    if (Actor* pActor = acEvent.pActor)
    {
        // GetExtension() returns null for an actor this client did not allocate, and this runs during the game's teardown.
        if (ActorExtension* pExtension = pActor->GetExtension())
            pExtension->Reconciliation = ActorExtension::ReconciliationStage::None;
    }

    // Freed by the game: its temporary id will name another actor, which must not be taken for this hidden one.
    if (!acEvent.pActor && QuestTwins::ForgetFreedActor(acEvent.FormId))
        spdlog::info("QuestTwins: actor {:X} of this game, hidden behind the leader's, was freed by the game; forgotten", acEvent.FormId);

    m_pendingLeveledConforms.erase(acEvent.FormId);
    m_conformEquipment.erase(acEvent.FormId);
    InterpolationSystem::Forget(acEvent.FormId);

    auto view = m_world.view<FormIdComponent>();
    const auto cActorEntity = Utils::FindByFormId(view, acEvent.FormId);

    if (!cActorEntity)
    {
        // Not an error: the game removes many actors this client never tracked, dozens at once on a cell change.
        spdlog::debug("Actor removed that was not tracked here: {:X}", acEvent.FormId);
        return;
    }

    const auto cId = *cActorEntity;

    auto& formIdComponent = view.get<FormIdComponent>(cId);
    StopTracking(cId, formIdComponent.Id, acEvent.pActor, false);

    VRBodySync::ClearRemotePose(acEvent.FormId);

    spdlog::info("Actor removed, form id: {:X}", acEvent.FormId);
}

void CharacterService::OnUpdate(const UpdateEvent& acUpdateEvent) noexcept
{
#ifdef SKYRIMVR
    SendClashes();
#endif
    {
        PerfScope perfScope("CharacterService::RunSpawnUpdates");
        RunSpawnUpdates();
    }
    {
        PerfScope perfScope("CharacterService::RunLocalUpdates");
        m_world.ctx().at<ActorValueService>().RunDeathStateUpdates();
        RunLocalUpdates();
    }
    {
        PerfScope perfScope("CharacterService::RunEnemyMeterUpdates");
        RunEnemyMeterUpdates();
    }
    {
        PerfScope perfScope("CharacterService::RunRemotePlayerDiag");
        RunRemotePlayerDiag();
        RunOrphanedRemoteDiag();
    }
    {
        PerfScope perfScope("CharacterService::RunWeaponTouch");
        RunWeaponTouch();
    }
    RunWaitingCopies();
    RunNotAnnounced();
    RunHandedAwayAfterConnect();
    RunRevivalsOnSwitchOn();
    RunGhostChecks();
    RunQuestTwins();
    SpawnReveal::Tick();
    RunFollowerReclaims();
    RunLeadTakeover();
    RunLeaderClaims();
    RunFollowerReports();
    RunReleasedGhosts();
    RunPendingLines();
    RunSceneLines();
    Takeover::Run(m_world);
    // TEMPORARY (NpcHitDiag).
    NpcHitDiag::Report();
    NpcHitDiag::NoteTargets(m_world);

    {
        PerfScope perfScope("CharacterService::RunFactionsUpdates");
        RunFactionsUpdates();
    }
    {
        PerfScope perfScope("CharacterService::RunRemoteUpdates");
        RunRemoteUpdates();
    }
    {
        PerfScope perfScope("CharacterService::RunExperienceUpdates");
        RunExperienceUpdates();
    }
    {
        PerfScope perfScope("CharacterService::ApplyCachedWeaponDraws");
        ApplyCachedWeaponDraws(acUpdateEvent);
        ApplyPendingInventories();
    }
    {
        PerfScope perfScope("CharacterService::ProcessLeveledConforms");
        ProcessLeveledConforms();
    }
}

void CharacterService::OnConnected(const ConnectedEvent& acConnectedEvent) const noexcept
{
    // A restarted server, or a character removed while this game was away, never comes back: those records are dropped in a while.
    constexpr auto cSendBackTime = 15s;
    s_handedAwayAtConnect.clear();
    for (const auto& [serverId, entry] : s_handedAway)
        s_handedAwayAtConnect.push_back(serverId);
    s_handedAwayDropAt = std::chrono::steady_clock::now() + cSendBackTime;

    // Go through all the forms that were previously detected
    auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    Vector<entt::entity> entities(view.begin(), view.end());

    for (auto entity : entities)
    {
        auto& formIdComponent = m_world.get<FormIdComponent>(entity);

        // A copy from the previous connection: the server sends its character again in a moment, so this one goes.
        // The game has been running it since the disconnect, so it is freed like a copy the server removes.
        if (const auto leftover = s_lastConnectionCopies.find(formIdComponent.Id); leftover != s_lastConnectionCopies.end())
        {
            const uint32_t cBaseId = leftover->second;
            s_lastConnectionCopies.erase(leftover);

            Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
            if (pActor && !pActor->IsDeleted() && pActor->IsTemporary() && pActor->baseForm && pActor->baseForm->formID == cBaseId)
            {
                const uint32_t refWord = static_cast<uint32_t>(pActor->handleRefObject.refCount);
                const uint32_t handles = refWord & 0x3FF;
                if (CopyRemovalPolicy::OnRemoved(handles, s_waitingCopies.size()) == CopyRemovalPolicy::Action::WaitDisabled)
                {
                    spdlog::info("Leftover copy {:X} from the last connection: {} handle(s) still on it, disabled and queued ({} of {} slots used)",
                                 formIdComponent.Id, handles, s_waitingCopies.size() + 1, CopyRemovalPolicy::kMaxWaiting);
                    QueueWaitingCopy(pActor, formIdComponent.Id, CopyRemovalDiag::RemovalPath::Leftover);
                }
                else
                {
                    spdlog::info("Leftover copy {:X} from the last connection deleted on connect", formIdComponent.Id);
                    RecentDeletes::Record(pActor, formIdComponent.Id, handles, refWord, RecentDeletes::kOnConnect);
                    pActor->Delete();
                }
                continue;
            }
        }

        // Only this client's own copies are deleted; a temporary actor the game made itself is kept and announced.
        // Deleting a game actor while its AI still runs crashes the game (SkyrimVR.exe+0x683850). See CopyRegistry.
        // One the server still has from before is not announced: ProcessNewEntity holds it back until the server sends it (s_handedAway).
        if (TESForm::IsTemporaryId(formIdComponent.Id) && !CopyRegistry::IsOwnCopy(formIdComponent.Id))
        {
            spdlog::info("Temporary actor {:X} was made by the game, not by this client; kept on connect", formIdComponent.Id);
            ProcessNewEntity(entity);
            continue;
        }

        if (TESForm::IsTemporaryId(formIdComponent.Id))
        {
            Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
            if (pActor)
            {
                const uint32_t refWord = static_cast<uint32_t>(pActor->handleRefObject.refCount);
                RecentDeletes::Record(pActor, formIdComponent.Id, refWord & 0x3FF, refWord, RecentDeletes::kOnConnect);
                pActor->Delete();
            }
            CopyRegistry::ForgetOwnCopy(formIdComponent.Id);

            continue;
        }

        ProcessNewEntity(entity);
    }
}

void CharacterService::OnDisconnected(const DisconnectedEvent& acDisconnectedEvent) const noexcept
{
    // The disconnect that comes with quitting arrives while the game is tearing itself down.
    // Touching actors then fires equip events into plugins whose singletons are gone (e.g. Enchantment Art Extender).
    // The process is ending, so the actors are left as they are.
    if (IsProcessExiting())
    {
        spdlog::info("Disconnected while the game is exiting; actors are left alone");
        return;
    }

    s_followerReports.clear();
    // A party joined later switches its actors on again, which marks them again.
    s_lifeFollowsOwner.clear();
    s_switchedOn.clear();
    s_droppedCopies.clear();

    auto remoteView = m_world.view<FormIdComponent, RemoteComponent>();
    for (auto entity : remoteView)
    {
        auto& formIdComponent = remoteView.get<FormIdComponent>(entity);

        auto pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor)
            continue;

        // GetExtension() returns null for an actor this client did not allocate.
        ActorExtension* pExtension = pActor->GetExtension();
        if (!pExtension)
            continue;

        if (pExtension->IsRemotePlayer())
        {
            const uint32_t refWord = static_cast<uint32_t>(pActor->handleRefObject.refCount);
            RecentDeletes::Record(pActor, formIdComponent.Id, refWord & 0x3FF, refWord, RecentDeletes::kOnDisconnect);
            pActor->Delete();
        }
        else
        {
            pExtension->SetRemote(false);
            // The other player's bones stop here: left in place, they would hold the actor in that pose.
            InterpolationSystem::Forget(formIdComponent.Id);
            VRBodySync::ClearRemotePose(formIdComponent.Id);
        }
    }

    // Read before the copy registry and the components are emptied below.
    RememberOwnActorsAtDisconnect();

    // A copy of another player's follower does not stay on as a second one, even one not loaded yet: this game's own comes back with the ghosts below.
    TiltedPhoques::Vector<uint32_t> followerCopies;
    for (const uint32_t cFormId : CopyRegistry::OwnCopies())
    {
        Actor* pCopy = Cast<Actor>(TESForm::GetById(cFormId));
        const ActorExtension* pExtension = pCopy ? pCopy->GetExtension() : nullptr;
        if (pExtension && pExtension->IsFollowerCopy())
            followerCopies.push_back(cFormId);
    }
    for (const uint32_t cFormId : followerCopies)
        DeleteTempActor(cFormId);

    // Every remaining copy now belongs to the game, so the copy registry is emptied; their ids will be reused.
    // The ones still standing are remembered for the clean-up on the next connect (s_lastConnectionCopies).
    // Added to, not replaced: a failed connection attempt also reports a disconnection, with no copies left in the registry.
    for (const uint32_t cFormId : CopyRegistry::OwnCopies())
    {
        const Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        if (pActor && !pActor->IsDeleted() && pActor->baseForm)
            s_lastConnectionCopies[cFormId] = pActor->baseForm->formID;
    }
    CopyRegistry::ForgetAllOwnCopies();
    s_pendingLines.clear();
    s_sceneLines.clear();
    s_silentScenes.clear();
    s_revivalsOnSwitchOn.clear();

    // The lists of actions go too: nothing sends them while offline, and they would only grow.
    m_world.clear<WaitingForAssignmentComponent, LocalComponent, LocalAnimationComponent, RemoteComponent>();

    ReleaseAllGhosts();
    QuestTwins::Forget();
    s_releasedGhosts.clear();
    s_hiddenFollowers.clear();
    for (const auto& [formId, pickFormId] : m_pendingLeveledConforms)
    {
        if (auto* pActor = Cast<Actor>(TESForm::GetById(formId)))
        {
            auto& stage = pActor->GetExtension()->Reconciliation;
            // Don't leave the actor disabled if we disconnect before re-enabling it.
            if (stage == ActorExtension::ReconciliationStage::WaitingForDisable && !pActor->IsDeleted())
                pActor->EnableImpl();

            stage = ActorExtension::ReconciliationStage::None;
        }
    }

    m_pendingLeveledConforms.clear();
    m_conformEquipment.clear();
}

void CharacterService::OnAssignCharacter(const AssignCharacterResponse& acMessage) noexcept
{
    spdlog::debug("Received for cookie {:X}, server id {:X}", acMessage.Cookie, acMessage.ServerId);

    auto view = m_world.view<WaitingForAssignmentComponent>();
    const auto itor = std::find_if(std::begin(view), std::end(view), [view, cookie = acMessage.Cookie](auto entity) { return view.get<WaitingForAssignmentComponent>(entity).Cookie == cookie; });

    if (itor == std::end(view))
    {
        spdlog::warn("Never found requested cookie: {}", acMessage.Cookie);
        return;
    }

    const auto cEntity = *itor;
    const bool isCancelled = view.get<WaitingForAssignmentComponent>(cEntity).Cancelled;

    m_world.remove<WaitingForAssignmentComponent>(cEntity);
#if (!IS_MASTER)
    m_world.remove<ReplayedActionsDebugComponent>(cEntity);
#endif

    // What the server now has, so that only a later change is reported.
    s_followerReports[acMessage.ServerId].Told = acMessage.FollowerOfPlayerId == m_transport.GetLocalPlayerId();

    if (isCancelled)
    {
        if (acMessage.Owner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);

        if (m_world.valid(cEntity))
            m_world.destroy(cEntity);

        return;
    }

    if (acMessage.OwnershipEpoch == 0)
    {
        spdlog::warn("Ignored assignment for actor {:X} because the server returned an invalid ownership epoch", acMessage.ServerId);
        return;
    }

    const auto formIdComponent = m_world.try_get<FormIdComponent>(cEntity);
    if (!formIdComponent)
    {
        if (acMessage.Owner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);

        if (m_world.valid(cEntity))
            m_world.destroy(cEntity);

        spdlog::warn("Discarded assignment for actor {:X} because the local entity no longer has a form", acMessage.ServerId);
        return;
    }

    Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent->Id));
    if (!pActor)
    {
        if (acMessage.Owner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);

        spdlog::warn("Discarded assignment for actor {:X} because form {:X} is unavailable", acMessage.ServerId, formIdComponent->Id);
        m_world.destroy(cEntity);
        return;
    }

    // TODO: how could this possibly trigger?
    // it's kinda interfering with my WaitingFor3D code
    if (acMessage.PlayerId != 0)
        m_world.emplace_or_replace<PlayerComponent>(cEntity, acMessage.PlayerId);

    ActorData actorData{};
    actorData.InitialActorValues = acMessage.AllActorValues;
    actorData.InitialInventory = acMessage.CurrentInventory;
    actorData.IsDead = acMessage.IsDead;
    actorData.IsWeaponDrawn = acMessage.IsWeaponDrawn;
    actorData.RevivedSinceDeath = acMessage.RevivedSinceDeath;

    if (acMessage.Owner)
    {
        spdlog::debug("Received local actor, form id: {:X}", pActor->formID);

        // The server's data is only an echo of this game's own request, and may already be stale.
        // Applying it could Respawn an actor killed meanwhile; local changes reach the server through LocalComponent instead.
        if (pActor->IsDead() != acMessage.IsDead)
            spdlog::info("Local actor {:X} died or revived while its assignment was in flight (server: {}, local: {}), keeping local state", pActor->formID,
                         acMessage.IsDead, pActor->IsDead());
        m_weaponDrawUpdates.erase(pActor->formID);

        // This player's follower coming back: her gear here is the truth, and the server's copy is corrected instead.
        const bool cMyFollower = pActor->IsPlayerFollower();
        if (cMyFollower)
            ServerInventory::SendDifference(m_transport, pActor, acMessage.ServerId, acMessage.OwnershipEpoch, acMessage.CurrentInventory);

        auto& localAnimationComponent = m_world.emplace_or_replace<LocalAnimationComponent>(cEntity);

        if (auto* pEarlyAnimComponent = m_world.try_get<EarlyAnimationBufferComponent>(cEntity))
        {
            for (const auto& action : pEarlyAnimComponent->Actions)
            {
                localAnimationComponent.Append(action);
            }
        }
        m_world.remove<EarlyAnimationBufferComponent>(cEntity);

        auto& localComponent = m_world.emplace_or_replace<LocalComponent>(cEntity, acMessage.ServerId, acMessage.OwnershipEpoch);
        if (const auto* pFormId = m_world.try_get<FormIdComponent>(cEntity))
            spdlog::info("Entity: local actor {:X} has server id {:X}", pFormId->Id, acMessage.ServerId);
        localComponent.IsDead = acMessage.IsDead;
        localComponent.IsWeaponDrawn = acMessage.IsWeaponDrawn;
        pActor->GetExtension()->SetRemote(false);
    }
    else
    {
        spdlog::info("Received remote actor, form id: {:X}, isweapondrawn: {}", pActor->formID, acMessage.IsWeaponDrawn);

        // The owner has another kind of creature here (the response carries the owner's base): a copy stands in for it.
        // The copy is set up through the deferred path a temporary actor takes; the local reference becomes a ghost.
        // Not for a body here that is alive at its owner (IsDeadAgainstOwner): it stays a body, see ReconcileActorData.
        // Another player's follower also gets a copy, whatever this game's own reference is like.
        const BaseMatch match = CompareBase(m_world, pActor, acMessage.BaseId, false);
        const bool cOtherFollower = acMessage.FollowerOfPlayerId && acMessage.FollowerOfPlayerId != m_transport.GetLocalPlayerId() && !pActor->IsTemporary();

        // She stands far from here, so no copy goes up; the server sends one if she comes into range.
        // This game's own reference stays this game's: hidden if she is this player's follower too, otherwise an ordinary NPC here that the server does not hear about.
        if (cOtherFollower && !IsPlaceLoadedHere(m_world, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position))
        {
            // Saves must not keep her hidden, so without the guard she is left as she is too.
            const bool cHide = pActor->IsPlayerFollower() && Actor::IsSaveGuarded();
            if (cHide)
            {
                CopyRegistry::SetStandIn(pActor->formID, 0);
                s_hiddenFollowers[acMessage.ServerId] = pActor->formID;
                // Only a loaded one: this can be a reference just released, with no 3D yet. RunGhostChecks hides it once it has its 3D.
                if (pActor->GetNiNode() && !pActor->IsDeleted() && !pActor->IsStillLoading())
                    HideGhost(pActor);
            }
            m_world.remove<EarlyAnimationBufferComponent>(cEntity);
            spdlog::info("Follower: {:X} (server id {:X}) is player {:X}'s, far from here; this game's own reference is {}", pActor->formID, acMessage.ServerId, acMessage.FollowerOfPlayerId,
                         cHide ? "hidden, as this player's follower too" : "left as it is");
            return;
        }

        Actor* pCopy = nullptr;
        if (cOtherFollower)
        {
            // As a copy made from a spawn is.
            CharacterSpawnRequest baseOnly{};
            baseOnly.ServerId = acMessage.ServerId;
            baseOnly.BaseId = acMessage.BaseId;
            baseOnly.LeveledNpcPickId = acMessage.LeveledNpcPickId;
            pCopy = FollowerCopy(pActor, BaseForCopy(m_world, baseOnly), acMessage.ServerId, acMessage.FollowerOfPlayerId);
        }
        else if (match.Foreign && match.pOwnerBase && !IsDeadAgainstOwner(pActor, acMessage.IsDead, acMessage.RevivedSinceDeath))
            pCopy = StandInForForeignCreature(pActor, match.pOwnerBase);
        if (pCopy)
        {
            CharacterSpawnRequest spawn{};
            spawn.ServerId = acMessage.ServerId;
            // As a spawn for a reference has it: if this copy goes before it has its 3D, the next one stands in for the same reference.
            m_world.GetModSystem().GetServerModId(pActor->formID, spawn.FormId);
            spawn.BaseId = acMessage.BaseId;
            spawn.LeveledNpcPickId = acMessage.LeveledNpcPickId;
            spawn.Position = acMessage.Position;
            spawn.CellId = acMessage.CellId;
            spawn.InitialActorValues = acMessage.AllActorValues;
            spawn.InventoryContent = acMessage.CurrentInventory;
            spawn.FactionsContent = acMessage.FactionsContent;
            spawn.ActionsToReplay = acMessage.ActionsToReplay;
            spawn.PlayerId = acMessage.PlayerId;
            spawn.IsDead = acMessage.IsDead;
            spawn.RevivedSinceDeath = acMessage.RevivedSinceDeath;
            spawn.IsWeaponDrawn = acMessage.IsWeaponDrawn;
            spawn.FollowerOfPlayerId = acMessage.FollowerOfPlayerId;

            const entt::entity copyEntity = m_world.create();
            auto& copyRemote = m_world.emplace<RemoteComponent>(copyEntity, acMessage.ServerId, pCopy->formID, acMessage.OwnershipEpoch);
            DeadAtOwner::Set(copyRemote, pCopy, acMessage.IsDead);
            if (pCopy->baseForm)
                copyRemote.CachedBaseId = pCopy->baseForm->formID;
            ClaimCopyId(copyEntity, pCopy->formID);
            pCopy->MoveTo(PlayerCharacter::Get()->parentCell, acMessage.Position);
            pCopy->SetActorValues(ValuesForCopy(acMessage.AllActorValues, acMessage.IsDead, pCopy));
            auto& copyInterpolation = InterpolationSystem::Setup(m_world, copyEntity);
            copyInterpolation.Position = acMessage.Position;
            AnimationSystem::Setup(m_world, copyEntity);
            m_world.emplace<WaitingFor3D>(copyEntity, spawn);
            return;
        }

        // TEMPORARY: a seated NPC's state before it is moved to its owner's place.
        Takeover::LogBecomingCopy(pActor, "its assignment went to another game");
        auto& remoteComponent = m_world.emplace_or_replace<RemoteComponent>(cEntity, acMessage.ServerId, formIdComponent->Id, acMessage.OwnershipEpoch);
        DeadAtOwner::Set(remoteComponent, pActor, acMessage.IsDead);
        // This player's own follower is asked for below.
        remoteComponent.ClaimWhenNear = m_world.GetPartyService().IsLeader() && !pActor->IsPlayerFollower();

        pActor->GetExtension()->SetRemote(true);

        m_world.remove<EarlyAnimationBufferComponent>(cEntity);
        // Where its owner has it, until its movement arrives: the leader's claim is judged by it (IsNearLocalPlayer).
        InterpolationSystem::Setup(m_world, cEntity).Position = acMessage.Position;
        SetUpReplay(m_world, cEntity, pActor, s_switchedOn.contains(pActor->formID));
        AnimationSystem::AddActionsForReplay(m_world.get<RemoteAnimationComponent>(cEntity), acMessage.ActionsToReplay);
        // This path adopted a levelled reference without ever seeing the owner's base; the response carries it now.
        MarkForeignGraph(m_world, cEntity, pActor, acMessage.BaseId);

#if (!IS_MASTER)
        m_world.emplace_or_replace<ReplayedActionsDebugComponent>(cEntity, acMessage.ActionsToReplay);
#endif

        // This player's own follower, owned by another player (the server hands her over during a loading screen).
        // Her gear here is the truth: nothing from the server or the other game is applied, and she is not moved away.
        // Moving her would make the two games pull her back and forth; the other game's outfit for her is not ours.
        const bool cMyFollower = pActor->IsPlayerFollower();

        ReconcileActorData(cEntity, pActor, acMessage.OwnershipEpoch, actorData, !cMyFollower, false);
        if (pActor->GetExtension()->IsRemotePlayer())
            InventoryService::ApplyHandEquipment(pActor, acMessage.CurrentInventory, true);

        if (cMyFollower)
        {
            // She is asked for only when near this player; a far game cannot run her and would hand her straight back.
            // One farther away is asked for by RunFollowerReclaims once she is near.
            const auto* pPlayer = PlayerCharacter::Get();
            const bool cHere = pActor->GetNiNode() && pPlayer && glm::distance(glm::vec3(pActor->position), glm::vec3(pPlayer->position)) < 2048.f;
            static TiltedPhoques::Map<uint32_t, std::chrono::steady_clock::time_point> s_nextFollowerClaim;
            const auto now = std::chrono::steady_clock::now();
            auto& next = s_nextFollowerClaim[pActor->formID];
            if (cHere && now >= next)
            {
                next = now + std::chrono::seconds(1);
                spdlog::info("Follower {:X} (server id {:X}) came back as another player's; kept as she is here and asked for", pActor->formID, acMessage.ServerId);
                RequestOwnership(pActor->formID, acMessage.ServerId, cEntity);
            }
            else if (!cHere)
                spdlog::info("Follower {:X} (server id {:X}) came back as another player's, not near this player; asked for once she is", pActor->formID,
                             acMessage.ServerId);
        }
        // As for a teleport (OnNotifyActorTeleport): not out to an exterior beyond the loaded area here.
        // The game would read that cell from disk in this frame.
        else if (!IsPlaceLoadedHere(m_world, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position) && (!IsActorLoadedHere(pActor) || acMessage.WorldSpaceId))
        {
            // A reference its owner took out of this interior goes with it, or it would stay here frozen.
            // The world space's persistent cell takes it with no cell read.
            auto* pWorldSpace = Cast<TESWorldSpace>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.WorldSpaceId)));
            s_teleportsRefused.erase(pActor->formID);
            TESObjectCELL* pOutdoors = pWorldSpace && IsActorLoadedHere(pActor) && !pActor->IsTemporary() && !pActor->GetWorldSpace() ? pWorldSpace->GetPersistentCell() : nullptr;
            if (pOutdoors && pOutdoors->worldspace == pWorldSpace)
            {
                DiscoveryService::NoteMovedHere(pActor->formID);
                pActor->MoveTo(pOutdoors, acMessage.Position);
                spdlog::info("Assignment: {:X} left this place with its owner (world space {:X}, position ({:.0f}))", pActor->formID,
                             acMessage.WorldSpaceId.BaseId, acMessage.Position);
            }
            else
                spdlog::info("Assignment: {:X} not moved to its owner's place, beyond the loaded area here (world space {:X}, cell {:X}, position ({:.0f}))",
                             pActor->formID, acMessage.WorldSpaceId.BaseId, acMessage.CellId.BaseId, acMessage.Position);
        }
        else
            MoveActor(pActor, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position);

        // The owner's leveled pick rides the assignment response for actors we discovered ourselves
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId, &acMessage.CurrentInventory);
    }
}

// Logs what the owner's appearance turned into here, from both places that make a player copy.
// TESNPC::Create starts from this player's own race and loads the owner's over it.
// A load that did not take leaves a copy of this player's race with no name and no face (e.g. differing mod lists).
static void LogPlayerCopyAppearance(const CharacterSpawnRequest& acMessage, const TESNPC* apNpc) noexcept
{
    if (!acMessage.IsPlayer || !apNpc)
        return;
    const auto* pRace = reinterpret_cast<const TESForm*>(apNpc->raceForm.race); // TESRace derives from TESForm first
    const TESNPC* pOwnBase = Cast<TESNPC>(PlayerCharacter::Get()->baseForm);
    const bool cOwnRace = pOwnBase && reinterpret_cast<const TESForm*>(pOwnBase->raceForm.race) == pRace;
    spdlog::info("Player copy appearance: {} bytes, change flags {:X}, {} face tints; race {:X}{}, name '{}'", acMessage.AppearanceBuffer.size(), acMessage.ChangeFlags,
                 acMessage.FaceTints.Entries.size(), pRace ? pRace->formID : 0, cOwnRace ? " (this player's own race: the owner's may not have loaded)" : "",
                 apNpc->fullName.value.AsAscii());
}

/**
 * Make or update this game's copy of a character another game runs, from the server's spawn message.
 * A character already known here is corrected where it went stale.
 * Otherwise its copy is picked or made now (the reference itself, a stand-in or a new actor) and finished once it has its 3D.
 *
 * @param acMessage The spawn message.
 */
void CharacterService::OnCharacterSpawn(const CharacterSpawnRequest& acMessage) const noexcept
{
    if (acMessage.OwnershipEpoch == 0)
    {
        spdlog::warn("Ignored spawn for actor {:X} because the ownership epoch is invalid", acMessage.ServerId);
        return;
    }

    QuestTwins::Note(acMessage);

    auto remoteView = m_world.view<RemoteComponent>();
    const auto cExistingEntity = Utils::FindById<RemoteComponent>(remoteView, acMessage.ServerId);

    if (cExistingEntity)
    {
        const entt::entity cExisting = *cExistingEntity;
        const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(cExisting);
        const bool hasActor = m_world.all_of<WaitingFor3D>(cExisting) || (pFormIdComponent && TESForm::GetById(pFormIdComponent->Id));

        if (hasActor)
        {
            // The actor is here, so it is not respawned, but its ownership epoch is refreshed from the re-sent spawn.
            // The server refuses a claim whose epoch does not match its own, so a stale epoch blocks every later claim.
            auto& remoteComponent = remoteView.get<RemoteComponent>(cExisting);
            if (remoteComponent.OwnershipEpoch != acMessage.OwnershipEpoch)
            {
                spdlog::info("Character {:X} is already spawned; its ownership epoch moved {} -> {}", acMessage.ServerId, remoteComponent.OwnershipEpoch, acMessage.OwnershipEpoch);
                remoteComponent.OwnershipEpoch = acMessage.OwnershipEpoch;
            }
            else
                // The server re-sends every character in range at each cell crossing, so this is routine.
                spdlog::debug("Character with remote id {:X} is already spawned.", acMessage.ServerId);

            // The server's word on whether the owner's actor is dead; the copy itself is only changed below, when stale.
            DeadAtOwner::Set(remoteComponent, nullptr, acMessage.IsDead);
            // Its marks too, kept for an announcement from here (BuildActorData) and for the hit hooks.
            if (pFormIdComponent)
                if (Actor* pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)); pActor && pActor->GetExtension())
                {
                    pActor->GetExtension()->RevivedSinceDeath = acMessage.RevivedSinceDeath;
                    DeadAtOwner::SetOnActor(pActor, acMessage.IsDead);
                }

            // Position, cell and death state normally arrive through the movement and death paths, and are left alone.
            // The server withholds updates for characters outside the loaded grid, and re-sends the spawn on return.
            // So the spawn's state is applied only when no update has arrived for this character for a while.
            if (auto* pInterpolation = m_world.try_get<InterpolationComponent>(cExisting))
            {
                constexpr uint64_t cStaleAfterMs = 2000;
                const uint64_t currentTick = m_transport.GetClock().GetCurrentTick();
                const uint64_t newestTick = pInterpolation->TimePoints.empty() ? 0 : pInterpolation->TimePoints.back().Tick;
                const bool stale = newestTick == 0 || (currentTick > newestTick && currentTick - newestTick > cStaleAfterMs);

                if (stale && pFormIdComponent)
                {
                    if (Actor* pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)))
                    {
                        const glm::vec3 wanted{acMessage.Position.x, acMessage.Position.y, acMessage.Position.z};
                        if (newestTick == 0)
                            spdlog::info("Character {:X} had no update yet and the server has re-sent it; moving the copy to where the server says ({:.0f})",
                                         acMessage.ServerId, wanted);
                        else
                            spdlog::info("Character {:X} was {} ms without an update and the server has re-sent it; moving the copy to where the server says ({:.0f})",
                                         acMessage.ServerId, currentTick - newestTick, wanted);

                        // The buffered points predate the silence and would drag the copy back through where it was.
                        pInterpolation->TimePoints.clear();
                        pInterpolation->PositionError = {};
                        pInterpolation->IsExtrapolating = false;
                        pInterpolation->Position = wanted;
                        pActor->ForcePosition(NiPoint3(wanted));

                        // Actor values and weapon state are also sent in range only, so they are stale too.
                        // Under this staleness gate nothing fresher arrives to conflict with the spawn's values.
                        pActor->SetActorValues(SpawnValues(acMessage, pActor));
                        if (pActor->actorState.IsWeaponDrawn() != acMessage.IsWeaponDrawn)
                            pActor->SetWeaponDrawnEx(acMessage.IsWeaponDrawn);

                        // A death is broadcast to all, but a copy with a stale epoch drops it (ownership transfers are range-filtered).
                        // The spawn is then the only place that still carries the death.
                        if (IsDeadAgainstOwner(pActor, acMessage.IsDead, acMessage.RevivedSinceDeath))
                            SendKillingBlowToOwner(m_transport, pActor, acMessage.ServerId);
                        else if (pActor->IsDead() != acMessage.IsDead)
                        {
                            spdlog::info("Character {:X} came back {} and this copy had it the other way; correcting", acMessage.ServerId, acMessage.IsDead ? "dead" : "alive");
                            acMessage.IsDead ? pActor->Kill() : pActor->Respawn();
                        }

                        // Faction changes are range-filtered too; a copy in the wrong faction squares up to someone and never swings.
                        if (auto* pCache = m_world.try_get<CacheComponent>(cExisting))
                        {
                            if (!(pCache->FactionsContent == acMessage.FactionsContent))
                            {
                                spdlog::info("Character {:X} came back in different factions from the server's; applying them", acMessage.ServerId);
                                pCache->FactionsContent = acMessage.FactionsContent;
                                pActor->SetFactions(pCache->FactionsContent);
                            }
                        }

                        // Inventory is only compared, not applied: SetActorInventory on every return can flood refused Unequip replays.
                        if (!(pActor->GetActorInventory() == acMessage.InventoryContent))
                            spdlog::info("Character {:X} also came back with a different inventory from the server's; not applied, only noticed", acMessage.ServerId);
                    }
                }
            }

            // A copy still waiting for its 3D is made from its spawn request, so the server's newer state goes there.
            // Otherwise what the owner looted, dropped or wore since the first spawn is undone when the 3D comes.
            if (auto* pWaiting = m_world.try_get<WaitingFor3D>(cExisting))
            {
                pWaiting->SpawnRequest.InventoryContent = acMessage.InventoryContent;
                pWaiting->SpawnRequest.FactionsContent = acMessage.FactionsContent;
                pWaiting->SpawnRequest.InitialActorValues = acMessage.InitialActorValues;
                pWaiting->SpawnRequest.IsDead = acMessage.IsDead;
                pWaiting->SpawnRequest.RevivedSinceDeath = acMessage.RevivedSinceDeath;
                pWaiting->SpawnRequest.IsWeaponDrawn = acMessage.IsWeaponDrawn;
                pWaiting->SpawnRequest.OwnershipEpoch = acMessage.OwnershipEpoch;
                pWaiting->SpawnRequest.FollowerOfPlayerId = acMessage.FollowerOfPlayerId;
                // The cell decides where a waiting copy of another player goes (IsWaitingCharacterHere).
                pWaiting->SpawnRequest.CellId = acMessage.CellId;
            }

            return;
        }

        // The server still counts this character as spawned here, but the local copy is gone, so it is spawned again.
        spdlog::info("Character with remote id {:X} has no actor anymore, spawning it again", acMessage.ServerId);
        DeleteRemoteEntityComponents(cExisting);
        if (m_world.orphan(cExisting))
            m_world.destroy(cExisting);
    }

    Actor* pActor = nullptr;

    std::optional<entt::entity> entity;

    // This game's own reference of it is dead, and the owner's alive (IsDeadAgainstOwner): it stays a body here.
    bool deadHere = false;

    // One of this game's own actors, coming back from the player it was given to. See s_handedAway.
    if (acMessage.FormId == GameId{})
    {
        if (const auto handed = s_handedAway.find(acMessage.ServerId); handed != s_handedAway.end())
        {
            const uint32_t cOwnId = handed->second.FormId;
            s_handedAway.erase(handed);

            Actor* pOwn = Cast<Actor>(TESForm::GetById(cOwnId));

            const auto view = m_world.view<FormIdComponent>();
            const auto cOwnEntity = Utils::FindByFormId(view, cOwnId);

            if (pOwn && !pOwn->IsDeleted() && IsActorOfSentNpc(m_world, *pOwn, acMessage))
            {
                pActor = pOwn;
                entity = cOwnEntity ? *cOwnEntity : m_world.create();
                spdlog::info("HandedAway: server character {:X} is this game's own actor {:X} come back; it is that actor again and no copy is made", acMessage.ServerId, cOwnId);
            }
            else
            {
                spdlog::info("HandedAway: server character {:X} came back, but the actor it was here ({:X}) is {}; a copy is made", acMessage.ServerId, cOwnId,
                             !pOwn ? "not loaded" : pOwn->IsDeleted() ? "deleted" : "another creature now");
                // The actor now carrying that id was held back from the server because of the record, so it is processed now.
                if (pOwn && cOwnEntity)
                    ProcessNewEntity(*cOwnEntity);
            }
        }
    }

    if (pActor)
    {
        // Taken back above.
    }
    // Custom forms
    else if (acMessage.FormId == GameId{})
    {
        TESNPC* pNpc = nullptr;

        entity = m_world.create();

        if (acMessage.BaseId != GameId{})
        {
            pNpc = BaseForCopy(m_world, acMessage);

            if (!pNpc)
            {
                spdlog::error("Failed to retrieve NPC, it will not be spawned, possibly missing mod, base: {:X}:{:X}, form: {:X}:{:X}", acMessage.BaseId.BaseId, acMessage.BaseId.ModId, acMessage.FormId.BaseId, acMessage.FormId.ModId);
                return;
            }

            pNpc->Deserialize(acMessage.AppearanceBuffer, acMessage.ChangeFlags);
        }
        else
        {
            // Players and npcs with temporary ref ids and base ids (usually random events)
            pNpc = TESNPC::Create(acMessage.AppearanceBuffer, acMessage.ChangeFlags);
            FaceGenSystem::Setup(m_world, *entity, acMessage.FaceTints);
            LogPlayerCopyAppearance(acMessage, pNpc);
        }

        pActor = RememberOwnCopy(Actor::Create(pNpc));
        KeepLeveledSource(m_world, pActor, acMessage);
    }
    else
    {
        const uint32_t cActorId = World::Get().GetModSystem().GetGameId(acMessage.FormId);

        auto waitingView = m_world.view<FormIdComponent, WaitingForAssignmentComponent>();
        const auto cWaitingEntity = Utils::FindByFormId(waitingView, cActorId);

        if (cWaitingEntity)
        {
            spdlog::info("Character with form id {:X} already has a spawn request in progress.", cActorId);
            return;
        }

        auto* const pForm = TESForm::GetById(cActorId);
        pActor = Cast<Actor>(pForm);

        // Moving a reference that is still loading crashes; discovery asks for its assignment once it has loaded.
        if (pActor && pActor->IsStillLoading())
        {
            spdlog::info("Skipped spawn for actor {:X} because it is still loading, server id: {:X}", cActorId, acMessage.ServerId);
            return;
        }

        if (!pActor)
        {
            // The reference is not loaded here, yet its owner drives it and it can walk up and attack unseen.
            // A copy of the owner's base stands in, registered as a ghost so the local reference is disabled if it loads.
            TESNPC* pOwnerBase = acMessage.BaseId != GameId{} ? Cast<TESNPC>(TESForm::GetById(World::Get().GetModSystem().GetGameId(acMessage.BaseId))) : nullptr;
            Actor* pCopy = pOwnerBase ? RememberOwnCopy(Actor::Create(pOwnerBase)) : nullptr;
            if (!pCopy)
            {
                spdlog::error("Failed to retrieve Actor {:X}, it will not be spawned, possibly missing mod", cActorId);
                spdlog::error("\tForm : {:X}", pForm ? pForm->formID : 0);
                return;
            }
            CopyRegistry::SetStandIn(cActorId, pCopy->formID);
            if (acMessage.FollowerOfPlayerId && acMessage.FollowerOfPlayerId != m_transport.GetLocalPlayerId())
                pCopy->GetExtension()->SetFollowerCopy(true);
            spdlog::info("Stand-in: reference {:X} is not loaded here; copy {:X} of the owner's {} ({:X}) stands in for it", cActorId, pCopy->formID, pOwnerBase->fullName.value.AsAscii(),
                         pOwnerBase->formID);
            pActor = pCopy;
            entity = m_world.create();
        }

        // Another player's follower is shown on a copy, whatever this game's own reference is like.
        if (pActor && !entity && acMessage.FollowerOfPlayerId && acMessage.FollowerOfPlayerId != m_transport.GetLocalPlayerId() && !pActor->IsTemporary())
        {
            if (Actor* pCopy = FollowerCopy(pActor, BaseForCopy(m_world, acMessage), acMessage.ServerId, acMessage.FollowerOfPlayerId))
            {
                pActor = pCopy;
                entity = m_world.create();
            }
        }

        // A body here that is alive in its owner's game stays this game's body, not a living stand-in.
        deadHere = IsDeadAgainstOwner(pActor, acMessage.IsDead, acMessage.RevivedSinceDeath);

        // Another kind of creature than the owner's: a copy of the owner's stands in, the local one becomes a ghost.
        // The local reference keeps its own entity (a bare FormIdComponent that ProcessNewEntity skips).
        if (const BaseMatch match = CompareBase(m_world, pActor, acMessage.BaseId, false); match.Foreign && match.pOwnerBase && !deadHere)
        {
            if (Actor* pCopy = StandInForForeignCreature(pActor, match.pOwnerBase))
            {
                pActor = pCopy;
                entity = m_world.create();
            }
        }

        if (!entity)
        {
            // The reference itself takes the character now, so an old stand-in's record must not keep disabling it.
            CopyRegistry::ForgetGhost(cActorId);
            StopHiding(pActor);

            const auto view = m_world.view<FormIdComponent>();
            const auto cActorEntity = Utils::FindByFormId(view, cActorId);

            if (cActorEntity)
                entity = *cActorEntity;
            else
                entity = m_world.create();
        }
    }

    if (!pActor)
    {
        spdlog::error("Actor object {:X} could not be created.", acMessage.ServerId);
        return;
    }

    // Its character came, so the wait for the leader's game is over.
    const bool cJustSwitchedOn = s_switchedOn.erase(pActor->formID) > 0;

    // The base name lets two players' logs be compared: a leveled creature can resolve to a different animal on each side.
    const auto* pSpawnedBase = Cast<TESNPC>(pActor->baseForm);
    spdlog::info("CharacterSpawnRequest, server id: {:X}, form id: {:X}, local base {:X} ({})", acMessage.ServerId, pActor->formID, pActor->baseForm ? pActor->baseForm->formID : 0,
                 pSpawnedBase ? pSpawnedBase->fullName.value.AsAscii() : "?");

    // Pending reconciliation re-enables the actor after applying the owner's pick.
    if (pActor->IsDisabled() && pActor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::WaitingForDisable)
    {
        spdlog::warn("Disabled actor is being re-enabled: {:X}", pActor->formID);
        pActor->EnableImpl();
    }

    SetUpCopyFromSpawn(m_world, *entity, pActor, acMessage, acMessage.Position);

    if (deadHere)
        SendKillingBlowToOwner(m_transport, pActor, acMessage.ServerId);
    else
        MatchOwnersLife(pActor, acMessage.IsDead);

    spdlog::info("Spawn Request Is summon {}", acMessage.IsPlayerSummon);

    // Taken from every spawn, as a reference of the game's own can be a summon's copy once and not the next time.
    // A body a spell is raising stays that spell's (Actor::IsBeingRaised), whatever its owner calls it.
    // The old mark is cleared first, as IsBeingRaised reads it.
    ActorExtension* pSpawnedExtension = pActor->GetExtension();
    pSpawnedExtension->CommandedAsSummonCopy = false;
    const bool cRaisedHere = pActor->IsBeingRaised();
    pSpawnedExtension->CommandedAsSummonCopy = acMessage.IsPlayerSummon && !cRaisedHere;
    if (acMessage.IsPlayerSummon)
    {
        // Prevents remote summons agroing other players.
        pActor->SetCommandingActor(PlayerCharacter::Get()->GetHandle());
    }

    // Static references arrive with their own locally rolled leveled pick; conform to the owner's.
    // Not a body that stays dead here: the rebuild re-rolls the reference, which brings it back.
    if (acMessage.FormId != GameId{} && !deadHere)
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId, &acMessage.InventoryContent);

    auto& newRemote = m_world.emplace_or_replace<RemoteComponent>(*entity, acMessage.ServerId, pActor->formID, acMessage.OwnershipEpoch);
    DeadAtOwner::Set(newRemote, pActor, acMessage.IsDead);
    // Kept now too: a reference handed back to this game before its 3D comes keeps the mark.
    if (ActorExtension* pExtension = pActor->GetExtension())
        pExtension->RevivedSinceDeath = acMessage.RevivedSinceDeath;
    if (CopyRegistry::IsOwnCopy(pActor->formID) && pActor->baseForm)
        newRemote.CachedBaseId = pActor->baseForm->formID;
    ClaimCopyId(*entity, pActor->formID);

    auto& interpolationComponent = InterpolationSystem::Setup(m_world, *entity);
    interpolationComponent.Position = acMessage.Position;

    SetUpReplay(m_world, *entity, pActor, cJustSwitchedOn);
    MarkForeignGraph(m_world, *entity, pActor, acMessage.BaseId);

    m_world.emplace_or_replace<WaitingFor3D>(*entity, acMessage);

    auto& remoteAnimationComponent = m_world.get<RemoteAnimationComponent>(*entity);

    AnimationSystem::AddActionsForReplay(remoteAnimationComponent, acMessage.ActionsToReplay);

#if (!IS_MASTER)
    m_world.emplace_or_replace<ReplayedActionsDebugComponent>(*entity, acMessage.ActionsToReplay);
#endif
}

void CharacterService::OnReferencesMoveRequest(const ServerReferencesMoveRequest& acMessage) const noexcept
{
    auto view = m_world.view<RemoteComponent, InterpolationComponent, RemoteAnimationComponent>();

    for (const auto& [serverId, update] : acMessage.Updates)
    {
        const auto cActorEntity = Utils::FindById<RemoteComponent>(view, serverId);

        if (!cActorEntity)
        {
#ifdef SKYRIMVR
            // For an NPC this game runs, only the bones of another player who holds it come here (the server's RelayHeldBones).
            const auto ownView = m_world.view<LocalComponent, FormIdComponent>();
            if (const auto cOwnEntity = Utils::FindById<LocalComponent>(ownView, serverId))
                HeldElsewhere::NoteBones(Cast<Actor>(TESForm::GetById(ownView.get<FormIdComponent>(*cOwnEntity).Id)), serverId, acMessage.Tick, update.UpdatedVRPose);
#endif
            continue;
        }

        auto& interpolationComponent = view.get<InterpolationComponent>(*cActorEntity);
        const auto& movement = update.UpdatedMovement;

        InterpolationComponent::TimePoint point;
        point.Tick = acMessage.Tick;
        point.Position = movement.Position;
        point.Rotation = {movement.Rotation.x, 0.f, movement.Rotation.y};
        point.Variables = movement.Variables;
        point.Direction = movement.Direction;
        point.VRPoseData = update.UpdatedVRPose;
#ifdef SKYRIMVR
        VRBodySync::NoteReceivedPose(view.get<RemoteComponent>(*cActorEntity).CachedRefId, acMessage.Tick, update.UpdatedVRPose);
#endif

        InterpolationSystem::AddPoint(interpolationComponent, point, m_transport.GetMessageReceiveTime());
    }
}

void CharacterService::OnNotifyActionEvents(const NotifyActionEvents& acMessage) const noexcept
{
    auto view = m_world.view<RemoteComponent, RemoteAnimationComponent>();

    for (const auto& [serverId, actions] : acMessage.Actions)
    {
        const auto cActorEntity = Utils::FindById<RemoteComponent>(view, serverId);

        if (!cActorEntity)
            continue;

        auto& animationComponent = view.get<RemoteAnimationComponent>(*cActorEntity);

        // Each action plays once the actor's playback reaches its tick, in step with its movement.
        for (const auto& action : actions)
        {
            animationComponent.TimePoints.push_back(action);
        }

        // Bounds the replay queue: an actor plays one action a frame, so an unbounded queue falls minutes behind.
        if (const auto* pFormId = m_world.try_get<FormIdComponent>(*cActorEntity))
            AnimationSystem::TrimBacklog(animationComponent, pFormId->Id);
        else
            AnimationSystem::TrimBacklog(animationComponent, 0);
    }
}

/**
 * Keep an action this game's actor performed, to send with its next movement, or before the actor has its animation component, in its early buffer.
 *
 * @param acActionEvent The action, with its moment on the server's clock.
 */
void CharacterService::OnActionEvent(const ActionEvent& acActionEvent) const noexcept
{
    auto view = m_world.view<LocalAnimationComponent, FormIdComponent>();
    const auto cActorEntity = Utils::FindByFormId(view, acActionEvent.ActorId);

    if (cActorEntity)
    {
        // The sync audit follows a fight's actions: each copy in the other games must play them too.
        // Only an actor this game runs and sends: one still buffered before its owner is known may go to another game.
        FightAudit::NoteOwnAction(acActionEvent);
        auto& localComponent = view.get<LocalAnimationComponent>(*cActorEntity);

        localComponent.Append(acActionEvent);
    }
    else if (m_transport.IsOnline())
    {
        // A `LocalAnimationComponent` is not attached yet, but the actor already exists and is running animations

        auto view = m_world.view<FormIdComponent, EarlyAnimationBufferComponent>();
        const auto cEarlyBufferEntity = Utils::FindByFormId(view, acActionEvent.ActorId);

        if (cEarlyBufferEntity)
        {
            auto& earlyActions = view.get<EarlyAnimationBufferComponent>(*cEarlyBufferEntity).Actions;
            // The one OnActorAdded took from the actor can still have been on its way here.
            if (earlyActions.empty() || earlyActions.back() != acActionEvent)
                earlyActions.push_back(acActionEvent);
        }
    }
}

void CharacterService::OnFactionsChanges(const NotifyFactionsChanges& acEvent) const noexcept
{
    // Every remote actor, not only those with a CacheComponent: copies made from a server spawn never get one (live-factions).
    auto view = m_world.view<RemoteComponent, FormIdComponent>();

    for (const auto& [id, factions] : acEvent.Changes)
    {
        const auto cActorEntity = Utils::FindById<RemoteComponent>(view, id);

        if (!cActorEntity)
            continue;

        auto* const pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(*cActorEntity).Id));
        if (!pActor)
            continue;

        if (auto* pCache = m_world.try_get<CacheComponent>(*cActorEntity))
            pCache->FactionsContent = factions;

        pActor->SetFactions(factions);
        spdlog::info("Factions of remote actor {:X} ({:X}) updated: {} faction(s) from its owner", pActor->formID, id, factions.NpcFactions.size() + factions.ExtraFactions.size());
    }
}

void CharacterService::OnOwnershipTransfer(const NotifyOwnershipTransfer& acMessage) noexcept
{
    if (acMessage.OwnershipEpoch == 0)
    {
        spdlog::warn("Ignored ownership update for actor {:X} because the epoch is invalid", acMessage.ServerId);
        return;
    }

    auto entity = Utils::FindEntityByServerId(acMessage.ServerId);
    if (entity && !m_world.any_of<LocalComponent, RemoteComponent>(*entity))
        entity.reset();

    uint32_t currentEpoch = 0;
    if (entity)
    {
        if (const auto* pLocalComponent = m_world.try_get<LocalComponent>(*entity))
            currentEpoch = pLocalComponent->OwnershipEpoch;
        else if (const auto* pRemoteComponent = m_world.try_get<RemoteComponent>(*entity))
            currentEpoch = pRemoteComponent->OwnershipEpoch;
    }

    if (currentEpoch != 0 && acMessage.OwnershipEpoch <= currentEpoch)
    {
        spdlog::debug("Ignored stale ownership update for actor {:X} at epoch {}; current epoch is {}", acMessage.ServerId, acMessage.OwnershipEpoch, currentEpoch);
        return;
    }

    const bool isLocalOwner = acMessage.OwnerPlayerId == m_transport.GetLocalPlayerId();
    if (!entity)
    {
        // A transfer lacks the form data to recreate an unknown actor.
        // Declining lets the server try another loaded client.
        if (isLocalOwner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
        else
            spdlog::debug("Ignored ownership update for unknown actor {:X} at epoch {}", acMessage.ServerId, acMessage.OwnershipEpoch);
        return;
    }

    const entt::entity cEntity = *entity;
    const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(cEntity);
    Actor* pActor = pFormIdComponent ? Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)) : nullptr;

    // Preserve the accepted epoch's pick for actors that still need to be created.
    if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(cEntity))
        pWaitingFor3D->SpawnRequest.LeveledNpcPickId = acMessage.LeveledNpcPickId;

    // A reference that rolled as another creature here is ghosted behind a copy of the owner's creature.
    // The character is run here on that copy, which every game sees as the same creature.
    // Bound to the ghost itself, it is declined and the server keeps looking: running the ghost would flip the creature for everyone.
    // A living follower's copy is declined too: another player's follower is run by her own player's game.
    uint32_t standInFor = 0;
    if (isLocalOwner && pFormIdComponent)
    {
        const uint32_t cBoundId = pFormIdComponent->Id;
        const auto ghost = CopyRegistry::StandInEntryOf(cBoundId);
        Actor* pBoundActor = Cast<Actor>(TESForm::GetById(cBoundId));
        ActorExtension* pBoundExtension = pBoundActor ? pBoundActor->GetExtension() : nullptr;
        const bool cOnCopy = ghost && ghost->second == cBoundId;
        const bool cLivingFollower = pBoundExtension && pBoundExtension->IsFollowerCopy() && !pBoundActor->IsDead();
        if (ghost && (!cOnCopy || cLivingFollower))
        {
            const auto* pCopy = Cast<Actor>(TESForm::GetById(ghost->second));
            const Actor* pLocal = Cast<Actor>(TESForm::GetById(ghost->first));
            const auto* pLocalBase = pLocal ? Cast<TESNPC>(pLocal->baseForm) : nullptr;
            const auto* pCopyBase = pCopy ? Cast<TESNPC>(pCopy->baseForm) : nullptr;
            spdlog::info("Hand-off of {:X} (server id {:X}) declined: {} reference {:X} here ({} here, the owner's kind is {})", pFormIdComponent->Id, acMessage.ServerId,
                         cOnCopy ? "it is another player's follower, shown on a copy standing in for" : "it is bound to the hidden", ghost->first,
                         pLocalBase ? pLocalBase->fullName.value.AsAscii() : "not loaded", pCopyBase ? pCopyBase->fullName.value.AsAscii() : "?");
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
            return;
        }
        if (cOnCopy)
            standInFor = ghost->first;
    }

    if (isLocalOwner)
    {
        if (!pFormIdComponent || !pActor || !pActor->GetNiNode())
        {
            uint32_t cachedRefId = pFormIdComponent ? pFormIdComponent->Id : 0;
            if (const auto* pRemoteComponent = m_world.try_get<RemoteComponent>(cEntity))
                cachedRefId = pRemoteComponent->CachedRefId;

            if (pActor)
                pActor->GetExtension()->SetRemote(true);

            m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);
            if (m_world.all_of<RemoteComponent>(cEntity))
                m_world.get<RemoteComponent>(cEntity).OwnershipEpoch = acMessage.OwnershipEpoch;
            else if (cachedRefId != 0)
                m_world.emplace<RemoteComponent>(cEntity, acMessage.ServerId, cachedRefId, acMessage.OwnershipEpoch);
            if (auto* pRemoteComponent = m_world.try_get<RemoteComponent>(cEntity))
                DeadAtOwner::Set(*pRemoteComponent, pActor, acMessage.CurrentActorData.IsDead);

            spdlog::warn("Declined ownership of actor {:X} at epoch {} because the actor is not ready", acMessage.ServerId, acMessage.OwnershipEpoch);
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
            return;
        }

        Takeover::NoteGainedMoving(pActor, m_world.try_get<InterpolationComponent>(cEntity));
        Takeover::LogGain(pActor, m_world.try_get<InterpolationComponent>(cEntity));
        Takeover::NoteGainedInFurniture(pActor, m_world.try_get<InterpolationComponent>(cEntity));

        // Reconcile while hooks still treat the actor as remote/non-authoritative.
        pActor->GetExtension()->SetRemote(true);
        m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);
        m_world.emplace_or_replace<RemoteComponent>(cEntity, acMessage.ServerId, pFormIdComponent->Id, acMessage.OwnershipEpoch);

        // This player's own follower coming back: her gear here is the truth (see OnAssignCharacter).
        const bool cMyFollower = pActor->IsPlayerFollower();
        ReconcileActorData(cEntity, pActor, acMessage.OwnershipEpoch, acMessage.CurrentActorData, !cMyFollower, true);
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId);

        DeleteRemoteEntityComponents(cEntity);
        CacheSystem::Setup(m_world, cEntity, pActor);
        m_world.emplace_or_replace<LocalAnimationComponent>(cEntity);
        auto& localComponent = m_world.emplace_or_replace<LocalComponent>(cEntity, acMessage.ServerId, acMessage.OwnershipEpoch);
        localComponent.IsDead = acMessage.CurrentActorData.IsDead;
        localComponent.IsWeaponDrawn = acMessage.CurrentActorData.IsWeaponDrawn;

        // LocalComponent is installed only after canonical reconciliation is complete.
        pActor->GetExtension()->SetRemote(false);
        InterpolationSystem::Forget(pActor->formID);
        // Its last owner's bones stop here: left in place, they would hold the body in that pose.
        VRBodySync::ClearRemotePose(pActor->formID);
        spdlog::info("Gained ownership of actor {:X} (form {:X}) at epoch {}", acMessage.ServerId, pActor ? pActor->formID : 0, acMessage.OwnershipEpoch);
        if (standInFor)
            spdlog::info("Hand-off of {:X} (server id {:X}) taken on the copy standing in for reference {:X} here", pActor->formID, acMessage.ServerId, standInFor);
        m_world.GetCombatService().CarryOnFight(pActor, acMessage.ServerId, acMessage.CombatTarget);
        if (cMyFollower)
            ServerInventory::SendDifference(m_transport, pActor, acMessage.ServerId, acMessage.OwnershipEpoch, acMessage.CurrentActorData.InitialInventory);

        // Asked for after this player's killing blow (ClaimForKillingBlow): it dies here, with this player as the killer.
        if (const auto blow = m_killingBlows.find(acMessage.ServerId); blow != m_killingBlows.end())
        {
            const bool cInTime = std::chrono::steady_clock::now() < blow->second;
            m_killingBlows.erase(blow);
            if (cInTime && !pActor->IsDead())
            {
                pActor->Kill(PlayerCharacter::Get());
                spdlog::info("KillingBlow: {:X} (server id {:X}) is killed here by this player, its killer", pActor->formID, acMessage.ServerId);
            }
            else
                spdlog::info("KillingBlow: {:X} (server id {:X}) came too late or already dead; kept as it is", pActor->formID, acMessage.ServerId);
        }

        // Asked for by ReviveActor; the death sync takes it from here.
        if (const auto revival = m_revivals.find(acMessage.ServerId); revival != m_revivals.end())
        {
            const bool cInTime = std::chrono::steady_clock::now() < revival->second;
            m_revivals.erase(revival);
            if (cInTime && pActor->IsDead())
                pActor->Respawn();
            spdlog::info("Revive: {:X} (server id {:X}) came to this game {}; now dead: {}", pActor->formID, acMessage.ServerId, cInTime ? "in time" : "too late", pActor->IsDead());
        }
        return;
    }

    // TEMPORARY: a seated NPC's state as this game gives it up.
    if (m_world.all_of<LocalComponent>(cEntity))
        Takeover::LogBecomingCopy(pActor, "given to another game");
    if (pActor)
        pActor->GetExtension()->SetRemote(true);

    // An NPC this game ran keeps the walk its AI had it in; its new owner's stop never reaches this game.
    if (pActor && pActor->GetNiNode() && m_world.all_of<LocalComponent>(cEntity))
        InterpolationSystem::WatchLostStride(pActor);

    m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);

    if (pFormIdComponent)
    {
        m_world.emplace_or_replace<RemoteComponent>(cEntity, acMessage.ServerId, pFormIdComponent->Id, acMessage.OwnershipEpoch);

        // The new owner's snapshots carry on from its own view of the actor, so the previous owner's would only drag it back.
        // Playback starts over from where the actor is now.
        const auto* pOldInterpolation = m_world.try_get<InterpolationComponent>(cEntity);
        const glm::vec3 cPosition = pActor ? glm::vec3(pActor->position) : (pOldInterpolation ? pOldInterpolation->Position : glm::vec3{});
        const bool cForeignGraph = pOldInterpolation && pOldInterpolation->ForeignGraph;
        auto& interpolation = InterpolationSystem::Setup(m_world, cEntity);
        interpolation.Position = cPosition;
        interpolation.ForeignGraph = cForeignGraph;
        if (!m_world.all_of<RemoteAnimationComponent>(cEntity))
            AnimationSystem::Setup(m_world, cEntity);
    }
    else if (auto* pRemoteComponent = m_world.try_get<RemoteComponent>(cEntity))
    {
        pRemoteComponent->OwnershipEpoch = acMessage.OwnershipEpoch;
    }
    if (auto* pRemoteComponent = m_world.try_get<RemoteComponent>(cEntity))
        DeadAtOwner::Set(*pRemoteComponent, pActor, acMessage.CurrentActorData.IsDead);

    // This player's own follower given to somebody else (the server does that during a loading screen): her gear here is kept.
    const bool cMyFollower = pActor && pActor->IsPlayerFollower();
    ReconcileActorData(cEntity, pActor, acMessage.OwnershipEpoch, acMessage.CurrentActorData, pActor && pActor->GetNiNode() && !cMyFollower, false);
    if (pActor)
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId, &acMessage.CurrentActorData.InitialInventory);

    spdlog::info("Actor {:X} is now owned by player {:X} at epoch {}", acMessage.ServerId, acMessage.OwnerPlayerId, acMessage.OwnershipEpoch);
    // She is asked for back only while loaded and near the player; this game cannot run one left behind and would hand her back.
    // One that catches up later is asked for then (OnAssignCharacter, RunFollowerReclaims).
    if (cMyFollower)
    {
        const auto* pPlayer = PlayerCharacter::Get();
        const bool cHere = pActor->GetNiNode() && pPlayer && glm::distance(glm::vec3(pActor->position), glm::vec3(pPlayer->position)) < 2048.f;
        spdlog::info("Follower {:X} (server id {:X}) was given to player {:X}; {}", pActor->formID, acMessage.ServerId, acMessage.OwnerPlayerId,
                     cHere ? "asked for back" : "not near this player, asked for once she is");
        if (cHere)
            RequestOwnership(pActor->formID, acMessage.ServerId, cEntity);
    }
}

void CharacterService::RunFollowerReclaims() const noexcept
{
    // Once a second, asks back each follower of this player that another game runs, once she is loaded and near.
    static std::chrono::steady_clock::time_point s_next;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next || !m_transport.IsConnected())
        return;
    s_next = cNow + std::chrono::seconds(1);

    // Out of a party the server refuses it anyway, and it would only be asked again every few seconds.
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !m_world.GetPartyService().IsInParty())
        return;

    static TiltedPhoques::Map<uint32_t, std::chrono::steady_clock::time_point> s_asked;
    auto view = m_world.view<FormIdComponent, RemoteComponent>();
    for (const auto cEntity : view)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(cEntity).Id));
        if (!pActor || !pActor->IsPlayerFollower() || pActor->IsDead() || !pActor->GetNiNode())
            continue;
        if (glm::distance(glm::vec3(pActor->position), glm::vec3(pPlayer->position)) >= 2048.f)
            continue;
        auto& asked = s_asked[pActor->formID];
        if (cNow < asked)
            continue;
        asked = cNow + std::chrono::seconds(5);
        const auto& remote = view.get<RemoteComponent>(cEntity);
        spdlog::info("Follower {:X} (server id {:X}) is near this player again; asked for", pActor->formID, remote.Id);
        RequestOwnership(pActor->formID, remote.Id, cEntity);
    }
}

void CharacterService::RunFollowerReports() const noexcept
{
    // Once a second. A change counts after two checks: a script can switch the flag off and on again, and each report rebuilds her copy for the others.
    constexpr uint8_t cChecksToReport = 2;
    static std::chrono::steady_clock::time_point s_next;
    static uint64_t s_visit = 0;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next || !m_transport.IsConnected())
        return;
    s_next = cNow + std::chrono::seconds(1);
    ++s_visit;

    const auto report = [this](const entt::entity aEntity, const uint32_t aServerId)
    {
        const auto* pFormId = m_world.try_get<FormIdComponent>(aEntity);
        Actor* pActor = pFormId ? Cast<Actor>(TESForm::GetById(pFormId->Id)) : nullptr;
        const ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
        // Only one loaded here and alive: a grant for one with no 3D is declined, and a body is nobody's follower.
        if (!pExtension || pActor->IsTemporary() || pActor->formID == 0x14 || pExtension->IsRemotePlayer() || !pActor->GetNiNode() || pActor->IsDead())
            return;

        auto& state = s_followerReports[aServerId];
        state.Visit = s_visit;
        const bool cFollower = pActor->IsPlayerFollower();
        if (cFollower == state.Told)
        {
            state.Differs = 0;
            return;
        }
        if (++state.Differs < cChecksToReport)
            return;

        state.Told = cFollower;
        state.Differs = 0;
        RequestFollowerState request{};
        request.ServerId = aServerId;
        request.IsFollower = cFollower;
        m_transport.Send(request);
        spdlog::info("Follower: told the server that {:X} (server id {:X}) {} this player's follower", pActor->formID, aServerId, cFollower ? "is" : "is no longer");
    };

    const auto localView = m_world.view<LocalComponent>();
    for (const auto cEntity : localView)
        report(cEntity, localView.get<LocalComponent>(cEntity).Id);
    const auto remoteView = m_world.view<RemoteComponent>();
    for (const auto cEntity : remoteView)
        report(cEntity, remoteView.get<RemoteComponent>(cEntity).Id);

    for (auto it = s_followerReports.begin(); it != s_followerReports.end();)
        it = it->second.Visit == s_visit ? std::next(it) : s_followerReports.erase(it);
}

void CharacterService::RunReleasedGhosts() const noexcept
{
    if (!s_pendingGhostEnables.empty() && !IsProcessExiting())
    {
        const auto cNow = std::chrono::steady_clock::now();
        std::erase_if(s_pendingGhostEnables, [cNow](const PendingGhostEnable& acPending)
        {
            Actor* pActor = Cast<Actor>(TESForm::GetById(acPending.FormId));
            ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
            if (!pExtension || pActor->IsDeleted())
                return true;
            // Hidden again meanwhile: that one wants the disable, and a save still has it enabled.
            if (CopyRegistry::IsGhost(acPending.FormId))
            {
                pExtension->SetHiddenHere(true);
                return true;
            }
            // A levelled NPC being rebuilt is disabled on purpose, and the rebuild enables it itself.
            if (pExtension->Reconciliation != ActorExtension::ReconciliationStage::None)
            {
                pExtension->SetHiddenHere(false);
                return true;
            }
            if (pActor->IsStillLoading() || !pActor->IsDisabled())
            {
                if (cNow < acPending.GiveUpAt)
                    return false;
                pExtension->SetHiddenHere(false);
                return true;
            }
            pExtension->SetHiddenHere(false);
            pActor->EnableImpl();
            spdlog::info("Ghost: reference {:X} enabled, its disable having landed after it was released", acPending.FormId);
            return true;
        });
    }

    if (s_releasedGhosts.empty())
        return;

    TiltedPhoques::Vector<uint32_t> released;
    released.swap(s_releasedGhosts);

    const auto view = m_world.view<FormIdComponent>();
    for (const uint32_t cFormId : released)
    {
        if (const auto cGhostEntity = Utils::FindByFormId(view, cFormId))
            ProcessNewEntity(*cGhostEntity);
    }
}

void CharacterService::OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) const noexcept
{
    if (acMessage.Gone)
        s_droppedCopies.erase(acMessage.ServerId);

    // The follower that kept this player's own one hidden is gone, or may no longer be another player's.
    // Announced again, it is hidden again if she still is.
    if (const auto hidden = s_hiddenFollowers.find(acMessage.ServerId); hidden != s_hiddenFollowers.end())
    {
        const uint32_t cFormId = hidden->second;
        s_hiddenFollowers.erase(hidden);
        // Only while no copy of hers stands in: deleting that copy brings the reference back itself.
        if (CopyRegistry::StandInFor(cFormId) == 0u)
        {
            CopyRegistry::ForgetGhost(cFormId);
            EnableGhost(cFormId);
        }
    }

    // A character gone from the server goes to every player, in range or not, so a record kept for one nobody has any more ends here.
    // One that only left this player's view is still on the server, and comes back as the same actor.
    if (const auto handed = s_handedAway.find(acMessage.ServerId); acMessage.Gone && handed != s_handedAway.end())
    {
        const uint32_t cOwnId = handed->second.FormId;
        s_handedAway.erase(handed);
        spdlog::info("HandedAway: server character {:X} is gone from the server; actor {:X} is an ordinary actor of this game again", acMessage.ServerId, cOwnId);

        // If it stands here unannounced, it is announced now.
        const auto formView = m_world.view<FormIdComponent>();
        if (const auto cOwnEntity = Utils::FindByFormId(formView, cOwnId))
            ProcessNewEntity(*cOwnEntity);
    }

    // The leader's actor for a quest alias deleted by its game: this game's own, hidden behind it, stays off as its quest left it.
    if (acMessage.Gone)
        if (const uint32_t cGhost = QuestTwins::GhostLeftOffWhenGone(acMessage.ServerId, acMessage.DeletedByOwner))
            LeaveGhostOff(cGhost);

    // A character the leader switched off leaves the server while its owner still runs it.
    // Its owner lets go of it here, so that the actor can be announced again when it is switched back on.
    if (acMessage.Gone)
    {
        const auto localView = m_world.view<LocalComponent>();
        const auto cLocalEntity = Utils::FindById<LocalComponent>(localView, acMessage.ServerId);
        if (cLocalEntity)
        {
            const auto* pFormId = m_world.try_get<FormIdComponent>(*cLocalEntity);
            const uint32_t cFormId = pFormId ? pFormId->Id : 0;
            m_world.remove<LocalAnimationComponent, LocalComponent>(*cLocalEntity);
            // A copy of ours that this game ran is nothing to announce again: it goes, and a reference it stood in for comes back.
            if (cFormId && CopyRegistry::IsOwnCopy(cFormId))
            {
                spdlog::info("Character {:X} is gone from the server; copy {:X} this game ran goes too", acMessage.ServerId, cFormId);
                CharacterService::DeleteTempActor(cFormId);
            }
            return;
        }
    }

    auto view = m_world.view<RemoteComponent>();

    const auto cRemoteEntity = Utils::FindById<RemoteComponent>(view, acMessage.ServerId);

    if (cRemoteEntity)
    {
        const entt::entity cEntity = *cRemoteEntity;

        // A copy whose 3D has not loaded yet has no FormIdComponent; the spawn put its id on the RemoteComponent.
        // Left behind, it would be taken for an actor of this game's own, and stay without its gear.
        const auto& cRemote = view.get<RemoteComponent>(*cRemoteEntity);
        const bool cDeadAtOwner = cRemote.DeadAtOwner;
        uint32_t formId = 0;
        if (const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(*cRemoteEntity))
            formId = pFormIdComponent->Id;
        else if (Actor* pCopy = Cast<Actor>(TESForm::GetById(cRemote.CachedRefId)); pCopy && pCopy->IsTemporary() &&
                 (!cRemote.CachedBaseId || (pCopy->baseForm && pCopy->baseForm->formID == cRemote.CachedBaseId)))
        {
            formId = cRemote.CachedRefId;
            spdlog::info("Removed before loading: server character {:X} is gone before its copy {:X} loaded; the copy goes too", acMessage.ServerId, formId);
        }
        // Its copy is gone already, and with it what would have told which reference it hid.
        else if (const auto* pWaiting = m_world.try_get<WaitingFor3D>(*cRemoteEntity); pWaiting && pWaiting->SpawnRequest.FormId != GameId{})
        {
            const uint32_t cRefId = m_world.GetModSystem().GetGameId(pWaiting->SpawnRequest.FormId);
            if (CopyRegistry::ForgetGhost(cRefId))
                EnableGhost(cRefId);
        }

        if (formId)
        {
            Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
            if (TESForm::IsTemporaryId(formId))
                CharacterService::DeleteTempActor(formId);
            else if (pActor)
            {
                if (acMessage.Gone && !cDeadAtOwner)
                {
                    Takeover::NoteGainedMoving(pActor, m_world.try_get<InterpolationComponent>(cEntity));
                    // TEMPORARY: the action trail of an NPC gained because its owner left.
                    Takeover::LogTrailAtGain(pActor, " (its owner left)");
                }
                pActor->GetExtension()->SetRemote(false);
                VRBodySync::ClearRemotePose(formId);
            }
        }

        DeleteRemoteEntityComponents(cEntity);

        // Gone for everybody while it stands here, so this game runs it now, and unannounced nobody else would see it.
        // A follower's own game can drop her at a gate while her reference walks on in the other game.
        // One dead at its owner stays out of this: announced from a copy that missed the death, it would come back alive.
        // One being rebuilt for a pick has no 3D for a moment, and discovery will not bring it back.
        Actor* pReference = Cast<Actor>(TESForm::GetById(formId));
        const bool cOwnReference = pReference && !pReference->IsTemporary();
        const bool cRebuilding = cOwnReference && pReference->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::None;
        if (acMessage.Gone && !cDeadAtOwner && cOwnReference && (cRebuilding || (pReference->GetNiNode() && !pReference->IsDisabled())) && m_world.all_of<FormIdComponent>(cEntity))
        {
            spdlog::info("Character {:X} is gone from the server while {:X} stands here; announced again from this game", acMessage.ServerId, formId);
            s_teleportsRefused.erase(formId);
            InterpolationSystem::Forget(formId);
            // A pick not started on belonged to the owner that is gone; this game's own stands now.
            if (!cRebuilding)
            {
                m_pendingLeveledConforms.erase(formId);
                m_conformEquipment.erase(formId);
            }
            ProcessNewEntity(cEntity);
            return;
        }

        // A reference standing here that its owner took through a door: announced again, it comes back with its owner's place.
        // Its assignment then moves it out (OnAssignCharacter).
        if (const auto cRefused = s_teleportsRefused.find(formId); cRefused != s_teleportsRefused.end())
        {
            const bool cJustNow = std::chrono::steady_clock::now() - cRefused->second < std::chrono::seconds(2);
            // This player's own follower stays a live actor here: an assignment would not move her, and she would stand frozen.
            const Actor* pReference = Cast<Actor>(TESForm::GetById(formId));
            if (cJustNow && pReference && !pReference->IsPlayerFollower() && m_world.all_of<FormIdComponent>(cEntity))
                ProcessNewEntity(cEntity); // the mark stays for its assignment
            else
                s_teleportsRefused.erase(cRefused);
        }
    }
}

void CharacterService::OnNotifyRespawn(const NotifyRespawn& acMessage) const noexcept
{
    auto view = m_world.view<FormIdComponent, RemoteComponent>();
    const auto cActorEntity = Utils::FindById<RemoteComponent>(view, acMessage.ActorId);

    if (!cActorEntity)
    {
        spdlog::error("Actor to respawn not found in: {:X}", acMessage.ActorId);
        return;
    }

    const auto cId = *cActorEntity;

    auto& formIdComponent = view.get<FormIdComponent>(cId);

    StopTracking(cId, formIdComponent.Id, Cast<Actor>(TESForm::GetById(formIdComponent.Id)), false);

    RequestRespawn request;
    request.ActorId = acMessage.ActorId;

    m_transport.Send(request);
}

void CharacterService::OnBeastFormChange(const BeastFormChangeEvent& acEvent) const noexcept
{
    auto view = m_world.view<FormIdComponent>();

    const auto cPlayerEntity = Utils::FindByFormId(view, 0x14);

    // The player's entity may not exist yet, or may already be torn down.
    if (!cPlayerEntity)
    {
        spdlog::warn("{}: the player has no entity right now; beast form change not sent", __FUNCTION__);
        return;
    }

    std::optional<uint32_t> serverIdRes = Utils::GetServerId(*cPlayerEntity);
    if (!serverIdRes.has_value())
    {
        spdlog::error("{}: failed to find server id", __FUNCTION__);
        return;
    }

    uint32_t serverId = serverIdRes.value();

    RequestRespawn request;
    request.ActorId = serverId;

    Actor* pActor = Utils::GetByServerId<Actor>(serverId);
    if (!pActor)
    {
        spdlog::warn(__FUNCTION__ ": could not find actor for server id {:X}", serverId);
        return;
    }

    TESNPC* pNpc = Cast<TESNPC>(pActor->baseForm);
    if (!pNpc)
    {
        spdlog::warn(__FUNCTION__ ": could not find actor baseform for server id {:X}", serverId);
        return;
    }

    pNpc->Serialize(&request.AppearanceBuffer);
    request.ChangeFlags = pNpc->GetChangeFlags();

    m_transport.Send(request);
}

void CharacterService::OnMountEvent(const MountEvent& acEvent) const noexcept
{
    auto view = m_world.view<FormIdComponent>();

    const auto cRiderLookup = Utils::FindByFormId(view, acEvent.RiderID);

    if (!cRiderLookup)
    {
        spdlog::warn("Rider not found, form id: {:X}", acEvent.RiderID);
        return;
    }

    const entt::entity cRiderEntity = *cRiderLookup;
    const auto* pRiderLocalComponent = m_world.try_get<LocalComponent>(cRiderEntity);
    if (!pRiderLocalComponent)
        return;

    const auto cMountLookup = Utils::FindByFormId(view, acEvent.MountID);

    if (!cMountLookup)
    {
        spdlog::warn("Mount not found, form id: {:X}", acEvent.MountID);
        return;
    }

    const entt::entity cMountEntity = *cMountLookup;

    uint32_t mountServerId = 0;
    uint32_t mountOwnershipEpoch = 0;
    if (const auto* pMountLocalComponent = m_world.try_get<LocalComponent>(cMountEntity))
    {
        mountServerId = pMountLocalComponent->Id;
        mountOwnershipEpoch = pMountLocalComponent->OwnershipEpoch;
    }
    else if (const auto* pMountRemoteComponent = m_world.try_get<RemoteComponent>(cMountEntity))
    {
        mountServerId = pMountRemoteComponent->Id;
        mountOwnershipEpoch = pMountRemoteComponent->OwnershipEpoch;
    }
    else
        return;

    MountRequest request{};
    request.RiderId = pRiderLocalComponent->Id;
    request.RiderOwnershipEpoch = pRiderLocalComponent->OwnershipEpoch;
    request.MountId = mountServerId;
    request.MountOwnershipEpoch = mountOwnershipEpoch;

    m_transport.Send(request);
}

void CharacterService::OnNotifyMount(const NotifyMount& acMessage) const noexcept
{
    auto remoteView = m_world.view<RemoteComponent, FormIdComponent>();

    const auto cRiderEntity = Utils::FindById<RemoteComponent>(remoteView, acMessage.RiderId);

    if (!cRiderEntity)
    {
        spdlog::warn("Rider with remote id {:X} not found.", acMessage.RiderId);
        return;
    }

    auto& riderFormIdComponent = remoteView.get<FormIdComponent>(*cRiderEntity);
    TESForm* pRiderForm = TESForm::GetById(riderFormIdComponent.Id);
    Actor* pRider = Cast<Actor>(pRiderForm);
    if (!pRider)
        return;

    const auto cMountEntity = Utils::FindById<RemoteComponent>(remoteView, acMessage.MountId);
    if (!cMountEntity)
    {
        spdlog::warn("Cannot apply mount update because mount {:X} is unavailable", acMessage.MountId);
        return;
    }

    const auto& mountFormIdComponent = remoteView.get<FormIdComponent>(*cMountEntity);
    Actor* pMount = Cast<Actor>(TESForm::GetById(mountFormIdComponent.Id));
    if (!pMount)
        return;

    const bool cAccepted = pRider->InitiateMountPackage(pMount);
    // Logs that the order arrived and whether the game accepted it (`live-mount`).
    spdlog::info("Mount: copy {:X} of rider {:X} told to ride copy {:X} of mount {:X}; the game {}", pRider->formID, acMessage.RiderId, pMount->formID,
                 acMessage.MountId, cAccepted ? "accepted it" : "refused it");
}

void CharacterService::OnInitPackageEvent(const InitPackageEvent& acEvent) const noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>();

    const auto cActorLookup = Utils::FindByFormId(view, acEvent.ActorId);

    if (!cActorLookup)
        return;

    const entt::entity cActorEntity = *cActorLookup;

    std::optional<uint32_t> actorServerIdRes = Utils::GetServerId(cActorEntity);
    if (!actorServerIdRes.has_value())
    {
        spdlog::error("{}: failed to find server id", __FUNCTION__);
        return;
    }

    NewPackageRequest request;
    request.ActorId = actorServerIdRes.value();
    if (!m_world.GetModSystem().GetServerModId(acEvent.PackageId, request.PackageId.ModId, request.PackageId.BaseId))
        return;

    m_transport.Send(request);
}

void CharacterService::OnNotifyNewPackage(const NotifyNewPackage& acMessage) const noexcept
{
    auto remoteView = m_world.view<RemoteComponent, FormIdComponent>();
    const auto cActorEntity = Utils::FindById<RemoteComponent>(remoteView, acMessage.ActorId);

    if (!cActorEntity)
    {
        spdlog::warn("Actor for package with remote id {:X} not found.", acMessage.ActorId);
        return;
    }

    auto formIdComponent = remoteView.get<FormIdComponent>(*cActorEntity);

    const TESForm* pForm = TESForm::GetById(formIdComponent.Id);
    Actor* pActor = Cast<Actor>(pForm);
    if (!pActor)
        return;

    const uint32_t cPackageFormId = World::Get().GetModSystem().GetGameId(acMessage.PackageId);
    const TESForm* pPackageForm = TESForm::GetById(cPackageFormId);
    if (!pPackageForm)
    {
        spdlog::warn("Actor package not found, base id: {:X}, mod id: {:X}", acMessage.PackageId.BaseId, acMessage.PackageId.ModId);
        return;
    }

    TESPackage* pPackage = Cast<TESPackage>(pPackageForm);
    if (!pPackage)
    {
        // The id resolved to a form that is not a package (a mod mismatch); SetPackage must not get null.
        spdlog::warn("Form {:X} is not a package; leaving actor {:X} on the package it has", cPackageFormId, pActor->formID);
        return;
    }

    pActor->SetPackage(pPackage);
}

void CharacterService::OnAddExperienceEvent(const AddExperienceEvent& acEvent) noexcept
{
    m_cachedExperience += acEvent.Experience;
}

void CharacterService::OnNotifySyncExperience(const NotifySyncExperience& acMessage) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();

    if (PlayerCharacter::LastUsedCombatSkill == -1)
        return;

    pPlayer->AddSkillExperience(PlayerCharacter::LastUsedCombatSkill, acMessage.Experience);
}

/**
 * Send a line a shared character speaks in this game to the other players, with its scene when it has one.
 * The same line spoken twice within a second goes once.
 *
 * @param acEvent The spoken line.
 */
void CharacterService::OnDialogueEvent(const DialogueEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    // The game often speaks a line twice in a row, and each copy sent made the other game stop the line and start it again.
    static uint32_t s_lastActor = 0;
    static String s_lastFile;
    static std::chrono::steady_clock::time_point s_lastAt{};
    const auto cNow = std::chrono::steady_clock::now();
    if (acEvent.ActorID == s_lastActor && acEvent.VoiceFile == s_lastFile && cNow - s_lastAt < 1s)
        return;
    s_lastActor = acEvent.ActorID;
    s_lastFile = acEvent.VoiceFile;
    s_lastAt = cNow;

    const auto cServerId = SpeakerServerId(m_world, acEvent.ActorID, __FUNCTION__);
    if (!cServerId)
        return;

    DialogueRequest request{};
    request.ServerId = *cServerId;
    request.SoundFilename = acEvent.VoiceFile;
    if (acEvent.SceneID && m_world.GetModSystem().GetServerModId(acEvent.SceneID, request.SceneId))
        request.ScenePhase = acEvent.ScenePhase;

    // Logged so that a line the other player did not hear can be traced.
    spdlog::info("Dialogue: {:X} (server id {:X}) says {}{}; sent", acEvent.ActorID, request.ServerId, acEvent.VoiceFile.c_str(),
                 acEvent.SceneID ? fmt::format(" in scene {:X} phase {}", acEvent.SceneID, acEvent.ScenePhase) : std::string());
    m_transport.Send(request);
}

void CharacterService::OnNotifyDialogue(const NotifyDialogue& acMessage) noexcept
{
    // A member can initiate dialogue with an NPC owned by this client.
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ServerId);
    if (!pActor)
    {
        spdlog::info("Dialogue: server id {:X} says {}, but it has no actor here; not heard", acMessage.ServerId, acMessage.SoundFilename.c_str());
        return;
    }

    // Every client plays a quest's scenes itself, so when the line's scene plays here too, the local copy usually voices it.
    // Playing the sender's line would cut that off and end the scene phase early. Menu and other-scene lines still play.
    // A local copy stuck in an earlier phase, on a package of an NPC another game runs, plays the sender's line.
    // If that scene says nothing here, RunSceneLines plays the sender's line after all.
    s_sceneLines.erase(acMessage.ServerId);
    if (IsLineVoicedByLocalScene(pActor, acMessage.SceneId, acMessage.ScenePhase))
    {
        if (SceneLines::IsLaterSentence(acMessage.SoundFilename.c_str()))
        {
            spdlog::info("Dialogue: {:X} (server id {:X}) says {} in scene {:X} (sender's phase {}); a copy says only a line's first sentence by itself, so the sender's plays",
                         pActor->formID, acMessage.ServerId, acMessage.SoundFilename.c_str(), pActor->GetCurrentScene()->formID, acMessage.ScenePhase);
            SayOnCopy(pActor, acMessage.ServerId, acMessage.SoundFilename);
            return;
        }
        spdlog::info("Dialogue: {:X} (server id {:X}) says {} in scene {:X} (sender's phase {}), which plays here too; the local line is kept", pActor->formID,
                     acMessage.ServerId, acMessage.SoundFilename.c_str(), pActor->GetCurrentScene()->formID, acMessage.ScenePhase);
        s_sceneLines[acMessage.ServerId] = SceneLine{acMessage.SoundFilename, pActor->GetCurrentScene()->formID, std::chrono::steady_clock::now()};
        return;
    }

    pActor->StopCurrentDialogue(true);
    s_pendingLines.erase(acMessage.ServerId);
    const bool cStarted = StartLine(pActor, acMessage.SoundFilename.c_str());

    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const float cDistance = pPlayer ? glm::distance(static_cast<glm::vec3>(pActor->position), static_cast<glm::vec3>(pPlayer->position)) : -1.f;

    // The game refuses an actor too far to hear every time, so one past a cell away is not asked again.
    constexpr float cVoiceReach = 4096.f;
    const bool cWaits = !cStarted && cDistance < cVoiceReach;
    if (!cStarted && !cWaits)
        SpeechAudit::NoteLine(pActor->formID, acMessage.SoundFilename.c_str(), SpeechAudit::kNotHeardHere);
    if (cWaits)
        s_pendingLines[acMessage.ServerId] = PendingLine{acMessage.SoundFilename, acMessage.SceneId, acMessage.ScenePhase, std::chrono::steady_clock::now()};

    // How it was played, so that a line the player did not hear can be told apart from one never started.
    const UI* pUI = UI::Get();
    spdlog::info("Dialogue: {:X} (server id {:X}) says {}; {} ({:.0f} units from the player, 3D {}, pause counter {})", pActor->formID, acMessage.ServerId,
                 acMessage.SoundFilename.c_str(), cStarted ? "started here" : !cWaits ? "not started, too far away" : pActor->currentProcess ? "waiting for its lip file" : "waiting for its AI process",
                 cDistance, pActor->GetNiNode() ? "yes" : "no", pUI ? pUI->numPausesGame : 0);
}

/**
 * Send a subtitle a shared character shows in this game to the other players, with its scene when it has one.
 *
 * @param acEvent The subtitle.
 */
void CharacterService::OnSubtitleEvent(const SubtitleEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    const auto cServerId = SpeakerServerId(m_world, acEvent.SpeakerID, __FUNCTION__);
    if (!cServerId)
        return;

    SubtitleRequest request{};
    request.ServerId = *cServerId;
    request.Text = acEvent.Text;
    request.TopicFormId = acEvent.TopicFormID;
    if (acEvent.SceneID && m_world.GetModSystem().GetServerModId(acEvent.SceneID, request.SceneId))
        request.ScenePhase = acEvent.ScenePhase;

    m_transport.Send(request);
}

void CharacterService::OnNotifySubtitle(const NotifySubtitle& acMessage) noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ServerId);
    if (!pActor)
        return;

    // The local copy of the scene shows its own subtitle, see OnNotifyDialogue.
    // Only the actor's own voice line ending hides a subtitle, so a remote one arriving after the local line ended would stay up.
    if (IsLineVoicedByLocalScene(pActor, acMessage.SceneId, acMessage.ScenePhase))
        return;

    // This is only for fallout 4
    TESTopicInfo* pInfo = nullptr;
    pInfo = Cast<TESTopicInfo>(TESForm::GetById(acMessage.TopicFormId));

    SubtitleManager::Get()->ShowSubtitle(pActor, acMessage.Text.c_str(), pInfo);
}

void CharacterService::OnNotifyActorTeleport(const NotifyActorTeleport& acMessage) noexcept
{
    auto& modSystem = m_world.GetModSystem();

    const uint32_t cActorId = World::Get().GetModSystem().GetGameId(acMessage.FormId);

    // A reference hidden behind a stand-in stays where this game's save has it; the stand-in follows the owner's reports.
    if (CopyRegistry::IsGhost(cActorId))
    {
        spdlog::debug("Teleport of {:X} not made: a stand-in shows it here", cActorId);
        return;
    }

    Actor* pActor = Cast<Actor>(TESForm::GetById(cActorId));
    if (!pActor)
    {
        // A reference not in memory here, its cell not being loaded, or of a plugin this game lacks: there is nothing to move.
        spdlog::error(__FUNCTION__ ": failed to retrieve actor to teleport.");
        return;
    }

    // A teleport this player cannot see is not made: an actor not loaded here, going to a place not loaded here.
    // Moving it there would load a far exterior cell, whose streaming can still run once the game has dropped the cell.
    // Nor is one out to the exterior beyond the loaded area: the game reads that cell from disk at once, in this frame.
    // The server keeps where the actor is; an actor that comes into view here later is placed by its assignment.
    const bool cPlaceLoaded = IsPlaceLoadedHere(m_world, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position);
    const bool cActorLoaded = IsActorLoadedHere(pActor);
    if (!cPlaceLoaded && (!cActorLoaded || acMessage.WorldSpaceId))
    {
        spdlog::info("Teleport of actor {:X} not made: {} (world space {:X}, cell {:X}, position ({:.0f}))", pActor->formID,
                     cActorLoaded ? "it goes out beyond the loaded area here" : "it is not loaded here, nor is the place it goes to", acMessage.WorldSpaceId.BaseId,
                     acMessage.CellId.BaseId, acMessage.Position);
        // Only from an interior, to a world this game has: the assignment moves nothing else, and a copy left here unmoved would stand frozen.
        const auto* pTargetWorld = Cast<TESWorldSpace>(TESForm::GetById(modSystem.GetGameId(acMessage.WorldSpaceId)));
        if (cActorLoaded && !pActor->GetWorldSpace() && pTargetWorld && pTargetWorld->GetPersistentCell())
        {
            if (s_teleportsRefused.size() > 256)
                s_teleportsRefused.clear();
            s_teleportsRefused[pActor->formID] = std::chrono::steady_clock::now();
        }
        return;
    }

    if (MoveActor(pActor, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position))
        spdlog::info("Successfully teleported actor, form id: {:X}, world space: {:X}, cell: {:X}, position: ({})", pActor->formID, acMessage.WorldSpaceId.BaseId,
                     acMessage.CellId.BaseId, acMessage.Position);
}

/**
 * As party leader, take up every actor this game has: another game's are asked for as they come near (ProcessNewEntity).
 */
void CharacterService::ClaimAllActors() const noexcept
{
    auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    Vector<entt::entity> entities(view.begin(), view.end());

    for (auto entity : entities)
        ProcessNewEntity(entity);
}

/**
 * A party joined as its leader takes over the actors around this player.
 *
 * @param acEvent The party joined.
 */
void CharacterService::OnPartyJoinedEvent(const PartyJoinedEvent& acEvent) noexcept
{
    if (acEvent.IsLeader)
        ClaimAllActors();
}

/**
 * A lead that passed to this player takes over the actors around them, as joining as leader does.
 * The claims wait kLeadTakeoverAfter: a leader who left has its actors handed on after the news of the new lead, and a claim made before is refused.
 *
 * @param acEvent The lead passing to another player.
 */
void CharacterService::OnPartyLeadChanged(const PartyLeadChangedEvent& acEvent) noexcept
{
    m_claimAllAt = acEvent.IsLeader ? std::chrono::steady_clock::now() + kLeadTakeoverAfter : std::chrono::steady_clock::time_point{};
}

/**
 * Claim the actors around this player once a lead taken over is due (OnPartyLeadChanged), and this player still leads.
 */
void CharacterService::RunLeadTakeover() noexcept
{
    if (m_claimAllAt == std::chrono::steady_clock::time_point{} || std::chrono::steady_clock::now() < m_claimAllAt)
        return;
    m_claimAllAt = {};
    if (!m_world.GetPartyService().IsLeader())
        return;
    spdlog::info("Lead taken over: taking up the actors around this player");
    ClaimAllActors();
}

bool CharacterService::MoveActor(const Actor* apActor, const GameId& acWorldSpaceId, const GameId& acCellId, const Vector3_NetQuantize& acPosition) const noexcept
{
    TESObjectCELL* pCell = nullptr;
    if (!acWorldSpaceId)
    {
        const uint32_t cCellId = m_world.GetModSystem().GetGameId(acCellId);
        pCell = Cast<TESObjectCELL>(TESForm::GetById(cCellId));
    }
    // In case of lazy-loading of exterior cells
    else
    {
        const uint32_t cWorldSpaceId = m_world.GetModSystem().GetGameId(acWorldSpaceId);
        TESWorldSpace* const pWorldSpace = Cast<TESWorldSpace>(TESForm::GetById(cWorldSpaceId));
        if (pWorldSpace)
        {
            GridCellCoords coordinates = GridCellCoords::CalculateGridCellCoords(acPosition);
            pCell = pWorldSpace->LoadCell(coordinates.X, coordinates.Y);
        }
    }

    if (!pCell)
    {
        spdlog::error(__FUNCTION__ ": failed to fetch cell to teleport, actor: {:X}, worldspace: {:X}, cell: {:X}, position: {}", apActor->formID, acWorldSpaceId.BaseId, acCellId.BaseId, acPosition);
        return false;
    }

    // MoveTo drops the actor's 3D for a frame; this keeps discovery from taking that for a remote copy leaving.
    DiscoveryService::NoteMovedHere(apActor->formID);
    apActor->MoveTo(pCell, acPosition);
    return true;
}

// The party leader's game takes an NPC near its own player, and leaves one farther away with the game that runs it.
// Taken at any distance, an NPC at the edge of both games' loaded areas went back and forth: claimed here, given up as it left this game's area, announced again by the other.
constexpr float cLeaderClaimDistance = 6000.f;

/**
 * Check whether the party leader's game may take an NPC another game runs.
 * A temporary actor is not the same one in another game, a mount goes with its rider, and a body stays with its owner.
 *
 * @param apActor The NPC.
 * @param acRemote Its copy's remote component here.
 * @return True for a placed NPC that is not a mount and is alive at its owner.
 */
static bool IsLeaderClaimable(const Actor* apActor, const RemoteComponent& acRemote) noexcept
{
    return !apActor->IsTemporary() && !apActor->IsMount() && !apActor->IsDead() && !acRemote.DeadAtOwner;
}

/**
 * Check whether an NPC is near this game's player, for the leader's claim.
 * It is measured where its owner last reported it, which can be far from where this game's reference was.
 *
 * @param apActor The NPC.
 * @param apInterpolation Its playback of its owner's reports, if it has one.
 * @return True within cLeaderClaimDistance in the player's worldspace, or in the player's own cell indoors.
 */
static bool IsNearLocalPlayer(const Actor* apActor, const InterpolationComponent* apInterpolation) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return false;

    // A whole interior is loaded, so it has no edge to go back and forth across: inside the player's cell every NPC is near, as before.
    const TESWorldSpace* pWorldSpace = pPlayer->GetWorldSpace();
    if (!pWorldSpace)
        return apActor->parentCell == pPlayer->parentCell;
    if (apActor->GetWorldSpace() != pWorldSpace)
        return false;

    glm::vec3 position(apActor->position);
    if (apInterpolation)
        position = apInterpolation->TimePoints.empty() ? apInterpolation->Position : apInterpolation->TimePoints.back().Position;
    return glm::distance(position, glm::vec3(pPlayer->position)) <= cLeaderClaimDistance;
}

/**
 * Check whether an actor is a horse that draws a cart: the game gives these a race of their own.
 *
 * @param apActor The actor.
 * @return True for CartHorseRace.
 */
static bool IsCartHorse(const Actor* apActor) noexcept
{
    constexpr uint32_t cCartHorseRace = 0xDE505;
    const auto* pRace = reinterpret_cast<const TESForm*>(apActor->race); // TESRace derives from TESForm first
    return pRace && pRace->formID == cCartHorseRace;
}

/**
 * Find out whether an NPC is on a ride in its owner's game (RiderClaimRule).
 *
 * @param apActor The NPC.
 * @param apInterpolation Its playback of its owner's reports, if it has one.
 * @param aHasRidden Whether it was found on a ride before, with its claim still waiting for that.
 * @return Whether it is on a ride, or that this is not known yet.
 */
static RiderClaimRule::Ride RideAtOwner(Actor* apActor, const InterpolationComponent* apInterpolation, const bool aHasRidden) noexcept
{
    RiderClaimRule::Seen seen;
    seen.HasRidden = aHasRidden;
    seen.SitSleepState = apActor->actorState.SitSleepState();
    static BSFixedString s_onHorse("bIsRiding");
    apActor->animationGraphHolder.GetVariableBool(&s_onHorse, &seen.OnHorse);
    seen.CartHorse = IsCartHorse(apActor);
    // A speed takes two reports; a copy's first seconds have none.
    if (apInterpolation && apInterpolation->TimePoints.size() >= 2)
        seen.OwnerSpeed = InterpolationSystem::ReportedSpeed(apActor->formID, *apInterpolation);
    return RiderClaimRule::RideOf(seen);
}

/**
 * Decide whether the leader's claim on an NPC waits because it rides in its owner's game, or draws a cart there, or may do so.
 * Taken over on its ride, an NPC loses the seat and a cart horse stops, so it is asked for once it has been off the seat, or has stood, for RiderClaimRule::kOffSeatBeforeClaim.
 * The start and the end of a ride's wait are logged.
 *
 * @param apActor The NPC.
 * @param apInterpolation Its playback of its owner's reports, if it has one.
 * @param aRemote Its copy's remote component here.
 * @return True when the claim waits.
 */
static bool ClaimWaitsForRider(Actor* apActor, const InterpolationComponent* apInterpolation, RemoteComponent& aRemote) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    const bool cHasRidden = aRemote.LastRodeAt != std::chrono::steady_clock::time_point{};
    const RiderClaimRule::Ride cRide = RideAtOwner(apActor, apInterpolation, cHasRidden);
    if (cRide == RiderClaimRule::Ride::NotKnown)
        return true;

    if (cRide == RiderClaimRule::Ride::OnOne)
    {
        if (!cHasRidden && IsCartHorse(apActor))
            spdlog::info("LeaderClaim: cart horse {:X} (server id {:X}) is another game's; not asked for until it has stood for {} s", apActor->formID, aRemote.Id,
                         RiderClaimRule::kOffSeatBeforeClaim.count());
        else if (!cHasRidden)
            spdlog::info("LeaderClaim: actor {:X} (server id {:X}) rides in its owner's game (sit/sleep state {}); not asked for until it has been off its seat for {} s",
                         apActor->formID, aRemote.Id, apActor->actorState.SitSleepState(), RiderClaimRule::kOffSeatBeforeClaim.count());
        aRemote.LastRodeAt = cNow;
        return true;
    }

    if (cNow - aRemote.LastRodeAt < RiderClaimRule::kOffSeatBeforeClaim)
        return true;

    if (cHasRidden)
    {
        spdlog::info("LeaderClaim: actor {:X} (server id {:X}) has {} for {} s; asked for now", apActor->formID, aRemote.Id, IsCartHorse(apActor) ? "stood" : "been off its seat",
                     RiderClaimRule::kOffSeatBeforeClaim.count());
        aRemote.LastRodeAt = {};
    }
    return false;
}

/**
 * Check whether this game came into the place it is in, or to the server, less than 10 s ago; to be called on every update.
 * It is still bringing actors in then, and the server holds its claims back for as long (CharacterService::HoldUntilSettled there).
 *
 * @param aOnline Whether this game is connected.
 * @return True until 10 s after the last loading screen and the connection.
 */
static bool HasJustArrived(const bool aOnline) noexcept
{
    constexpr auto cSettleTime = 10s;
    static std::chrono::steady_clock::time_point s_arrivedAt{};
    static uint32_t s_loadingScreens = 0;

    // This update may not run while a loading screen shows, so one the game queued since the last update counts too.
    const uint32_t cLoadingScreens = UI::LoadingScreensQueued();
    const auto cNow = std::chrono::steady_clock::now();
    if (!aOnline || cLoadingScreens != s_loadingScreens || GameScreens::IsLoading())
        s_arrivedAt = cNow;
    s_loadingScreens = cLoadingScreens;
    return cNow - s_arrivedAt < cSettleTime;
}

/**
 * As party leader, look once a second for the copies to ask for (ClaimWhenNear): each once it has its 3D, is near this player and has not ridden for a while.
 * One that came far from this player is asked for when it comes near; one riding in its owner's game or drawing a cart there, once that has ended (RiderClaimRule).
 * None is asked for right after an arrival: the server would grant it 10 s later, when the NPC may have got on a ride.
 */
void CharacterService::RunLeaderClaims() const noexcept
{
    const bool cOnline = m_transport.IsOnline();
    const bool cJustArrived = HasJustArrived(cOnline);

    static std::chrono::steady_clock::time_point s_nextCheck{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_nextCheck)
        return;
    s_nextCheck = cNow + std::chrono::seconds(1);

    if (!cOnline || cJustArrived || !m_world.GetPartyService().IsLeader())
        return;

    auto view = m_world.view<FormIdComponent, RemoteComponent>(entt::exclude<WaitingFor3D>);
    for (const auto cEntity : view)
    {
        auto& remoteComponent = view.get<RemoteComponent>(cEntity);
        if (!remoteComponent.ClaimWhenNear)
            continue;

        Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(cEntity).Id));
        const auto* pInterpolation = m_world.try_get<InterpolationComponent>(cEntity);
        if (!pActor || pActor->IsDisabled() || !pActor->GetNiNode() || !IsLeaderClaimable(pActor, remoteComponent) || !IsNearLocalPlayer(pActor, pInterpolation))
            continue;

        if (ClaimWaitsForRider(pActor, pInterpolation, remoteComponent))
            continue;

        // One try, as on arrival: a claim refused here is not repeated every second.
        remoteComponent.ClaimWhenNear = false;
        spdlog::info("Sending ownership claim for actor {:X} with server id {:X}; it came within {:.0f} units of this player", pActor->formID, remoteComponent.Id, cLeaderClaimDistance);
        RequestOwnership(pActor->formID, remoteComponent.Id, cEntity);
    }
}

/**
 * Bring an actor this game now has into the shared world.
 * Another game's: as party leader, it is asked for once it is near this player and not riding (RunLeaderClaims); this player's own follower at once.
 * This game's own: announced to the server, unless it is a ghost, a removed copy or one given to another player.
 *
 * @param aEntity The actor's entity.
 */
void CharacterService::ProcessNewEntity(entt::entity aEntity) const noexcept
{
    if (!m_transport.IsOnline())
        return;

    auto& formIdComponent = m_world.get<FormIdComponent>(aEntity);

    Actor* const pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
    if (!pActor)
    {
        spdlog::warn(__FUNCTION__ ": actor for new entity not found, form id: {:X}", formIdComponent.Id);
        return;
    }

    // A ghost: a copy of the owner's creature is bound to the server in its place (see CopyRegistry).
    // One that was not loaded when the copy was made turns up here, enabled, once its cell loads, and is disabled now.
    if (CopyRegistry::IsGhost(formIdComponent.Id))
    {
        // Only a loaded one, as StandInForForeignCreature: this also runs for a reference just released, which may have no 3D yet.
        if (pActor && !pActor->IsDisabled() && pActor->GetNiNode() && !pActor->IsDeleted() && !pActor->IsStillLoading() && !IsProcessExiting())
        {
            HideGhost(pActor);
            spdlog::info("Ghost: reference {:X} loaded after its stand-in; disabled", formIdComponent.Id);
        }
        return;
    }

    if (auto* pRemoteComponent = m_world.try_get<RemoteComponent>(aEntity); pRemoteComponent)
    {
        // TODO(cosideci): don't just take all actors (i.e. from other parties),
        // maybe check it server side, add a variable to the request.
        // A body stays with its owner: a hand on it is what asks for it (IsRemoteBodyGrabbedHere).
        if (m_world.GetPartyService().IsLeader() && IsLeaderClaimable(pActor, *pRemoteComponent))
        {
            // A player's own follower is claimed at any distance, as before: the server decides that claim by its follower rules.
            if (pActor->IsPlayerFollower())
            {
                pRemoteComponent->ClaimWhenNear = false;
                spdlog::info("Sending ownership claim for actor {:X} with server id {:X}", pActor->formID, pRemoteComponent->Id);

                RequestOwnership(pActor->formID, pRemoteComponent->Id, aEntity);
                return;
            }

            pRemoteComponent->ClaimWhenNear = true;
            spdlog::info("New entity remotely managed, form id: {:X}, server id: {:X}; asked for once it is within {:.0f} units of this player and not riding", pActor->formID,
                         pRemoteComponent->Id, cLeaderClaimDistance);
            return;
        }

        spdlog::info("New entity remotely managed, form id: {:X}, server id: {:X}", pActor->formID, pRemoteComponent->Id);
        return;
    }

    if (m_world.any_of<RemoteComponent, LocalComponent, WaitingForAssignmentComponent>(aEntity))
        return;

    // A removed copy waits, switched on if it had no 3D, until the game lets go of it (RunWaitingCopies).
    // Its cell loading again gives it 3D; announced, it would become this game's NPC and a nameless copy in the other game.
    // It is not announced, it is switched off at the start of a frame, and its wait starts again now that the game runs it.
    if (WaitingCopy* pWaiting = pActor->IsTemporary() ? FindWaitingCopy(pActor) : nullptr)
    {
        spdlog::info("OwnCopy: {:X} came back with its cell after its removal; not announced, to be switched off", pActor->formID);
        pWaiting->QueuedAt = std::chrono::steady_clock::now();
        FrameStartSwitchOff::Queue(pActor);
        return;
    }

    // One of this game's own actors given to another player while out of view (see s_handedAway).
    // The server still has it and sends it when in range; announcing it here would duplicate it for everybody.
    if (uint32_t serverId = 0; IsHandedAway(pActor, serverId))
    {
        const auto remoteView = m_world.view<RemoteComponent>();
        const bool cCopyStands = std::any_of(std::begin(remoteView), std::end(remoteView), [remoteView, serverId](entt::entity aOther) { return remoteView.get<RemoteComponent>(aOther).Id == serverId; });
        if (cCopyStands)
            spdlog::warn("HandedAway: actor {:X} is back in view after the server sent character {:X}, so a copy of it stands here too; not handled, both stay", pActor->formID,
                         serverId);
        else
            spdlog::info("HandedAway: actor {:X} is back in view and is still server character {:X}; not announced as a new one, the server sends it when it is in range",
                         pActor->formID, serverId);
        return;
    }

    CacheSystem::Setup(World::Get(), aEntity, pActor);

    RequestServerAssignment(aEntity);
}

void CharacterService::RequestServerAssignment(const entt::entity aEntity) const noexcept
{
    if (!m_transport.IsOnline())
        return;

    static uint32_t sCookieSeed = 0;

    const auto& formIdComponent = m_world.get<FormIdComponent>(aEntity);

    auto* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
    if (!pActor)
        return;

    TESNPC* pNpc = Cast<TESNPC>(pActor->baseForm);
    if (!pNpc)
        return;

    // Switched on here a moment ago: the leader's game announces it, and this one's actor becomes its copy.
    // Announced from here first, it stood where this game had it, not where the leader's plugin put it, and was this game's.
    if (WaitsForLeader(pActor, m_world.GetPartyService().IsLeader()))
    {
        if (std::find(s_notAnnounced.begin(), s_notAnnounced.end(), aEntity) == s_notAnnounced.end())
            s_notAnnounced.push_back(aEntity);
        spdlog::info("Actor {:X} was switched on by {}; waiting up to {} s for its character before announcing it here", pActor->formID,
                     s_switchedOn[pActor->formID].ByLeadersGame ? "the leader's game" : "this game's own script with the leader here",
                     std::chrono::duration_cast<std::chrono::seconds>(cWaitForLeader).count());
        return;
    }

    AssignCharacterRequest message{};

    message.Cookie = sCookieSeed;

    if (!m_world.GetModSystem().GetServerModId(formIdComponent.Id, message.ReferenceId))
    {
        spdlog::error("Server reference id not found for form id {:X}", formIdComponent.Id);
        return;
    }

    // An actor the game holds outside any cell (taken out of the world, or not placed yet) is not announced.
    if (!pActor->parentCell)
    {
        spdlog::info("Actor {:X} has no cell; not announced to the server", pActor->formID);
        if (std::find(s_notAnnounced.begin(), s_notAnnounced.end(), aEntity) == s_notAnnounced.end())
            s_notAnnounced.push_back(aEntity);
        return;
    }

    if (!m_world.GetModSystem().GetServerModId(pActor->parentCell->formID, message.CellId))
    {
        spdlog::error("Server cell id not found for cell id {:X}", pActor->parentCell->formID);
        return;
    }

    if (const auto pWorldSpace = pActor->GetWorldSpace())
    {
        if (!m_world.GetModSystem().GetServerModId(pWorldSpace->formID, message.WorldSpaceId))
            return;
    }

    message.Position = pActor->position;
    message.Rotation.x = pActor->rotation.x;
    message.Rotation.y = pActor->rotation.z;

    // Serialize the base form
    const auto isPlayer = (formIdComponent.Id == 0x14);
    const auto isTemporary = pActor->IsTemporary();

    if (isPlayer)
    {
        pNpc->MarkChanged(0x2000800);
    }

    const auto changeFlags = pNpc->GetChangeFlags();

    if (isPlayer || changeFlags != 0)
    {
        message.ChangeFlags = changeFlags;
        pNpc->Serialize(&message.AppearanceBuffer);
    }

    if (isPlayer)
        message.FaceTints = PlayerLook::FaceTints();

    if (isPlayer)
    {
        auto& questLog = message.QuestContent.Entries;
        auto& modSystem = m_world.GetModSystem();

        for (const auto& objective : PlayerCharacter::Get()->objectives)
        {
            auto* pQuest = objective.instance->quest;
            if (!pQuest)
                continue;

            if (!QuestService::IsNonSyncableQuest(pQuest))
            {
                GameId id{};

                if (modSystem.GetServerModId(pQuest->formID, id))
                {
                    auto& entry = questLog.emplace_back();
                    entry.Stage = pQuest->currentStage;
                    entry.Id = id;
                }
            }
        }

        // remove duplicates
        const auto ip = std::unique(questLog.begin(), questLog.end());
        questLog.resize(std::distance(questLog.begin(), ip));
    }

    message.CurrentActorData = BuildActorData(pActor);

    message.FactionsContent = pActor->GetFactions();
    message.IsDragon = pActor->IsDragon();
    message.IsMount = pActor->IsMount();
    message.IsPlayerSummon = pActor->GetCommandingActor() && pActor->GetCommandingActor()->formID == 0x14;
    message.IsFollower = !isPlayer && pActor->IsPlayerFollower() && !pActor->IsDead();

    if (const TESNPC* pPick = pActor->GetLeveledPick())
    {
        const uint32_t pickFormId = pPick->formID;
        if (m_world.GetModSystem().GetServerModId(pickFormId, message.LeveledNpcPickId))
            spdlog::info("Captured leveled NPC pick {:X} for actor {:X} (base {:X})", pickFormId, pActor->formID, pNpc->formID);
        else
            spdlog::warn("Leveled NPC pick {:X} has no server id, identity sync skipped", pickFormId);
    }
    else if (pNpc->IsTemporary())
    {
        spdlog::info("No leveled pick recoverable for temp base {:X} (actor {:X}), identity sync unavailable", pNpc->formID, pActor->formID);
    }

    message.QuestAlias = QuestTwins::KeyOf(m_world, pActor);

    // A temporary levelled actor is sent as its original NPC, which holds its name, outfit and all its template does not give; the pick gives the rest.
    // Its template base would be the pick itself when only the looks come from the list, and the copy would lose the rest.
    if (TESNPC* pOriginal = LeveledNpcSystem::GetOriginalBase(pActor); isTemporary && message.LeveledNpcPickId != GameId{} && LeveledNpcSystem::IsLeveledNpcBase(pOriginal))
        pNpc = pOriginal;
    else if (pNpc->IsTemporary())
        pNpc = pNpc->GetTemplateBase();

    // The base form is sent for every actor but the player (the server rejects it there), not only temporary ones.
    // A levelled reference can roll as another creature on each machine; the base lets the other side tell them apart.
    if (pNpc && !isPlayer)
    {
        if (!m_world.GetModSystem().GetServerModId(pNpc->formID, message.FormId) && isTemporary)
        {
            spdlog::error("Server NPC form id not found for form id {:X}", pNpc->formID);
            return;
        }
    }

    // Serialize actions
    auto* const pExtension = pActor->GetExtension();

    message.LatestAction = pExtension->LatestAnimation;
    pActor->SaveAnimationVariables(message.LatestAction.Variables);

    spdlog::debug("Request id: {:X}, cookie: {:X}, entity: {:X}", formIdComponent.Id, sCookieSeed, to_integral(aEntity));

    if (m_transport.Send(message))
    {
        m_world.emplace<WaitingForAssignmentComponent>(aEntity, sCookieSeed);

        sCookieSeed++;
    }
}

/**
 * Release a tracked actor's server character: handed on to another player, or as deleted when this game did away with it.
 *
 * @param aEntity Its entity.
 * @param aFormId Its form id.
 * @param apActor The actor itself, null once the game has freed it: its id may already name another object.
 * @param aGoneForEveryone True to release it as deleted whatever its state: this game hides it behind another game's actor (QuestTwins).
 */
void CharacterService::CancelServerAssignment(const entt::entity aEntity, const uint32_t aFormId, Actor* apActor, const bool aGoneForEveryone) const noexcept
{
    // Gone from the game, so its id may be given to an actor of the game's own next. See s_lastConnectionCopies.
    s_lastConnectionCopies.erase(aFormId);

    // TEMPORARY: logs what a temporary actor was when its removal was noticed (checked by live-copies-left, live-seeker-copy-*).
    const bool cTemporaryId = TESForm::IsTemporaryId(aFormId);
    const bool cGameMade = !CopyRegistry::IsOwnCopy(aFormId);
    if (cTemporaryId)
    {
        Actor* pSeen = apActor;
        spdlog::info("CopyGone: {:X} removed as {}; the actor is {}; made by this client: {}", aFormId,
                     m_world.all_of<RemoteComponent>(aEntity) ? "remote" : m_world.all_of<LocalComponent>(aEntity) ? "local" : m_world.all_of<WaitingForAssignmentComponent>(aEntity) ? "waiting" : "untracked",
                     pSeen ? (pSeen->IsDeleted() ? "still there, marked deleted" : pSeen->GetNiNode() ? "still there, with 3D" : "still there, no 3D") : "gone from the game already",
                     CopyRegistry::IsOwnCopy(aFormId) ? "yes" : "no");

        // TEMPORARY: why a dead copy near the player loses its 3D, the body vanishing until it is spawned again.
        if (pSeen && m_world.all_of<RemoteComponent>(aEntity) && pSeen->IsDead() && !pSeen->GetNiNode())
        {
            const TESObjectCELL* pCell = pSeen->GetParentCellEx();
            const PlayerCharacter* pPlayer = PlayerCharacter::Get();
            spdlog::info("CopyGone: dead copy {:X} lost its 3D {:.0f} units from the player; its cell {:X}, attached {}, disabled {}, form flags {:X}", aFormId,
                         pPlayer ? glm::distance(static_cast<glm::vec3>(pSeen->position), static_cast<glm::vec3>(pPlayer->position)) : -1.f, pCell ? pCell->formID : 0,
                         pCell && pCell->IsAttached(), pSeen->IsDisabled(), pSeen->flags);
        }

        // TEMPORARY: where a copy of ours stands when it is removed with its 3D (live-copy-grid-edge).
        if (pSeen && !cGameMade && !pSeen->IsDeleted() && pSeen->GetNiNode())
            CopyRemovalDiag::LogRemovedWith3D(pSeen);
    }

    if (m_world.all_of<RemoteComponent>(aEntity))
    {
        if (!cTemporaryId)
            s_droppedCopies[m_world.get<RemoteComponent>(aEntity).Id] = aFormId;

        Actor* pActor = apActor;

        if (pActor)
        {
            if (pActor->IsTemporary() && !IsProcessExiting() && !CopyRegistry::IsOwnCopy(aFormId))
            {
                // The game's own temporary actor, remote only because the server gave it to somebody else.
                // The game is disposing of it and will finish; only the record of it is ours. See CopyRegistry.
                spdlog::info("Temporary remote {:X} was made by the game, not by this client; left to the game (form flags {:X})", aFormId, pActor->flags);
                const uint32_t refWord = static_cast<uint32_t>(pActor->handleRefObject.refCount);
                RecentDeletes::Record(pActor, aFormId, refWord & 0x3FF, refWord, RecentDeletes::kLeftToGame);
                if (ActorExtension* pExtension = pActor->GetExtension())
                    pExtension->SetRemote(false);

                const uint32_t cServerId = m_world.get<RemoteComponent>(aEntity).Id;
                s_handedAway[cServerId] = HandedAway{aFormId, pActor->baseForm ? pActor->baseForm->formID : 0};
                spdlog::info("HandedAway: actor {:X} is server character {:X}, another player's now; remembered, so that it is the same actor when it comes back", aFormId,
                             cServerId);
            }
            else if (pActor->IsTemporary() && !IsProcessExiting())
            {
                // Read first: below, the copy may be deleted.
                const bool cOffByThisGame = IsSwitchedOffByThisGame(pActor);

                // This runs while the game is disposing of the actor; freeing a copy it still holds is a use-after-free.
                // Who still has a claim on it is recorded first; the outstanding BSPointerHandle count is what matters.
                uint32_t claims = 0;
                if (const PlayerCharacter* pPlayer = PlayerCharacter::Get())
                {
                    if (pPlayer->GetCombatTarget() == pActor)
                        claims |= RecentDeletes::kPlayerCombatTarget;
                }
                if (pActor->currentProcess)
                    claims |= RecentDeletes::kHasProcess;
                if (pActor->GetNiNode())
                    claims |= RecentDeletes::kHas3D;
                if (pActor->actorState.IsDeadOrDying())
                    claims |= RecentDeletes::kDeadOrDying;

                // Anyone else fighting it, among the actors this mod tracks (a short loop).
                {
                    auto combatView = m_world.view<FormIdComponent>();
                    for (auto other : combatView)
                    {
                        Actor* pOther = Cast<Actor>(TESForm::GetById(combatView.get<FormIdComponent>(other).Id));
                        if (pOther && pOther != pActor && pOther->GetCombatTarget() == pActor)
                        {
                            claims |= RecentDeletes::kOtherCombatTarget;
                            break;
                        }
                    }
                }

                const uint32_t refWord = static_cast<uint32_t>(pActor->handleRefObject.refCount);
                const uint32_t handles = refWord & 0x3FF;
                RecentDeletes::Record(pActor, aFormId, handles, refWord, claims);

                if (CopyRemovalPolicy::OnRemoved(handles, s_waitingCopies.size()) == CopyRemovalPolicy::Action::WaitDisabled)
                {
                    // Each outcome (held, freed, forced out) logs its own line; session-report.py counts them.
                    spdlog::info("Temporary Remote Held {:X}: {} handle(s) still on it, disabled and queued ({} of {} slots used)",
                                 aFormId, handles, s_waitingCopies.size() + 1, CopyRemovalPolicy::kMaxWaiting);

                    // Disabled, not freed: silent, no AI, not drawn, and nothing dangling.
                    QueueWaitingCopy(pActor, aFormId, CopyRemovalDiag::RemovalPath::Discovery);
                    ReleaseGhostOf(aFormId);
                    DeleteRemoteEntityComponents(aEntity);

                    // The server still counts this character as spawned here; announcing the cell again makes it re-send it.
                    if (m_transport.IsConnected())
                        ReannounceUnlessOffByThisGame(aFormId, cOffByThisGame);
                    return;
                }

                // Nothing holds it, or the waiting list is full: free it here.
                // The bound keeps disabled copies from piling up while the game keeps its claims on them.
                if (handles == 0)
                {
                    spdlog::info("Temporary Remote Deleted {:X}: nothing held it", aFormId);
                }
                else
                {
                    // Freed while still held, because the list is full: if this is common, kMaxWaiting needs raising.
                    spdlog::warn("CopyFreedHeld: {:X} freed immediately with {} handle(s) still outstanding -- the waiting list was full ({} slots)",
                                 aFormId, handles, CopyRemovalPolicy::kMaxWaiting);
                }

                pActor->Delete();
                CopyRegistry::ForgetOwnCopy(aFormId);
                ReleaseGhostOf(aFormId);

                // The cell unloaded under the copy, but the server still counts this character as spawned here.
                // Announcing the cell again makes the server re-send everything in it.
                if (m_transport.IsConnected())
                    ReannounceUnlessOffByThisGame(aFormId, cOffByThisGame);
            }
            else
            {
                pActor->GetExtension()->SetRemote(false);
            }
        }
        // Gone from the game already: what it stood in for is not left hidden, and the game may give its id to an actor of its own next.
        else if (cTemporaryId)
        {
            CopyRegistry::ForgetOwnCopy(aFormId);
            ReleaseGhostOf(aFormId);
        }

        DeleteRemoteEntityComponents(aEntity);

        return;
    }

    // Not remote: a copy of ours that this client now runs is let go by the game like its own actors, not deleted here.
    // So its id leaves the copy registry.
    CopyRegistry::ForgetOwnCopy(aFormId);

    // Keep the cookie until the server response arrives so awarded ownership can be relinquished.
    if (m_world.all_of<WaitingForAssignmentComponent>(aEntity))
    {
        auto& waitingComponent = m_world.get<WaitingForAssignmentComponent>(aEntity);
        waitingComponent.Cancelled = true;
        return;
    }

    if (m_world.all_of<LocalComponent>(aEntity))
    {
        auto& localComponent = m_world.get<LocalComponent>(aEntity);

        // A character run here on the copy standing in for a reference: the reference comes back with it.
        if (cTemporaryId)
            ReleaseGhostOf(aFormId);

        RequestOwnershipTransfer request{};
        request.ServerId = localComponent.Id;
        request.OwnershipEpoch = localComponent.OwnershipEpoch;
        request.Reason = OwnershipReleaseReason::Relinquish;

        // A temporary actor deleted or switched off while its cell is still loaded was done away with on purpose, as by a script's Delete or Disable.
        // Handed to another player it would live on there, so it is released as deleted instead.
        // One already freed is let go as before: the game also frees those of a cell left by a door or a teleport, for a player still there to take on.
        const TESObjectCELL* pCell = apActor ? apActor->GetParentCellEx() : nullptr;
        // Only this game's own actor counts, switched off by the game or a script: a copy taken over from another game goes back to it,
        // and one our own code switched off (OffByOurCode) is no script's doing.
        const bool cSwitchedOff = cGameMade && apActor && !apActor->IsDeleted() && IsSwitchedOffByThisGame(apActor);
        const bool cDoneAwayWithHere = cTemporaryId && apActor && (apActor->IsDeleted() || cSwitchedOff) && pCell && pCell->IsAttached();
        const bool cDeletedHere = (aGoneForEveryone || cDoneAwayWithHere) && !IsProcessExiting();
        if (cDeletedHere)
            request.Reason = OwnershipReleaseReason::Deleted;

        if (Actor* pActor = apActor)
        {
            if (!pActor->IsTemporary())
            {
                auto& modSystem = m_world.GetModSystem();

                if (TESWorldSpace* pWorldSpace = pActor->GetWorldSpace())
                {
                    if (!modSystem.GetServerModId(pWorldSpace->formID, request.WorldSpaceId))
                        spdlog::error("World space id not found, despite having a world space, {:X}", pWorldSpace->formID);
                }

                if (TESObjectCELL* pCell = pActor->GetParentCellEx())
                {
                    if (!modSystem.GetServerModId(pCell->formID, request.CellId))
                        spdlog::error("Cell id not found, despite having a cell, {:X}", pCell->formID);
                }

                request.Position = pActor->position;
            }
        }

        if (cDeletedHere)
        {
            const char* cpWhat = cSwitchedOff ? "switched off" : "deleted";
            if (aGoneForEveryone)
                cpWhat = "hidden behind another game's actor";
            spdlog::info("Deleted: local actor {:X}, server id {:X}, was {} here; released as deleted", aFormId, request.ServerId, cpWhat);
        }
        else
            spdlog::info(
                "Transferring ownership of local actor, server id: {:X}, epoch: {}, worldspace: {:X}, cell: {:X}, position: "
                "({})",
                request.ServerId, request.OwnershipEpoch, request.WorldSpaceId.BaseId, request.CellId.BaseId, request.Position);

        m_transport.Send(request);

        // One of this game's own temporary actors, given up because its cell unloaded (see s_handedAway).
        // If another player is there, the server gives it to them under this same server id.
        if (cTemporaryId && cGameMade && !cDeletedHere && !IsProcessExiting())
        {
            const Actor* pOwn = Cast<Actor>(TESForm::GetById(aFormId));
            s_handedAway[request.ServerId] = HandedAway{aFormId, pOwn && pOwn->baseForm ? pOwn->baseForm->formID : 0};
            spdlog::info("HandedAway: actor {:X} was server character {:X} and is given up; remembered, in case the server gives it to another player and sends it back", aFormId,
                         request.ServerId);
        }

        // Its factions too, or the entity would never be empty and stay for the rest of the session (StopTracking).
        m_world.remove<LocalAnimationComponent, LocalComponent, CacheComponent>(aEntity);
    }
}

/**
 * Release a tracked actor's server character and stop tracking it here.
 *
 * @param aEntity Its entity.
 * @param aFormId Its form id.
 * @param apActor The actor, or null once the game has freed it.
 * @param aGoneForEveryone True to release it as deleted for everybody (CancelServerAssignment).
 */
void CharacterService::StopTracking(const entt::entity aEntity, const uint32_t aFormId, Actor* apActor, const bool aGoneForEveryone) const noexcept
{
    CancelServerAssignment(aEntity, aFormId, apActor, aGoneForEveryone);

    m_world.remove<EarlyAnimationBufferComponent>(aEntity);

    if (m_world.all_of<FormIdComponent>(aEntity))
        m_world.remove<FormIdComponent>(aEntity);

    if (m_world.orphan(aEntity))
        m_world.destroy(aEntity);
}

/**
 * Hide this game's own actor behind another game's actor for the same quest alias (QuestTwins), as a ghost.
 * Only one this game runs, or has not announced: one waiting for its server id is taken at a later check, and one another game runs is that game's.
 *
 * @param acGiveWay The actor and its twin.
 */
void CharacterService::GiveWayToQuestTwin(const QuestTwins::GiveWay& acGiveWay) const noexcept
{
    Actor* pOwn = Cast<Actor>(TESForm::GetById(acGiveWay.OwnFormId));
    if (!pOwn)
        return;
    const auto view = m_world.view<FormIdComponent>();
    const auto cEntity = Utils::FindByFormId(view, acGiveWay.OwnFormId);
    if (cEntity && !m_world.all_of<LocalComponent>(*cEntity))
        return;

    CopyRegistry::SetStandIn(acGiveWay.OwnFormId, acGiveWay.TwinFormId);
    // Only a loaded one now, as StandInForForeignCreature; one not loaded is hidden once it loads (ProcessNewEntity).
    if (pOwn->GetNiNode() && !pOwn->IsDeleted() && !pOwn->IsStillLoading())
        HideGhost(pOwn);
    if (cEntity)
        StopTracking(*cEntity, acGiveWay.OwnFormId, pOwn, true);
    QuestTwins::NoteGaveWay(acGiveWay);

    spdlog::info("QuestTwins: actor {:X} of this game gives way to {:X} (server id {:X}), the party leader's for the same quest alias; it is hidden here", acGiveWay.OwnFormId,
                 acGiveWay.TwinFormId, acGiveWay.TwinServerId);
}

/**
 * Every two seconds: this game's own actors that give way to the party leader's for the same quest alias,
 * and those hidden before that come back because the party or its leader changed.
 */
void CharacterService::RunQuestTwins() const noexcept
{
    constexpr auto cEvery = std::chrono::seconds(2);
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + cEvery;

    const QuestTwins::Changes cChanges = QuestTwins::FindChanges(m_world);
    for (const auto& giveWay : cChanges.GiveWays)
        GiveWayToQuestTwin(giveWay);
    for (const uint32_t cOwnFormId : cChanges.TakeBacks)
    {
        CopyRegistry::ForgetGhost(cOwnFormId);
        EnableGhost(cOwnFormId);
        spdlog::info("QuestTwins: actor {:X} of this game no longer gives way (the party or its leader changed); shown again", cOwnFormId);
    }
}

/**
 * Make the copy for a character whose spawn waits for this game, from the spawn message it keeps.
 * A placed reference whose stand-in copy is gone gets a new stand-in.
 *
 * @param aEntity The character's entity, waiting for its 3D.
 * @return The copy, or null when it cannot be made yet; it is asked again every five seconds.
 */
Actor* CharacterService::CreateCharacterForEntity(entt::entity aEntity) const noexcept
{
    PerfCounterScope perfScope(PerfCounter::kActorSpawn);
    auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(aEntity);
    auto* pInterpolationComponent = m_world.try_get<InterpolationComponent>(aEntity);

    if (!pWaitingFor3D || !pInterpolationComponent)
    {
        spdlog::error(__FUNCTION__ ": could not find WaitingFor3D or InterpolationComponent");
        return nullptr;
    }

    auto& acMessage = pWaitingFor3D->SpawnRequest;

    Actor* pActor = nullptr;

    // Custom forms
    if (acMessage.FormId == GameId{})
    {
        TESNPC* pNpc = nullptr;

        if (acMessage.BaseId != GameId{})
        {
            pNpc = BaseForCopy(m_world, acMessage);

            if (!pNpc)
            {
                spdlog::error("Failed to retrieve NPC, it will not be spawned, possibly missing mod");
                return nullptr;
            }

            pNpc->Deserialize(acMessage.AppearanceBuffer, acMessage.ChangeFlags);
        }
        else
        {
            pNpc = TESNPC::Create(acMessage.AppearanceBuffer, acMessage.ChangeFlags);
            FaceGenSystem::Setup(m_world, aEntity, acMessage.FaceTints);
            LogPlayerCopyAppearance(acMessage, pNpc);
        }

        pActor = RememberOwnCopy(Actor::Create(pNpc));
        KeepLeveledSource(m_world, pActor, acMessage);
    }
    else
    {
        // A placed reference whose stand-in copy is gone: one made outside the loaded cells is deleted by the next grid shift.
        // This runs once the character is inside the loaded grid, so the new stand-in is made where it can stay.
        const uint32_t cRefId = m_world.GetModSystem().GetGameId(acMessage.FormId);
        TESNPC* pOwnerBase = nullptr;
        if (acMessage.LeveledNpcPickId != GameId{})
            pOwnerBase = Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.LeveledNpcPickId)));
        if (!pOwnerBase && acMessage.BaseId != GameId{})
            pOwnerBase = Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.BaseId)));

        const bool cFollowerCopy = acMessage.FollowerOfPlayerId && acMessage.FollowerOfPlayerId != m_transport.GetLocalPlayerId();
        // As the first copy of her was made: a pick with another name than her own base would rename her.
        if (cFollowerCopy)
            pOwnerBase = BaseForCopy(m_world, acMessage);

        if (pOwnerBase && cRefId != 0)
        {
            pActor = RememberOwnCopy(Actor::Create(pOwnerBase));
            if (pActor)
            {
                CopyRegistry::SetStandIn(cRefId, pActor->formID);
                if (cFollowerCopy)
                    pActor->GetExtension()->SetFollowerCopy(true);
                // Only a loaded one, as StandInForForeignCreature: disabling one the game is disposing of crashes.
                if (Actor* pLocal = Cast<Actor>(TESForm::GetById(cRefId)); pLocal && !pLocal->IsDisabled() && pLocal->GetNiNode() && !pLocal->IsDeleted() && !IsProcessExiting())
                    HideGhost(pLocal);
                spdlog::info("Stand-in: the copy for reference {:X} (server id {:X}) was gone; copy {:X} of the owner's {} ({:X}) stands in again, inside the loaded cells",
                             cRefId, m_world.get<RemoteComponent>(aEntity).Id, pActor->formID, pOwnerBase->fullName.value.AsAscii(), pOwnerBase->formID);
            }
        }
    }

    auto& remoteComponent = m_world.get<RemoteComponent>(aEntity);

    if (!pActor)
    {
        // Once per character: RunSpawnUpdates asks again every five seconds.
        static std::unordered_set<uint32_t> s_said;
        if (s_said.size() > 1024)
            s_said.clear();
        if (s_said.insert(remoteComponent.Id).second)
            spdlog::error(__FUNCTION__ ": could not spawn actor for remote server id {:X} ({}); asking again every 5 s", remoteComponent.Id,
                          acMessage.FormId != GameId{} ? "a placed reference whose copy is gone" : "no base to build it from");
        return nullptr;
    }

    SetUpCopyFromSpawn(m_world, aEntity, pActor, acMessage, pInterpolationComponent->Position);
    MatchOwnersLife(pActor, acMessage.IsDead);
    DeadAtOwner::Set(remoteComponent, pActor, acMessage.IsDead);

    spdlog::info("Spawned character for entity, server id: {:X}", remoteComponent.Id);

    return pActor;
}

ActorData CharacterService::BuildActorData(Actor* apActor) const noexcept
{
    ActorData actorData{};
    actorData.InitialActorValues = apActor->GetEssentialActorValues();
    actorData.InitialInventory = apActor->GetActorInventory();
    actorData.IsDead = apActor->IsDead();
    actorData.IsWeaponDrawn = apActor->actorState.IsWeaponFullyDrawn();
    // A revive this game saw or was told of goes with the character, so a body of it in a game joining later does not kill it (IsDeadAgainstOwner).
    actorData.RevivedSinceDeath = !actorData.IsDead && apActor->GetExtension() && apActor->GetExtension()->RevivedSinceDeath;

    return actorData;
}

void CharacterService::ApplyLeveledNpcPick(Actor* apActor, const GameId& acPickId, const Inventory* apOwnerEquipment) const noexcept
{
    if (acPickId == GameId{})
        return;

    // On VR: SetLeveledCreature is AE 20231 -> VR 0x1402b8f10, CreateTemplateActorBase is AE 14375 -> VR 0x19c0c0.
    // cmpayc/TiltedEvolutionVR derived the same CreateTemplateActorBase address (thiscall and fastcall match on x64).
    // GarbageCollector::Add is not called (it crashed); see LeveledNpcSystem::ApplyPick.

    TESNPC* pBase = Cast<TESNPC>(apActor->baseForm);
    if (!pBase)
        return;

    if (!LeveledNpcSystem::GetOriginalBase(apActor))
        {
        spdlog::warn("Leveled pick {:x}:{:x} received for actor {:X} without an original leveled base, keeping local base", acPickId.ModId, acPickId.BaseId, apActor->formID);
            return;
        }

    const uint32_t cPickId = World::Get().GetModSystem().GetGameId(acPickId);
    if (cPickId == 0)
    {
        spdlog::warn("Leveled NPC pick {:X}:{:X} not resolvable, possibly missing mod, keeping local pick", acPickId.ModId, acPickId.BaseId);
        return;
    }

    TESNPC* pPick = Cast<TESNPC>(TESForm::GetById(cPickId));
    if (!pPick)
    {
        spdlog::warn("Leveled NPC pick {:X} is not an NPC, keeping local pick", cPickId);
        return;
    }

    const TESNPC* pLocalPick = apActor->GetLeveledPick();
    const uint32_t localPickId = pLocalPick ? pLocalPick->formID : 0;
    if (m_ownerLeveledPicks.size() > 4096)
        m_ownerLeveledPicks.clear();
    m_ownerLeveledPicks[apActor->formID] = cPickId;

    // A body keeps the look it has: changing its pick disables and rebuilds it, so it would vanish from under a hand that takes it, and can come back standing.
    // Only a body with no pick yet has no look to keep.
    if (apActor->IsDead() && (apActor->GetNiNode() || !LeveledNpcSystem::IsLeveledNpcBase(pBase)) && m_pendingLeveledConforms.find(apActor->formID) == m_pendingLeveledConforms.end())
        return;

    // Even a pick matching the current base must supersede pending work.
    if (pBase->IsTemporary() && localPickId == cPickId && m_pendingLeveledConforms.find(apActor->formID) == m_pendingLeveledConforms.end())
    {
        spdlog::info("Leveled actor {:X} already matches owner's pick {:X}", apActor->formID, cPickId);
        return;
    }

    spdlog::info("Queued leveled NPC reconciliation for actor {:X}, base: {:X}, local pick: {:X}, owner's pick: {:X}",
        apActor->formID, pBase->formID, localPickId, cPickId);

    // Defer reference changes to the service update: cell attach may still own the actor here.
    // Queueing to the runner from a drained task would re-lock its drain mutex.
    // Preserve the stage when a newer pick arrives during a disable or rebuild.
    m_pendingLeveledConforms[apActor->formID] = cPickId;
    // The rebuild re-equips the creature's outfit, which a copy refuses, so the owner's weapons are put back after it.
    if (apOwnerEquipment)
        m_conformEquipment[apActor->formID] = *apOwnerEquipment;
}

// A copy rebuilt for the owner's pick loses its weapons: the game re-equips its outfit, and a copy refuses the game's own equips.
// The owner's hand items, kept when the rebuild was queued, are put back the way a player copy's are.
// Only when the owner's list holds a weapon, so an NPC whose server copy is older than its drawn weapon keeps what it has.
void CharacterService::RestoreConformedWeapons(Actor* apActor) noexcept
{
    const auto found = m_conformEquipment.find(apActor->formID);
    if (found == m_conformEquipment.end())
        return;
    const Inventory cEquipment = std::move(found->second);
    m_conformEquipment.erase(found);

    const ActorExtension* pExtension = apActor->GetExtension();
    if (!pExtension || !pExtension->IsRemote())
        return;

    auto& modSystem = m_world.GetModSystem();
    const bool cHasWeapon = std::any_of(cEquipment.Entries.begin(), cEquipment.Entries.end(),
                                        [&modSystem](const auto& acEntry)
                                        {
                                            const TESForm* pForm = acEntry.IsWorn() ? TESForm::GetById(modSystem.GetGameId(acEntry.BaseId)) : nullptr;
                                            return pForm && pForm->formType == FormType::Weapon;
                                        });
    if (!cHasWeapon)
        return;

    InventoryService::ApplyHandEquipment(apActor, cEquipment, true);
    const TESForm* pLeft = apActor->GetEquippedWeapon(0);
    const TESForm* pRight = apActor->GetEquippedWeapon(1);
    spdlog::info("Leveled copy {:X} rebuilt: the owner's weapons put back, now holding left {:X}, right {:X}", apActor->formID, pLeft ? pLeft->formID : 0,
                 pRight ? pRight->formID : 0);
}

void CharacterService::ProcessLeveledConforms() noexcept
{
    using ReconciliationStage = ActorExtension::ReconciliationStage;

    // Never touch references while the loading screen is up: the cell attach owns them, and changing them crashes the loader.
    if (GameScreens::IsLoading())
        return;

    // A pick that matched when it arrived can stop matching: the game re-rolls a leveled actor when it builds it.
    // So the owner's picks are checked again once a second.
    static std::chrono::steady_clock::time_point s_nextPickCheck;
    if (const auto cNow = std::chrono::steady_clock::now(); cNow >= s_nextPickCheck)
    {
        s_nextPickCheck = cNow + std::chrono::seconds(1);
        for (auto it = m_ownerLeveledPicks.begin(); it != m_ownerLeveledPicks.end();)
        {
            Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
            const ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
            if (!pActor || pActor->IsDeleted() || !pExtension || !pExtension->IsRemote())
            {
                it = m_ownerLeveledPicks.erase(it);
                continue;
            }
            const TESNPC* pLocalPick = pActor->GetLeveledPick();
            // A body keeps the look it has (ApplyLeveledNpcPick).
            if (pLocalPick && pLocalPick->formID != it->second && !pActor->IsDead() && m_pendingLeveledConforms.find(it->first) == m_pendingLeveledConforms.end())
            {
                // Twice at most per actor, or a reconciliation that never matches would rebuild the creature every second.
                static std::unordered_map<uint32_t, int> s_rerolls;
                if (s_rerolls.size() > 4096)
                    s_rerolls.clear();
                if (int& tries = s_rerolls[it->first]; tries < 2)
                {
                    ++tries;
                    spdlog::info("Leveled actor {:X} was rolled again by the game as {:X}; the owner's pick is {:X}, reconciling again ({} of 2)", it->first,
                                 pLocalPick->formID, it->second, tries);
                    m_pendingLeveledConforms[it->first] = it->second;
                }
            }
            ++it;
        }
    }

    if (m_pendingLeveledConforms.empty())
        return;

    for (auto it = m_pendingLeveledConforms.begin(); it != m_pendingLeveledConforms.end();)
    {
        const uint32_t cPickFormId = it->second;

        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        TESNPC* pPick = Cast<TESNPC>(TESForm::GetById(cPickFormId));
        if (!pActor || pActor->IsDeleted() || !pPick)
        {
            if (pActor)
                pActor->GetExtension()->Reconciliation = ReconciliationStage::None;

            it = m_pendingLeveledConforms.erase(it);
            continue;
        }

        auto& stage = pActor->GetExtension()->Reconciliation;
        if (stage == ReconciliationStage::WaitingFor3D)
        {
            const auto* pCell = pActor->GetParentCellEx();
            if (!pCell || !pCell->IsAttached())
            {
                spdlog::info("Abandoning leveled NPC reconciliation for actor {:X} because its cell is not attached, pick: {:X}, cell state: {}, disabled: {}",
                    it->first, cPickFormId, pCell ? static_cast<int>(pCell->cellState) : -1, pActor->IsDisabled());
                stage = ReconciliationStage::None;
                it = m_pendingLeveledConforms.erase(it);
                continue;
            }

            if (pActor->IsDisabled() || !pActor->GetNiNode())
            {
                ++it;
                continue;
            }

            if (pActor->baseForm && pActor->baseForm->IsTemporary() && pActor->GetLeveledPick() == pPick)
            {
                spdlog::info("Completed leveled NPC reconciliation for actor {:X}, base: {:X}, pick: {:X}", it->first, pActor->baseForm->formID, cPickFormId);
                RestoreConformedWeapons(pActor);
                stage = ReconciliationStage::None;
                it = m_pendingLeveledConforms.erase(it);
                continue;
            }

            // A newer pick arrived during the rebuild; start its disable now.
            stage = ReconciliationStage::None;
        }

        if (stage == ReconciliationStage::WaitingForDisable)
        {
            if (!pActor->IsDisabled() || pActor->GetNiNode())
            {
                spdlog::debug("Waiting for leveled actor {:X} to finish disabling before applying pick {:X}, disabled: {}, has 3D: {}",
                    it->first, cPickFormId, pActor->IsDisabled(), pActor->GetNiNode() != nullptr);
                ++it;
                continue;
            }

            if (!LeveledNpcSystem::ApplyPick(pActor, pPick))
            {
                spdlog::warn("Could not rebuild leveled actor {:X} from its original base and pick {:X}, keeping local base", it->first, cPickFormId);
            pActor->EnableImpl();
                stage = ReconciliationStage::None;
                it = m_pendingLeveledConforms.erase(it);
                continue;
            }

            // Recompute the graph descriptor after changing picks; stale variable indices can cause out-of-bounds writes.
            pActor->GetExtension()->GraphDescriptorHash = 0;

            // A copy of ours is known by its base too (see ClaimCopyId), and the rebuild gave it a new one.
            // Left on the old base, the copy counted as gone: a second copy was made and this one was announced as this game's own actor.
            auto remoteView = m_world.view<RemoteComponent>();
            for (const auto cEntity : remoteView)
            {
                auto& remoteComponent = remoteView.get<RemoteComponent>(cEntity);
                if (remoteComponent.CachedRefId == pActor->formID && remoteComponent.CachedBaseId != 0)
                    remoteComponent.CachedBaseId = pActor->baseForm->formID;
            }

            // Enable can return before the rebuilt 3D is available to discovery.
            stage = ReconciliationStage::WaitingFor3D;
            pActor->EnableImpl();
            spdlog::info("Re-enabled conformed leveled actor {:X}, base: {:X}, pick: {:X}, waiting for 3D",
                it->first, pActor->baseForm->formID, cPickFormId);
            ++it;
            continue;
        }

        if (!pActor->loadedState && !LeveledNpcSystem::IsLeveledNpcBase(Cast<TESNPC>(pActor->baseForm)))
        {
            // Wait for distant actors to load 3D; newer picks replace pending work and disconnects clear it.
            // Unresolved shells bypass this wait because they need a pick before they can load a model.
            ++it;
            continue;
        }

        // Disable() is asynchronous: it only queues a request to disable this actor.
        // Wait for the disabled flag and old 3D removal before changing the base.
        pActor->Disable();
        stage = ReconciliationStage::WaitingForDisable;
        ++it;
    }
}

static bool SendsBonesToOwner(Actor* apActor, const InterpolationComponent& acInterpolation) noexcept;

void CharacterService::RunLocalUpdates() const noexcept
{
    // The local player is sent at ~30 Hz for smooth VR head and hand movement, mounts and actors in combat too, other actors at 10 Hz.
    // Actions of every actor go at each send.
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    static std::chrono::steady_clock::time_point lastFullSendTimePoint;
    constexpr auto cDelayBetweenPlayerSnapshots = 33ms;
    constexpr auto cDelayBetweenSnapshots = 100ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenPlayerSnapshots)
        return;

    // Logs how long this client was silent, with the open menus, when it starts sending again.
    // The server drops a silent client and hands its actors away, so the cause of a gap is worth knowing.
    if (lastSendTimePoint.time_since_epoch().count() != 0)
    {
        const auto silence = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastSendTimePoint).count();
        if (silence >= 250)
        {
            UI* pUI = UI::Get();
            std::string menus;
            if (pUI)
            {
                for (IMenu* pMenu : pUI->menuStack)
                {
                    if (!pMenu)
                        continue;
                    if (BSFixedString* pName = pUI->LookupMenuNameByInstance(pMenu))
                        menus += fmt::format("{}{}", menus.empty() ? "" : ", ", pName->AsAscii());
                }
            }
            spdlog::log(silence >= 1000 ? spdlog::level::warn : spdlog::level::info,
                        "Silence: sent nothing for {} ms; menus [{}]. The server drops a client that stops talking, and a drop hands its actors away.", silence,
                        menus.empty() ? "none" : menus);
        }
    }

    lastSendTimePoint = now;

#ifdef SKYRIMVR
    // The arrow on the string is an animation attachment the other side never gets, so it is sent from the attack state.
    // Each attack state change is logged (session-report.py reads it).
    if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
    {
        static uint32_t s_lastAttackState = 0xFFFFFFFFu;
        const uint32_t attackState = pPlayer->actorState.AttackState();
        if (attackState != s_lastAttackState)
        {
            s_lastAttackState = attackState;
            spdlog::info("VRArchery: local attack state {} (8 bow draw, 9 arrow on the string, 10 drawn, 11 releasing, 12 released), weapon drawn {}", attackState,
                         pPlayer->actorState.IsWeaponDrawn());
        }

        // Measurement: whether the heading sent for this player follows the headset or the body.
        VRBodySync::NoteHeading(pPlayer);

        // Sent to the others when the arrow goes on and comes off, so their copy of this player shows it.
        static bool s_nockedSent = false;
        // Nocked from state 9 (the arrow on the string, pulled or not) until the bow is shot or put away (0).
        // A VR draw goes 8, 9, 10 (pulled), and back to 9 and 8 while it still sits on the string, so 8 keeps it.
        const bool cNocked = attackState >= 9 || (s_nockedSent && attackState >= 8);
        // Before that, an arrow held in the hand: taken from the quiver, or ready after a shot.
        // Sent when it comes and goes, and again when the hand holds it differently (at most once a second).
        const VRBodySync::ArrowHold cHold = !cNocked && pPlayer->actorState.IsWeaponDrawn() ? VRBodySync::LocalArrowHold() : VRBodySync::ArrowHold{};
        static VRBodySync::ArrowHold s_holdSent{};
        static std::chrono::steady_clock::time_point s_holdSentAt{};
        // A dot product of the two rotations under 0.996 is a turn of more than about 10 degrees.
        const bool cHoldMoved = cHold.InHand && s_holdSent.InHand && now - s_holdSentAt >= 1s &&
                                (cHold.Side != s_holdSent.Side || glm::distance(cHold.Offset, s_holdSent.Offset) > 3.f ||
                                 std::abs(glm::dot(cHold.Rotation, s_holdSent.Rotation)) < 0.996f);
        if ((cNocked != s_nockedSent || cHold.InHand != s_holdSent.InHand || cHoldMoved) && m_transport.IsConnected())
        {
            ArrowNockedRequest request{};
            request.Nocked = cNocked;
            request.InHand = cHold.InHand;
            request.HandSide = cHold.Side;
            request.HandOffset = cHold.Offset;
            request.HandRotation = cHold.Rotation;
            if (m_transport.Send(request))
            {
                s_nockedSent = cNocked;
                s_holdSent = cHold;
                s_holdSentAt = now;
                spdlog::info("ArrowNocked: sent this player's arrow {}{}", cNocked ? "on the string" : cHold.InHand ? "in the hand" : "gone",
                             cHold.InHand ? fmt::format(" ({} hand, its head at ({:.0f}) in the hand bone's space)", cHold.Side ? "right" : "left", cHold.Offset)
                                          : std::string());
            }
        }
    }
#endif

    const bool fullSnapshot = now - lastFullSendTimePoint >= cDelayBetweenSnapshots;
    if (fullSnapshot)
        lastFullSendTimePoint = now;

    // Actions go reliably in their own message, since a lost one would leave the copy out of step until the next.
    // They go first: the movement after them can then come in any order.
    RequestActionEvents actionsMessage;

    // Who moves this time: the player, mounts, actors in combat and an NPC in this player's hands at each send, the others ten times a second.
    // A held NPC goes at each send so that the others see the hand's pull as smoothly as the hand itself.
    struct Mover
    {
        uint32_t ServerId;
        Actor* pActor;
    };
    Vector<Mover> movers;

    auto animatedLocalView = m_world.view<LocalComponent, LocalAnimationComponent, FormIdComponent>();

    for (auto entity : animatedLocalView)
    {
        auto& localComponent = animatedLocalView.get<LocalComponent>(entity);
        auto& animationComponent = animatedLocalView.get<LocalAnimationComponent>(entity);
        auto& formIdComponent = animatedLocalView.get<FormIdComponent>(entity);

        Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor)
            continue;

        AnimationSystem::SerializeActions(actionsMessage, localComponent, animationComponent);

        if (!fullSnapshot && formIdComponent.Id != 0x14 && !pActor->IsMount() && !pActor->IsInCombat() &&
            !VRBodySync::WasHeldByThisPlayerWithin(formIdComponent.Id, VRBodySync::cHeldPoseAfter))
            continue;

        // The player first: the first message of a frame starts a packet, and each one after may fall across two.
        if (formIdComponent.Id == 0x14)
            movers.insert(movers.begin(), Mover{localComponent.Id, pActor});
        else
            movers.push_back(Mover{localComponent.Id, pActor});
    }

#ifdef SKYRIMVR
    // Another game's NPC in this player's hand that stays with that game: its bones go from here, and the server passes them on (RelayHeldBones).
    const auto copyView = m_world.view<RemoteComponent, InterpolationComponent, FormIdComponent>();
    for (const auto cEntity : copyView)
    {
        const uint32_t cFormId = copyView.get<FormIdComponent>(cEntity).Id;
        if (!VRBodySync::WasHeldByThisPlayerWithin(cFormId, VRBodySync::cHeldPoseAfter))
            continue;
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId)); pActor && SendsBonesToOwner(pActor, copyView.get<InterpolationComponent>(cEntity)))
            movers.push_back(Mover{copyView.get<RemoteComponent>(cEntity).Id, pActor});
    }
#endif

    if (!actionsMessage.Actions.empty())
        m_transport.Send(actionsMessage);

    // Movement goes unreliably: a lost message is not sent again, and the next one replaces it.
    // Each message is kept within one network packet's size, so a lost packet costs only the actors it carried.
    // A player's VR pose fills much of a packet, so messages are cut by size rather than by number of actors.
    TiltedPhoques::Buffer scratch(1 << 14);
    MovementPacker<ClientReferencesMoveRequest> packer(m_transport.GetClock().GetCurrentTick(), scratch);

    // Measurement: how big the movement messages are, once a minute.
    static uint32_t s_movementMessages = 0;
    static size_t s_largestBits = 0;
    static uint32_t s_oversized = 0;
    static std::chrono::steady_clock::time_point s_nextSizeSaid = now + 60s;
    const auto sendMovement = [&](const ClientReferencesMoveRequest& acMessage, const TiltedPhoques::EPacketFlags aFlags)
    {
        const size_t cBits = MovementPacker<ClientReferencesMoveRequest>::WrittenBits(scratch, acMessage);
        if (m_transport.Send(acMessage, aFlags))
        {
            ++s_movementMessages;
            s_largestBits = std::max(s_largestBits, cBits);
            if (cBits > MovementPacker<ClientReferencesMoveRequest>::kMaxBits)
                ++s_oversized;
        }
    };

    ClientReferencesMoveRequest full;
    for (const auto& [cServerId, pActor] : movers)
    {
        if (pActor->formID != 0x14)
            NoteDownedTravel(pActor->formID);

        ReferenceUpdate update;
        AnimationSystem::SerializeMovement(m_world, pActor, update);

        const size_t cEntryBits = packer.EntryBits(cServerId, update);
        if (packer.Add(cServerId, std::move(update), cEntryBits, full))
            sendMovement(full, TiltedPhoques::kUnreliable);
    }

    // The last movement message goes out at once, and everything queued before it this frame with it.
    // An empty one still goes ten times a second: the server hands the actors of a silent player away.
    if (fullSnapshot || !packer.Empty())
        sendMovement(packer.Current(), TiltedPhoques::kUnreliableNoNagle);

    if (now >= s_nextSizeSaid)
    {
        s_nextSizeSaid = now + 60s;
        if (s_movementMessages > 0)
            spdlog::info("MovementSend: {} movement messages in the last minute, the largest {} bytes, {} over {} bytes (one actor alone)", s_movementMessages,
                         (s_largestBits + 7) / 8, s_oversized, MovementPacker<ClientReferencesMoveRequest>::kMaxBits / 8);
        s_movementMessages = 0;
        s_largestBits = 0;
        s_oversized = 0;
    }
}

// Shows the other player's name and health above their head on the game's world-space meter (WSEnemyMeters).
// There is only one meter, so the game's own fresh target wins it.
// Otherwise the other player's bar shows when you look at them, or whenever they are hurt.
void CharacterService::RunEnemyMeterUpdates() noexcept
{
#ifdef SKYRIMVR
    constexpr float cRange = 3000.f;      // about 40 m
    constexpr float cAcquireAngle = 18.f; // degrees off the centre of your gaze to bring the bar up
    constexpr float cHoldAngle = 32.f;    // wider once it is up, so a glance aside does not drop it
    constexpr float cHurtFraction = 0.6f; // below this, show them wherever you are looking
    constexpr float cBlindRange = 1500.f; // fallback when the headset node cannot be read

    static std::chrono::steady_clock::time_point s_next;
    static uint32_t s_shownHandle = 0;
    const auto now = std::chrono::steady_clock::now();
    if (now < s_next)
        return;
    s_next = now + 250ms; // the meter fades if it is not told again, so this is a refresh as much as a decision

    const auto clear = [&]()
    {
        if (s_shownHandle)
        {
            UI::SetEnemyMeterTarget(0, 0);
            s_shownHandle = 0;
        }
    };

    if (!m_transport.IsConnected())
    {
        clear();
        return;
    }
    // The game pointed the meter at its own target (a hit on an enemy): leave it alone, but only briefly.
    // The game re-points it on every hit, so a long hold-off would hide the other player's bar for a whole fight.
    if (now - UI::LastGameEnemyMeterTargetAt() < 2s)
    {
        s_shownHandle = 0;
        return;
    }
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    Actor* pBest = nullptr;
    float bestScore = 0.f;

    auto view = m_world.view<PlayerComponent, FormIdComponent, RemoteComponent>();
    for (auto entity : view)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor || !pActor->GetNiNode() || pActor->actorState.IsDeadOrDying())
            continue;

        const float dx = pActor->position.x - pPlayer->position.x;
        const float dy = pActor->position.y - pPlayer->position.y;
        const float dz = pActor->position.z - pPlayer->position.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (distance > cRange)
            continue;

        NiPoint3 chest = pActor->position;
        chest.z += 100.f; // the head and chest, not the feet: that is what you look at
        const float angle = VRBodySync::HeadsetAngleTo(chest);

        const uint32_t handle = pActor->GetHandle().handle.iBits;
        const bool held = handle != 0 && handle == s_shownHandle;
        const bool looking = angle < 0.f ? distance < cBlindRange : angle <= (held ? cHoldAngle : cAcquireAngle);

        const float maxHealth = pActor->GetActorPermanentValue(ActorValueInfo::kHealth);
        const float fraction = maxHealth > 0.f ? pActor->GetActorValue(ActorValueInfo::kHealth) / maxHealth : 1.f;
        const bool hurt = fraction < cHurtFraction;

        if (!looking && !hurt)
            continue;

        // Looking at someone beats a scratch across the room; the worse they are hurt, the more it counts.
        const float score = (looking ? 100.f - std::max(angle, 0.f) : 0.f) + (hurt ? (1.f - fraction) * 60.f : 0.f);
        if (score > bestScore)
        {
            bestScore = score;
            pBest = pActor;
        }
    }

    if (!pBest)
    {
        clear();
        return;
    }
    const uint32_t handle = pBest->GetHandle().handle.iBits;
    if (!handle)
        return;
    UI::SetEnemyMeterTarget(handle, pBest->GetLevel());
    s_shownHandle = handle;
#endif
}

#ifdef SKYRIMVR
// Every 10 s, counts actors still flagged remote that have no RemoteComponent, and warns if there are any.
// HookActorProcess suppresses the AI of anything flagged remote, and nothing would clear the flag on such an actor.
void CharacterService::RunOrphanedRemoteDiag() noexcept
{
#ifdef SKYRIMVR
    static std::chrono::steady_clock::time_point s_next;
    const auto now = std::chrono::steady_clock::now();
    if (now < s_next)
        return;
    s_next = now + 10s;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    uint32_t orphans = 0;
    uint32_t firstId = 0;
    const char* pFirstName = "?";

    auto view = m_world.view<FormIdComponent>();
    for (auto entity : view)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor)
            continue;

        const ActorExtension* pExtension = pActor->GetExtension();
        if (!pExtension || !pExtension->IsRemote())
            continue;

        // Flagged remote with nothing to say it should be.
        if (m_world.all_of<RemoteComponent>(entity))
            continue;

        ++orphans;
        if (!firstId)
        {
            firstId = pActor->formID;
            if (const TESNPC* pBase = Cast<TESNPC>(pActor->baseForm))
                pFirstName = pBase->fullName.value.AsAscii();
        }
    }

    if (orphans)
        spdlog::warn("OrphanDiag: {} actors are still flagged remote with no remote component; first is {:X} ({}). Their AI is being suppressed and nothing is left to turn it back on.", orphans,
                     firstId, pFirstName);
#endif
}

// Runs every frame, because a haptic pulse that arrives late does not feel like contact.
// The cost is one form lookup and a distance test per tracked actor; anything beyond arm's reach is skipped early.
void CharacterService::RunWeaponTouch() noexcept
{
#ifdef SKYRIMVR
    VRBodySync::BeginWeaponTouch();

    auto view = m_world.view<FormIdComponent>();
    for (auto entity : view)
        VRBodySync::ConsiderForWeaponTouch(Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id)));

    VRBodySync::EndWeaponTouch();
#endif
}

// Clears invisibility on remote player copies.
// TEMPORARY: also logs a CopyDiag line per copy, for copies that can be hit but not seen (session-report.py reads it).
void CharacterService::RunRemotePlayerDiag() noexcept
{
    static std::chrono::steady_clock::time_point s_next;
    const auto now = std::chrono::steady_clock::now();
    if (now < s_next)
        return;
    // Every 2 s: the corrective pass is cheap; the expensive measuring below has its own timer.
    s_next = now + 2s;
    if (!m_transport.IsConnected())
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;
    static std::chrono::steady_clock::time_point s_nextBody;
    bool measured = false;
    auto view = m_world.view<PlayerComponent, FormIdComponent, RemoteComponent>();
    for (auto entity : view)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor)
            continue;
        const float dx = pActor->position.x - pPlayer->position.x;
        const float dy = pActor->position.y - pPlayer->position.y;
        const float dz = pActor->position.z - pPlayer->position.z;
        // Whatever made the copy invisible (a synced value, a magic effect it ran), it is cleared here and logged.
        const float invisibility = pActor->GetActorValue(ActorValueInfo::kInvisibility);
        if (invisibility != 0.f)
        {
            spdlog::info("Remote player {:X} copy was invisible ({:.2f}); cleared", pActor->formID, invisibility);
            pActor->SetActorValue(ActorValueInfo::kInvisibility, 0.f);
        }

        // The node's fade (+0x158) is not forced: a copy beyond the fade distance is correctly faded out by the game.

        // The CopyDiag line costs 20 to 30 ms, because DescribeBody walks and measures the whole skeleton.
        // So each copy is measured once when first seen, and after that every five minutes.
        static std::unordered_set<uint32_t> s_measuredOnce;
        if (s_measuredOnce.size() > 256)
            s_measuredOnce.clear();
        const bool cFirstSight = s_measuredOnce.insert(pActor->formID).second;
        if (!cFirstSight && now < s_nextBody)
            continue;

        spdlog::info("CopyDiag: player copy {:X} '{}' {:.0f} units away, dz {:.0f}, form flags {:X}, health {:.0f}, dead {}, bleedout {}, state1 {:X}, invisibility {:.2f}, {}", pActor->formID,
                     pActor->baseForm ? Cast<TESNPC>(pActor->baseForm)->fullName.value.AsAscii() : "?", std::sqrt(dx * dx + dy * dy + dz * dz), dz, pActor->flags,
                     pActor->GetActorValue(24), pActor->IsDead(), pActor->actorState.IsBleedingOut(), pActor->actorState.flags1, invisibility, VRBodySync::DescribeBody(pActor));
        measured = true;
    }

    if (measured)
        s_nextBody = now + 5min;
}
#else
void CharacterService::RunRemotePlayerDiag() noexcept {}
void CharacterService::RunOrphanedRemoteDiag() noexcept {}
void CharacterService::RunWeaponTouch() noexcept {}
#endif

#ifdef SKYRIMVR
/**
 * Take the health off the dead bodies near the player, and lay down one that has stood still over two looks.
 * A dead body with health gets back up, and stands with no ragdoll while the game still lets a player search it; a save keeps it so.
 * A body a spell is raising is left alone: it counts as dead for its first moments, with the health the spell gave it back.
 * From the start of a frame on the main thread: no job is rebuilding a body then.
 */
void CharacterService::LayDownStandingBodies() noexcept
{
    constexpr float cStandingHeight = 50.f; // a pelvis over the feet: about 60 standing, up to 43 lying on a slope
    constexpr float cStillDistance = 3.f;
    constexpr float cNearPlayer = 4096.f;
    constexpr uint32_t cBodiesAtATime = 24;
    constexpr uint32_t cTries = 3;

    static std::chrono::steady_clock::time_point s_nextLook{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_nextLook)
        return;
    s_nextLook = cNow + std::chrono::seconds(2);

    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    struct Standing
    {
        glm::vec3 Pelvis{};
        uint32_t Tries = 0;
    };
    static TiltedPhoques::Map<uint32_t, Standing> s_standing;
    if (s_standing.size() > 256)
        s_standing.clear();

    // Bodies past the limit are looked at on the next round.
    static uint32_t s_skip = 0;
    uint32_t seen = 0;
    uint32_t looked = 0;
    for (const auto cEntity : m_world.view<FormIdComponent>())
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(m_world.get<FormIdComponent>(cEntity).Id));
        if (!pActor || pActor == pPlayer || !pActor->GetNiNode())
            continue;
        if (glm::distance(glm::vec3(pActor->position), glm::vec3(pPlayer->position)) > cNearPlayer || !pActor->IsDead() || pActor->IsBeingRaised())
            continue;
        if (seen++ < s_skip)
            continue;
        if (++looked > cBodiesAtATime)
            break;

        if (const float cHealth = pActor->GetActorValue(ActorValueInfo::kHealth); cHealth > 0.f)
        {
            spdlog::info("BodyStand: dead {:X} had {:.0f} health; taken", pActor->formID, cHealth);
            pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 0.f);
        }

        float height = 0.f;
        glm::vec3 pelvis{};
        if (!VRBodySync::BodyPelvisHeight(pActor, height, pelvis))
            continue;

        auto found = s_standing.find(pActor->formID);
        if (height < cStandingHeight)
        {
            if (found != s_standing.end())
            {
                if (found->second.Tries > 0)
                    spdlog::info("BodyStand: dead {:X} lies now, its pelvis {:.0f} over its feet, after {} tries", pActor->formID, height, std::min(found->second.Tries, cTries));
                s_standing.erase(found);
            }
            continue;
        }
        if (found == s_standing.end())
        {
            s_standing[pActor->formID].Pelvis = pelvis;
            continue;
        }
        Standing& standing = s_standing[pActor->formID];
        const bool cStill = glm::distance(pelvis, standing.Pelvis) < cStillDistance;
        standing.Pelvis = pelvis;
        if (!cStill || standing.Tries > cTries)
            continue;

        ++standing.Tries;
        if (standing.Tries > cTries)
        {
            spdlog::warn("BodyStand: dead {:X} still stands after {} tries, its pelvis {:.0f} over its feet; left so", pActor->formID, cTries, height);
            continue;
        }
        const auto* pNpc = Cast<TESNPC>(pActor->baseForm);
        LayDownBody(pActor);
        spdlog::info("BodyStand: dead {:X} ({}) stands, its pelvis {:.0f} over its feet, with no ragdoll; laid down (try {})", pActor->formID,
                     pNpc ? pNpc->fullName.value.AsAscii() : "?", height, standing.Tries);
    }
    s_skip = looked > cBodiesAtATime ? seen - 1 : 0;
}
#endif

/**
 * Find why a living NPC in this player's hand stays with the game that runs it.
 *
 * @param apActor The NPC, another game's.
 * @param acInterpolation Its playback of its owner's reports, with the bones its owner sends.
 * @return The reason, for the log line; null when it may be asked for.
 */
static const char* WhyHeldNpcStaysWithOwner(Actor* apActor, const InterpolationComponent& acInterpolation) noexcept
{
    if (acInterpolation.InterpolatedVRPose.HasData)
        return "its owner sends its bones, as a hand moves it there too";
    if (apActor->IsTemporary())
        return "the server leaves a temporary actor with its owner while it lives";
    if (apActor->IsMount())
        return "a mount goes with its rider";
    // Taken over on a ride, it loses its seat and a cart horse stops, as for the leader's claim.
    if (RideAtOwner(apActor, &acInterpolation, false) != RiderClaimRule::Ride::None)
        return "it rides, or draws a cart, in its owner's game, which a takeover would end";
    // Taken over in its seat or bed, an NPC can lose it to this game's AI, or be sent the furniture's exit (Takeover::NoteGainedInFurniture).
    if (apActor->actorState.SitSleepState() != RiderClaimRule::kOnItsFeet || Takeover::SitsByGraphAlone(apActor))
        return "it sits or lies in furniture, which a takeover could make it leave";
    return nullptr;
}

// The living NPCs of other games that this player's hands hold or just let go of, by form id; kept up to date by AskForHeldNpc.
static std::unordered_map<uint32_t, HeldClaimRule::Hold> s_heldNpcs;

/**
 * Check whether this game sends the bones of another game's NPC that this player holds or just let go of, as the NPC stays with that game.
 * One its owner's hand moves too is left to its owner's bones, and one this game may ask for is shown once it has it (AskForHeldNpc).
 * One with no humanoid skeleton has no bones to send.
 *
 * @param apActor The NPC, another game's, in this player's hand.
 * @param acInterpolation Its playback of its owner's reports, with the bones its owner sends.
 * @return True when its bones go from here.
 */
static bool SendsBonesToOwner(Actor* apActor, const InterpolationComponent& acInterpolation) noexcept
{
    const auto& state = apActor->actorState;
    if (apActor->GetExtension()->IsRemotePlayer() || state.IsDeadOrDying() || state.IsBleedingOut() || state.IsInKnockRagdoll() || acInterpolation.InterpolatedVRPose.HasData)
        return false;
    const auto it = s_heldNpcs.find(apActor->formID);
    return it != s_heldNpcs.end() && HeldClaimRule::StaysWithOwner(it->second, std::chrono::steady_clock::now()) && VRBodySync::HasHumanoidSkeleton(apActor);
}

/**
 * Ask for a living NPC another game runs once one of this player's HIGGS hands has held it for a moment, as a body in a hand is asked for.
 * Only the game that runs an NPC sends its movement, so the others see what the hand does to it once this game runs it.
 * Once per hold, and not while it stays with its owner (WhyHeldNpcStaysWithOwner): one that gets up from its chair in the hand is asked for a while after (HeldClaimRule).
 *
 * @param aEntity The NPC's entity.
 * @param apActor The NPC.
 * @param acRemote Its remote component.
 * @param acInterpolation Its playback of its owner's reports, with the bones its owner sends.
 */
void CharacterService::AskForHeldNpc(const entt::entity aEntity, Actor* apActor, const RemoteComponent& acRemote, const InterpolationComponent& acInterpolation) const noexcept
{
    const auto cHeldFor = VRBodySync::HeldByThisPlayerFor(apActor->formID);
    if (cHeldFor == 0ms)
    {
        const auto it = s_heldNpcs.find(apActor->formID);
        if (it == s_heldNpcs.end())
            return;
        // Its bones still go to its owner for a moment after the hand let go (SendsBonesToOwner).
        if (VRBodySync::WasHeldByThisPlayerWithin(apActor->formID, VRBodySync::cHeldPoseAfter))
            HeldClaimRule::EndHold(it->second);
        else
            s_heldNpcs.erase(it);
        return;
    }
    if (apActor->IsDead())
        return;

    const char* pStaysBecause = WhyHeldNpcStaysWithOwner(apActor, acInterpolation);
    const HeldClaimRule::Step cStep = HeldClaimRule::NextStep(s_heldNpcs[apActor->formID], std::chrono::steady_clock::now(), cHeldFor, pStaysBecause != nullptr);
    if (cStep == HeldClaimRule::Step::SayItStays)
        spdlog::info("HeldActor: NPC {:X} (server id {:X}) is held here, but {}; left to its owner, {}", apActor->formID, acRemote.Id, pStaysBecause,
                     SendsBonesToOwner(apActor, acInterpolation) ? "which is sent its bones" : "and only this player sees the hold");
    if (cStep != HeldClaimRule::Step::Ask)
        return;
    spdlog::info("HeldActor: NPC {:X} (server id {:X}) is held here; asking for it, so that this side sends {}", apActor->formID, acRemote.Id,
                 VRBodySync::HasHumanoidSkeleton(apActor) ? "its bones" : "where it is, not how it is bent, as it has no humanoid skeleton");
    if (!RequestOwnership(apActor->formID, acRemote.Id, aEntity, ClaimReason::Held))
        spdlog::info("HeldActor: NPC {:X}: not asked after all (ownership epoch {} known here)", apActor->formID, acRemote.OwnershipEpoch);
}

/**
 * Run the copies of other games' characters: their places, actions and faces, and the 3D step of the ones whose 3D just came.
 * The 3D step gives a copy its inventory, factions and life as in its owner's game, and clears its wait for that step (ActorExtension::AwaitingFirst3D).
 */
void CharacterService::RunRemoteUpdates() noexcept
{
    // Each actor plays at its own delay, from how its updates arrive (InterpolationSystem, PlaybackClock).
    // The same tick drives the reference, its skeleton and its replayed actions, so a fast-moving body stays on its reference.
    const double cNow = m_transport.GetLastPollTime();
    // For an actor with no update yet: the fixed delay used before the playback clock.
    constexpr uint64_t cFallbackDelay = 225;
    const uint64_t nowTick = m_transport.GetClock().GetCurrentTick();
    const uint64_t fallbackTick = nowTick > cFallbackDelay ? nowTick - cFallbackDelay : 0;

    // Interpolation has to keep running even if the actor is not in view, otherwise we will never know if we need to spawn it
    auto interpolatedEntities = m_world.view<RemoteComponent, InterpolationComponent>();

    for (auto entity : interpolatedEntities)
    {
        auto* pFormIdComponent = m_world.try_get<FormIdComponent>(entity);
        auto& interpolationComponent = interpolatedEntities.get<InterpolationComponent>(entity);

        Actor* pActor = nullptr;
        if (pFormIdComponent)
        {
            auto* pForm = TESForm::GetById(pFormIdComponent->Id);
            pActor = Cast<Actor>(pForm);
        }

        const auto* pAnimation = m_world.try_get<RemoteAnimationComponent>(entity);
        InterpolationSystem::Update(pActor, interpolationComponent, cNow, interpolatedEntities.get<RemoteComponent>(entity).DeadAtOwner, pAnimation ? pAnimation->LastRanAction.Tick : 0);

#ifdef SKYRIMVR
        // Cheap: it returns at once unless this is a dead body within arm's reach.
        // A body another player owns that is being moved here is asked for, since only the owner sends a body's motion.
        if (VRBodySync::IsRemoteBodyGrabbedHere(pActor, interpolationComponent.Position) && pFormIdComponent)
        {
            const auto& remoteComponent = interpolatedEntities.get<RemoteComponent>(entity);
            spdlog::info("Body {:X} (server id {:X}) is being moved here; asking for it, so that this side sends it", pFormIdComponent->Id, remoteComponent.Id);
            if (!RequestOwnership(pFormIdComponent->Id, remoteComponent.Id, entity))
                spdlog::info("Body {:X}: not asked after all (ownership epoch {} known here)", pFormIdComponent->Id, remoteComponent.OwnershipEpoch);
        }
        // A living NPC in one of this player's hands is asked for too, for the same reason.
        if (pActor && pFormIdComponent)
            AskForHeldNpc(entity, pActor, interpolatedEntities.get<RemoteComponent>(entity), interpolationComponent);
#endif
    }

#ifdef SKYRIMVR
    HeldElsewhere::ShowHolds();
#endif

    auto animatedView = m_world.view<RemoteComponent, RemoteAnimationComponent, FormIdComponent>();

    for (auto entity : animatedView)
    {
        auto& animationComponent = animatedView.get<RemoteAnimationComponent>(entity);
        auto& formIdComponent = animatedView.get<FormIdComponent>(entity);

        auto* pForm = TESForm::GetById(formIdComponent.Id);
        auto* pActor = Cast<Actor>(pForm);
        if (!pActor)
            continue;

        const auto* pInterpolation = m_world.try_get<InterpolationComponent>(entity);
        const uint64_t cActorTick = pInterpolation ? InterpolationSystem::GetPlaybackTick(*pInterpolation) : 0;
        AnimationSystem::Update(m_world, pActor, animationComponent, cActorTick ? cActorTick : fallbackTick);
    }

    auto facegenView = m_world.view<FormIdComponent, FaceGenComponent>();

    for (auto entity : facegenView)
    {
        auto& formIdComponent = facegenView.get<FormIdComponent>(entity);
        auto& faceGenComponent = facegenView.get<FaceGenComponent>(entity);

        const auto* pForm = TESForm::GetById(formIdComponent.Id);
        auto* pActor = Cast<Actor>(pForm);
        if (!pActor)
            continue;

        FaceGenSystem::Update(m_world, pActor, faceGenComponent);
    }

    auto waitingView = m_world.view<FormIdComponent, WaitingFor3D>();

    Vector<entt::entity> readyEntities;
    for (auto entity : waitingView)
    {
        auto& formIdComponent = waitingView.get<FormIdComponent>(entity);
        auto& waitingFor3D = waitingView.get<WaitingFor3D>(entity);

        Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor || !pActor->GetNiNode())
            continue;

        // By now, the actor has materialized in the world and is ready for further setup

        pActor->SetActorInventory(waitingFor3D.SpawnRequest.InventoryContent);
        // On VR the inventory apply above does not put weapons and torches in a remote player's hands, so they are applied here.
        // Players only: an NPC's server inventory can predate its AI drawing a weapon.
        if (pActor->GetExtension()->IsRemotePlayer())
            InventoryService::ApplyHandEquipment(pActor, waitingFor3D.SpawnRequest.InventoryContent, true);
        pActor->SetFactions(waitingFor3D.SpawnRequest.FactionsContent);

        if (!waitingFor3D.SpawnRequest.ActionsToReplay.Actions.empty())
        {
            pActor->LoadAnimationVariables(waitingFor3D.SpawnRequest.ActionsToReplay.Actions[0].Variables);
        }

        QueueArrivalDraw(entity, pActor->formID, waitingFor3D.SpawnRequest.IsWeaponDrawn);
        if (waitingFor3D.SpawnRequest.IsPlayer)
            spdlog::info("Player copy {:X} came with its weapon {}", pActor->formID, waitingFor3D.SpawnRequest.IsWeaponDrawn ? "drawn" : "sheathed");

        // A body here that is alive at its owner stays a body (IsDeadAgainstOwner); its owner was sent the killing blow at the spawn.
        // One its owner revived since its last death, before or while it waited, is no such body: the owner knows of that death.
        const bool cStaysBody = IsDeadAgainstOwner(pActor, waitingFor3D.SpawnRequest.IsDead, waitingFor3D.SpawnRequest.RevivedSinceDeath);
        // The server's mark, kept for an announcement from here (BuildActorData); the 3D step is reached, so a death from here on is not an early one.
        if (ActorExtension* pExtension = pActor->GetExtension())
        {
            pExtension->RevivedSinceDeath = waitingFor3D.SpawnRequest.RevivedSinceDeath;
            pExtension->AwaitingFirst3D = false;
        }
        // Its owner's word may have come while it waited, and is only in its spawn request then (ActorValueService::OnDeathStateChange).
        if (pActor->GetExtension()->IsRemote())
            DeadAtOwner::SetOnActor(pActor, waitingFor3D.SpawnRequest.IsDead);
        if (pActor->IsDead() != waitingFor3D.SpawnRequest.IsDead && !cStaysBody)
        {
            if (waitingFor3D.SpawnRequest.IsDead)
                spdlog::info("Character {:X} ({:X}) came dead; killed now that it has its 3D", waitingFor3D.SpawnRequest.ServerId, pActor->formID);
            waitingFor3D.SpawnRequest.IsDead ? pActor->Kill() : pActor->Respawn();
        }
        // Dead here already, so nothing above plays a death, and the 3D it just got stands.
        // One about to die falls by itself.
        else if (pActor->IsDead() && !pActor->IsAboutToDie())
        {
            spdlog::info("Character {:X} ({:X}) came back as a body; laid down now that it has its 3D", waitingFor3D.SpawnRequest.ServerId, pActor->formID);
            LayDownBody(pActor);
        }

        if (pActor->IsVampireLord())
            pActor->FixVampireLordModel();

        readyEntities.push_back(entity);

        // A player's copy is hidden until the interpolation has put it where its owner is (SpawnReveal).
        // Not an NPC's: one standing still sends no movement, so it would appear late.
        if (waitingFor3D.SpawnRequest.IsPlayer)
            SpawnReveal::HideUntilPlaced(pActor);

        spdlog::info("Applied 3D for actor, form id: {:X}", pActor->formID);
    }

    for (auto entity : readyEntities)
    {
        m_world.remove<WaitingFor3D>(entity);

        // Reprocess the remote actor now that an ownership grant can be accepted without immediately declining it.
        ProcessNewEntity(entity);
    }
}

void CharacterService::RunFactionsUpdates() const noexcept
{
    static Throttle s_sendThrottle(2000ms);
    if (!s_sendThrottle.TakeTurn())
        return;

    RequestFactionsChanges message;

    auto factionedActors = m_world.view<LocalComponent, CacheComponent, FormIdComponent>();
    for (auto entity : factionedActors)
    {
        auto& formIdComponent = factionedActors.get<FormIdComponent>(entity);
        auto& localComponent = factionedActors.get<LocalComponent>(entity);
        auto& cacheComponent = factionedActors.get<CacheComponent>(entity);

        const auto* pForm = TESForm::GetById(formIdComponent.Id);
        const auto* pActor = Cast<Actor>(pForm);
        if (!pActor)
            continue;

        // Check if cached factions and current factions are identical
        auto factions = pActor->GetFactions();

        if (cacheComponent.FactionsContent == factions)
            continue;

        cacheComponent.FactionsContent = factions;

        // If not send the current factions and replace the cached factions
        message.Changes[localComponent.Id] = factions;
    }

    if (!message.Changes.empty())
        m_transport.Send(message);
}

/**
 * Make or place the copies that wait for their 3D, for the characters that belong beside this player now (IsWaitingCharacterHere).
 * Nothing is done while a loading screen is up.
 */
void CharacterService::RunSpawnUpdates() const noexcept
{
    // Never make or move references while the loading screen is up: the cell attach owns them (see ProcessLeveledConforms).
    if (GameScreens::IsLoading())
        return;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const TES* pTES = TES::Get();
    if (!pPlayer || !pPlayer->parentCell || !pTES)
        return;

    const bool cPlayerOutdoors = pPlayer->GetWorldSpace() != nullptr;
    const GridCellCoords cPlayerGrid(pTES->centerGridX, pTES->centerGridY);

    auto invisibleView = m_world.view<RemoteComponent, InterpolationComponent, RemoteAnimationComponent, WaitingFor3D>(entt::exclude<FormIdComponent>);
    Vector<entt::entity> entities(invisibleView.begin(), invisibleView.end());

    for (const auto entity : entities)
    {
        auto& remoteComponent = m_world.get<RemoteComponent>(entity);
        auto& interpolationComponent = m_world.get<InterpolationComponent>(entity);

        const auto& cSpawnRequest = m_world.get<WaitingFor3D>(entity).SpawnRequest;
        if (!IsWaitingCharacterHere(m_world, cSpawnRequest, interpolationComponent.Position, pPlayer->parentCell, cPlayerOutdoors, cPlayerGrid))
            continue;

        // The id lookup can return a freed copy (EngineFixesVR's FormCaching), and casting it faults.
        // So the object is checked to be a live game object first; a dead one counts as no copy.
        TESForm* pCached = TESForm::GetById(remoteComponent.CachedRefId);
        if (pCached && !IsLiveGameObject(pCached))
        {
            spdlog::warn("Cached copy {:X} of remote character {:X} no longer resolves to a live object; making a fresh one",
                         remoteComponent.CachedRefId, remoteComponent.Id);
            remoteComponent.CachedRefId = 0;
            pCached = nullptr;
        }

        // A copy whose base changed is no longer ours: the game reused its id for one of its own actors (see ClaimCopyId).
        if (pCached && remoteComponent.CachedBaseId != 0)
        {
            const auto* pCachedActor = Cast<Actor>(pCached);
            if (!pCachedActor || !pCachedActor->baseForm || pCachedActor->baseForm->formID != remoteComponent.CachedBaseId)
            {
                spdlog::warn("Copy {:X} of server character {:X} is gone; its id now names another actor (base {:X}, the copy's was {:X}). A new copy is made",
                             remoteComponent.CachedRefId, remoteComponent.Id, pCachedActor && pCachedActor->baseForm ? pCachedActor->baseForm->formID : 0,
                             remoteComponent.CachedBaseId);
                remoteComponent.CachedRefId = 0;
                remoteComponent.CachedBaseId = 0;
                pCached = nullptr;
            }
        }

        auto* pActor = Cast<Actor>(pCached);
        if (!pActor)
        {
            // A character that cannot be built here is retried every 5 s, not every frame.
            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextAttempt;
            const auto cNow = std::chrono::steady_clock::now();
            auto& nextAttempt = s_nextAttempt[remoteComponent.Id];
            if (cNow < nextAttempt)
                continue;
            if (s_nextAttempt.size() > 1024)
                s_nextAttempt.clear();

            // A copy gone within two seconds of being made would be removed again, so it waits like a failed one.
            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_madeAt;
            if (s_madeAt.size() > 1024)
                s_madeAt.clear();
            if (const auto cMade = s_madeAt.find(remoteComponent.Id); cMade != s_madeAt.end() && cNow - cMade->second < std::chrono::seconds(2))
            {
                spdlog::info("Copy of server character {:X} made {} ms ago is gone again; next try in 5 s", remoteComponent.Id,
                             std::chrono::duration_cast<std::chrono::milliseconds>(cNow - cMade->second).count());
                s_madeAt.erase(cMade);
                s_nextAttempt[remoteComponent.Id] = cNow + std::chrono::seconds(5); // not nextAttempt: the map may have been cleared above
                continue;
            }

            pActor = CreateCharacterForEntity(entity);
            if (!pActor)
            {
                s_nextAttempt[remoteComponent.Id] = cNow + std::chrono::seconds(5);
                continue;
            }
            s_madeAt[remoteComponent.Id] = cNow;

            remoteComponent.CachedRefId = pActor->formID;
            remoteComponent.CachedBaseId = CopyRegistry::IsOwnCopy(pActor->formID) && pActor->baseForm ? pActor->baseForm->formID : 0;
            ClaimCopyId(entity, pActor->formID);
        }

        // Indoors a copy already in the player's cell is left to get its 3D there: a MoveTo drops an actor's 3D for a frame.
        // Outdoors it is moved every frame until its 3D comes, as before.
        if (cPlayerOutdoors || pActor->parentCell != pPlayer->parentCell)
            pActor->MoveTo(pPlayer->parentCell, interpolationComponent.Position);
    }
}

void CharacterService::RunExperienceUpdates() noexcept
{
    static Throttle s_sendThrottle(1000ms);
    if (!s_sendThrottle.TakeTurn())
        return;

    // Experience earned without a party is not shared, also not with a party joined later.
    if (!World::Get().GetPartyService().IsInParty())
        m_cachedExperience = 0.f;

    if (m_cachedExperience == 0.f)
        return;

    SyncExperienceRequest message;
    message.Experience = m_cachedExperience;

    m_cachedExperience = 0.f;

    m_transport.Send(message);

    spdlog::debug("Sending over experience {}", message.Experience);
}

void CharacterService::ApplyPendingInventories() noexcept
{
    // Offline the server's inventories no longer apply: the actors are the game's own again.
    if (!m_transport.IsConnected())
    {
        if (!m_pendingInventories.empty())
        {
            spdlog::info("{} waiting inventories dropped: not connected", m_pendingInventories.size());
            m_pendingInventories.clear();
        }
        return;
    }

    for (auto it = m_pendingInventories.begin(); it != m_pendingInventories.end();)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        if (!pActor || !IsSameCopy(it->first, it->second))
        {
            spdlog::info("CopyInventory: waiting inventory of {:X} dropped: the copy it came for is gone or changed hands", it->first);
            it = m_pendingInventories.erase(it);
            continue;
        }
        if (!pActor->HasLoadedProcess())
        {
            ++it;
            continue;
        }
        const Inventory& cContent = it->second.Content;
        const Inventory current = pActor->GetActorInventory();
        if (current.Entries != cContent.Entries || current.CurrentMagicEquipment != cContent.CurrentMagicEquipment)
            pActor->SetActorInventory(cContent);
        spdlog::info("Inventory of {:X} applied now that the actor is loaded here", it->first);
        it = m_pendingInventories.erase(it);
    }
}

bool CharacterService::IsSameCopy(const uint32_t aFormId, const PendingInventory& acPending) const noexcept
{
    if (TESForm::GetById(aFormId) != acPending.pActor)
        return false;

    auto view = m_world.view<FormIdComponent>();
    for (const auto cEntity : view)
    {
        if (view.get<FormIdComponent>(cEntity).Id != aFormId)
            continue;
        if (const auto* pRemote = m_world.try_get<RemoteComponent>(cEntity))
            return pRemote->Id == acPending.ServerId && pRemote->OwnershipEpoch == acPending.OwnershipEpoch;
        if (const auto* pLocal = m_world.try_get<LocalComponent>(cEntity))
            return pLocal->Id == acPending.ServerId && pLocal->OwnershipEpoch == acPending.OwnershipEpoch;
        return false;
    }
    return false;
}

/**
 * Find the inventory a copy is still to be given: its spawn request's while it waits for its 3D, or one that waits for its AI process (m_pendingInventories).
 *
 * @param aServerId The copy's server id.
 * @param aOwnershipEpoch The ownership epoch the copy has to be at.
 * @return The inventory, or null when the copy waits for none.
 */
Inventory* CharacterService::FindWaitingInventory(const uint32_t aServerId, const uint32_t aOwnershipEpoch) noexcept
{
    if (aOwnershipEpoch == 0)
        return nullptr;

    auto waitingView = m_world.view<RemoteComponent, WaitingFor3D>();
    for (auto entity : waitingView)
    {
        const auto& cRemote = waitingView.get<RemoteComponent>(entity);
        if (cRemote.Id == aServerId && cRemote.OwnershipEpoch == aOwnershipEpoch)
            return &waitingView.get<WaitingFor3D>(entity).SpawnRequest.InventoryContent;
    }

    for (auto it = m_pendingInventories.begin(); it != m_pendingInventories.end(); ++it)
    {
        if (it->second.ServerId == aServerId && it->second.OwnershipEpoch == aOwnershipEpoch)
            return &it.value().Content;
    }
    return nullptr;
}

/**
 * Apply an item its owner's game gave or took to the inventory the copy is still to be given, which would undo the change otherwise.
 *
 * @param acMessage The item change.
 */
void CharacterService::OnNotifyInventoryChanges(const NotifyInventoryChanges& acMessage) noexcept
{
    // As InventoryService applies it to the actor: a drop takes the items out, a pick-up does nothing yet.
    if (acMessage.Drop && acMessage.Item.Count >= 0)
        return;
    Inventory* pWaiting = FindWaitingInventory(acMessage.ServerId, acMessage.OwnershipEpoch);
    if (!pWaiting)
        return;
    pWaiting->AddOrRemoveEntry(acMessage.Item);
    spdlog::info("CopyInventory: waiting copy {:X}, an inventory change from its owner applied to the inventory it is still to be given ({:+})", acMessage.ServerId,
                 acMessage.Item.Count);
}

/**
 * Apply what its owner's game has the character wear to the inventory the copy is still to be given.
 * Without this the copy puts on what it wore as it was spawned: a body dressed or undressed by a script in its first moment shows the old clothes, or none.
 *
 * @param acMessage The equipment change, with all the owner's character wears after it.
 */
void CharacterService::OnNotifyEquipmentChanges(const NotifyEquipmentChanges& acMessage) noexcept
{
    Inventory* pWaiting = FindWaitingInventory(acMessage.ServerId, acMessage.OwnershipEpoch);
    if (!pWaiting)
        return;
    pWaiting->UpdateEquipment(acMessage.CurrentInventory);
    spdlog::info("CopyInventory: waiting copy {:X}, what its owner's character wears now applied to the inventory it is still to be given ({} worn)", acMessage.ServerId,
                 acMessage.CurrentInventory.Entries.size());
}

/**
 * Tell what a copy's owner did with its weapon, as the actions replayed on the copy show.
 *
 * @param acAnimation The copy's animation component.
 * @param aOldUntil The owner's moment up to which its actions count as old, when later than the history the copy came with.
 * @return What its owner did.
 */
static WeaponDrawRules::OwnerActions OwnerActionsOf(const RemoteAnimationComponent& acAnimation, const uint64_t aOldUntil) noexcept
{
    const ActionEvent& acLast = acAnimation.LastRanAction;
    return WeaponDrawRules::OwnerActions{std::max(aOldUntil, acAnimation.HistoryTick), acLast.Tick,
                                         WeaponDrawRules::IsWeaponOut(acLast.EventName.c_str(), ActorState::WeaponStateOf(acLast.State2)), acAnimation.LastDrawPlayedTick};
}

/**
 * Queue the weapon of a copy that just got its 3D and its inventory: drawn or sheathed as its owner has it by now (WeaponDrawRules::AtArrival).
 *
 * @param aEntity The copy's entity.
 * @param aFormId The copy.
 * @param aCameDrawn The state the copy was made with.
 */
void CharacterService::QueueArrivalDraw(const entt::entity aEntity, const uint32_t aFormId, const bool aCameDrawn) noexcept
{
    WeaponDrawData draw(aCameDrawn);
    if (const auto* pAnimation = m_world.try_get<RemoteAnimationComponent>(aEntity))
    {
        const WeaponDrawRules::Queued cQueued = WeaponDrawRules::AtArrival(aCameDrawn, OwnerActionsOf(*pAnimation, 0));
        if (cQueued.Drawn != aCameDrawn)
            spdlog::info("Weapon of copy {:X}: it came {}, its owner had it {} before it got its inventory; that is given to it", aFormId, aCameDrawn ? "drawn" : "sheathed",
                         cQueued.Drawn ? "drawn" : "sheathed");
        draw.m_drawWeapon = cQueued.Drawn;
        draw.m_actionTickWhenQueued = cQueued.NewestAction;
    }
    m_weaponDrawUpdates[aFormId] = draw;
}

/**
 * Bring what is queued for a copy that arrived up to its owner's newest actions (WeaponDrawRules).
 * When its owner has drawn or sheathed since, the queued state is changed to that one and given anew.
 *
 * @param aFormId The copy.
 * @param aData What is queued for it.
 * @return False when the copy has played its owner's own draw or sheathe since, so nothing is left to force.
 */
bool CharacterService::RefreshQueuedDraw(const uint32_t aFormId, WeaponDrawData& aData) const noexcept
{
    // Asked for a copy already in view: the newest state is what was asked.
    if (aData.m_correction || aData.m_forced)
        return true;
    const auto view = m_world.view<FormIdComponent, RemoteAnimationComponent>();
    const auto cEntity = Utils::FindById<FormIdComponent>(view, aFormId);
    if (!cEntity)
        return true;
    const WeaponDrawRules::OwnerActions cActions = OwnerActionsOf(view.get<RemoteAnimationComponent>(*cEntity), aData.m_actionTickWhenQueued);
    if (WeaponDrawRules::HasPlayedOwnersDraw(cActions))
    {
        spdlog::info("Weapon of copy {:X}: it came {} and has played its owner's own draw or sheathe since; nothing is forced", aFormId, aData.m_drawWeapon ? "drawn" : "sheathed");
        return false;
    }
    if (const bool cToBeDrawn = WeaponDrawRules::IsToBeDrawn(aData.m_drawWeapon, cActions); cToBeDrawn != aData.m_drawWeapon)
    {
        spdlog::info("Weapon of copy {:X}: it came {}, its owner has it {} since; that is given to it", aFormId, aData.m_drawWeapon ? "drawn" : "sheathed",
                     cToBeDrawn ? "drawn" : "sheathed");
        const uint64_t cQueuedAt = aData.m_actionTickWhenQueued;
        aData = WeaponDrawData(cToBeDrawn);
        aData.m_actionTickWhenQueued = cQueuedAt;
    }
    return true;
}

/**
 * Tell whether the weapon in a copy's right hand, by the game's own list, still hangs in its sheath on the copy's body.
 * Only a swung weapon and a bow have a sheath that is known here, and only on VR.
 *
 * @param apActor The copy; never null.
 * @return True when it does, false when it does not; none when that cannot be told.
 */
static std::optional<bool> IsWeaponStillInSheath([[maybe_unused]] Actor* apActor) noexcept
{
#ifdef SKYRIMVR
    const TESForm* pRight = apActor->GetEquippedWeapon(1);
    if (!pRight || pRight->formType != FormType::Weapon)
        return std::nullopt;
    const auto* pWeapon = static_cast<const TESObjectWEAP*>(pRight);
    if (pWeapon->IsSwung() || pWeapon->IsBow())
        return VRBodySync::HasHeldWeaponInSheath(apActor);
#endif
    return std::nullopt;
}

/**
 * Draw or sheathe the copies queued for it, each in two passes: the game's own weapon drawing does not always take at once.
 *
 * @param acUpdateEvent The update, for the time since the last one.
 */
void CharacterService::ApplyCachedWeaponDraws(const UpdateEvent& acUpdateEvent) noexcept
{
    std::vector<uint32_t> toRemove{};

    for (auto& [cId, _] : m_weaponDrawUpdates)
    {
        auto& data = m_weaponDrawUpdates[cId];

        data.m_timer += acUpdateEvent.Delta;
        if (!RefreshQueuedDraw(cId, data))
        {
            toRemove.push_back(cId);
            continue;
        }

        // Remote actors get 2 passes because Skyrim's weapon drawing is the most finnicky thing in existence.
        double maxTime = data.m_isFirstPass ? 0.5 : 2.0;
        if (data.m_timer <= maxTime)
            continue;

        Actor* pActor = Cast<Actor>(TESForm::GetById(cId));
        // A body draws nothing.
        if (!pActor || !pActor->GetExtension()->IsRemote() || pActor->actorState.IsDeadOrDying())
        {
            toRemove.push_back(cId);
            continue;
        }

        // A draw that took shows "wantToDraw" or "drawing" here.
        const auto cStateBefore = pActor->actorState.GetWeaponState();
        // A copy already sheathed is left as it is.
        // A sheathe forced on it starts no animation, so the copy would wait for good for a sheathe that never plays.
        // A game that takes the character over would keep asking for that sheathe and be refused.
        const bool cAlreadySheathed = !data.m_drawWeapon && cStateBefore == ActorState::WeaponState::Sheathed;
        // A draw that took is not forced again: a drawn copy would be left half-drawn (wantToDraw) for good, or draw its sword twice.
        // The first pass of a copy that just arrived is forced all the same, as its state may say drawn with no draw played.
        const WeaponDrawRules::DrawPass cPass{data.m_isFirstPass, data.m_correction, data.m_firstNeverStarted, data.m_firstNeverStarted ? IsWeaponStillInSheath(pActor) : std::nullopt};
        const bool cAlreadyDrawn = data.m_drawWeapon && WeaponDrawRules::IsDrawDone(static_cast<uint32_t>(cStateBefore), cPass);
        if (!cAlreadySheathed && !cAlreadyDrawn)
            pActor->SetWeaponDrawnEx(data.m_drawWeapon);
        data.m_firstNeverStarted = data.m_isFirstPass && data.m_drawWeapon && pActor->actorState.GetWeaponState() == ActorState::WeaponState::WantToDraw;
        // A forced draw that started is not played again by the second pass on a copy in view.
        if (data.m_forced && data.m_isFirstPass && !data.m_firstNeverStarted && pActor->actorState.GetWeaponState() != ActorState::WeaponState::Sheathed)
            data.m_correction = true;
        // TEMPORARY for an NPC's copy that arrives with its weapon out: says whether the game took each forced draw.
        const bool cPlayerCopy = pActor->GetExtension()->IsRemotePlayer();
        if (cPlayerCopy || data.m_drawWeapon)
            spdlog::info("Weapon of {} copy {:X} {} ({} pass); the game went from {} to {}", cPlayerCopy ? "player" : "NPC", cId,
                         cAlreadySheathed ? "already sheathed, left as it is" : cAlreadyDrawn ? "already drawn, left as it is" : data.m_drawWeapon ? "set drawn" : "set sheathed",
                         data.m_isFirstPass ? "first" : "second", ActorState::WeaponStateName(cStateBefore), ActorState::WeaponStateName(pActor->actorState.GetWeaponState()));

        if (!data.m_isFirstPass)
            toRemove.push_back(cId);

        data.m_isFirstPass = false;
    }

    for (uint32_t id : toRemove)
        m_weaponDrawUpdates.erase(id);
}

// Sends each clash VRBodySync saw: the other player's weapon body met one of this player's HIGGS bodies.
// It is felt here, and the other player feels it on the hand holding that weapon.
void CharacterService::SendClashes() noexcept
{
#ifdef SKYRIMVR
    VRBodySync::Clash clash;
    while (VRBodySync::TakeClash(clash))
    {
        auto view = m_world.view<FormIdComponent, RemoteComponent>();
        const auto cOtherEntity = Utils::FindByFormId(view, clash.FormId);
        if (!cOtherEntity)
            continue;
        // A weapon on a hand holding no weapon or shield is a hit on the hand, not a parry: nothing is felt, heard or sent.
        // Such touches are logged at most every 5 s.
        if (!clash.Parries)
        {
            static uint32_t s_bare = 0;
            static auto s_nextBareSaid = std::chrono::steady_clock::now();
            ++s_bare;
            if (const auto cNow = std::chrono::steady_clock::now(); cNow >= s_nextBareSaid)
            {
                spdlog::info("Clash: {} touch(es) of the weapon of {:X} on our {} holding no weapon or shield since the last such line; no parry", s_bare, clash.FormId,
                             clash.OwnSide == 0 ? "left hand" : clash.OwnSide == 1 ? "right hand" : "hand");
                s_bare = 0;
                s_nextBareSaid = cNow + std::chrono::seconds(5);
            }
            continue;
        }
        // Every touch is weighed by the defender's rule (ActorValueService); only a meeting is felt, heard and sent.
        const uint64_t cTick = m_transport.GetClock().GetCurrentTick();
        m_dispatcher.trigger(ClashEvent{clash.FormId, cTick});
        if (!clash.Start)
        {
            // A resting touch is not a meeting; it is logged every 5 s while it lasts.
            static uint32_t s_touches = 0;
            static auto s_nextSaid = std::chrono::steady_clock::now();
            ++s_touches;
            if (const auto cNow = std::chrono::steady_clock::now(); cNow >= s_nextSaid)
            {
                spdlog::info("Clash: {} touch(es) of the weapon of {:X} since the last such line, still touching, not meetings", s_touches, clash.FormId);
                s_touches = 0;
                s_nextSaid = cNow + std::chrono::seconds(5);
            }
            continue;
        }
        ClashRequest request{};
        request.OtherId = view.get<RemoteComponent>(*cOtherEntity).Id;
        request.OtherSide = clash.Side;
        request.OwnSide = clash.OwnSide;
        request.Point = clash.Point;
        request.Speed = clash.Speed;
        request.Tick = cTick;
        m_transport.Send(request);
        spdlog::info("Clash: our {} ({:.0f} units from its HIGGS body) met the {} weapon of {:X} (server {}) at ({:.0f}), {:.0f} units a second; felt{} here, sent",
                     clash.OwnSide == 0 ? "left hand" : clash.OwnSide == 1 ? "right hand" : "hand or weapon", clash.HandDistance, clash.Side ? "right" : "left", clash.FormId, request.OtherId,
                     clash.Point, clash.Speed, clash.Heard ? " and heard" : "");
    }
#endif
}

void CharacterService::OnNotifyClash(const NotifyClash& acMessage) const noexcept
{
    // Every player near it is told; the one whose weapon it was feels it.
    auto view = m_world.view<FormIdComponent, LocalComponent>();
    const auto cPlayerEntity = Utils::FindByFormId(view, 0x14);
    const bool cOurs = cPlayerEntity && view.get<LocalComponent>(*cPlayerEntity).Id == acMessage.OtherId;
    const glm::vec3 point(acMessage.Point);
    const int64_t cAgo = static_cast<int64_t>(m_transport.GetClock().GetCurrentTick()) - static_cast<int64_t>(acMessage.Tick);
    spdlog::info("Clash from server {}: their {} met {} {} weapon at ({:.0f}), {:.0f} units a second, {} ms ago", acMessage.FromId,
                 acMessage.OwnSide == 0 ? "left hand" : acMessage.OwnSide == 1 ? "right hand" : "hand or weapon", cOurs ? "our" : fmt::format("{}'s", acMessage.OtherId),
                 acMessage.OtherSide ? "right" : "left", point, acMessage.Speed, cAgo);
#ifdef SKYRIMVR
    // Heard by everyone near it, felt by the one whose weapon it was.
    const bool cHeard = VRBodySync::PlayClashSound(point);
    VRBodySync::PlayClashSparks(point);
    if (cOurs)
        VRBodySync::PulseClashHaptics(acMessage.OtherSide);
    spdlog::info("Clash from server {}: {}{}", acMessage.FromId, cHeard ? "heard" : "not heard (no sound)", cOurs ? ", felt" : "");
#endif
}

void CharacterService::OnNotifyArrowNocked(const NotifyArrowNocked& acMessage) const noexcept
{
    auto view = m_world.view<RemoteComponent, FormIdComponent>();
    const auto cArcherEntity = Utils::FindById<RemoteComponent>(view, acMessage.ServerId);
    if (!cArcherEntity)
        return;

    Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(*cArcherEntity).Id));
    if (!pActor || !pActor->GetNiNode() || pActor->IsDead())
        return;

    // The arrow is the game's own: it takes the copy's equipped ammo, so none means nothing to put on the string.
    const bool cWanted = acMessage.Nocked || acMessage.InHand;
    if (cWanted && (!pActor->GetEquippedAmmo() || !pActor->actorState.IsWeaponDrawn()))
    {
        spdlog::info("ArrowNocked: {:X} (server {:X}) has an arrow {} over there, but this copy has {}; not attached", pActor->formID, acMessage.ServerId,
                     acMessage.Nocked ? "on the string" : "in the hand", pActor->GetEquippedAmmo() ? "its weapon sheathed" : "no arrows equipped");
        return;
    }

    // Actor::AttachArrow and DetachArrow take the actor's biped (TESObjectREFR::GetBiped2, slot 0x7F on every runtime).
    // They are called by slot because Actor.h declares the SE slot (0xCD) and VR has them two further on.
    // CommonLibVR: RelocateVirtual(0x0CD, 0x0CF) and (0x0CE, 0x0D0).
#ifdef SKYRIMVR
    constexpr size_t cAttachSlot = 0xCF;
    constexpr size_t cDetachSlot = 0xD0;
#else
    constexpr size_t cAttachSlot = 0xCD;
    constexpr size_t cDetachSlot = 0xCE;
#endif
    constexpr size_t cGetBiped2Slot = 0x7F;
    using TGetBiped = void* (*)(Actor*);
    using TArrow = void (*)(Actor*, void*);
    void** pVtable = *reinterpret_cast<void***>(pActor);
    void* pBipedHolder = reinterpret_cast<TGetBiped>(pVtable[cGetBiped2Slot])(pActor);
    if (!pBipedHolder || !*static_cast<void**>(pBipedHolder))
        return;
#ifdef SKYRIMVR
    // An arrow going from the hand to the string, or back, is the same arrow: only how it is held changes.
    const bool cHad = VRBodySync::HasCopyArrow(pActor->formID);
    VRBodySync::ArrowHold hold{};
    hold.InHand = acMessage.InHand && !acMessage.Nocked;
    hold.Side = acMessage.HandSide;
    hold.Offset = acMessage.HandOffset;
    hold.Rotation = acMessage.HandRotation;
    VRBodySync::SetArrowNocked(pActor->formID, acMessage.Nocked, hold);
    if (cWanted != cHad)
        reinterpret_cast<TArrow>(pVtable[cWanted ? cAttachSlot : cDetachSlot])(pActor, pBipedHolder);
#else
    reinterpret_cast<TArrow>(pVtable[cWanted ? cAttachSlot : cDetachSlot])(pActor, pBipedHolder);
#endif
    spdlog::info("ArrowNocked: {:X} (server {:X}): arrow {}", pActor->formID, acMessage.ServerId,
                 acMessage.Nocked ? "put on the string" : acMessage.InHand ? "held in the hand" : "taken off the string");
}
