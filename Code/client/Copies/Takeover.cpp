#include <TiltedOnlinePCH.h>

#include <Copies/Takeover.h>
#include <Copies/ReplayedIdleRule.h>

#include <World.h>
#include <Games/ActorExtension.h>
#include <PlayerCharacter.h>
#include <Systems/InterpolationSystem.h>
#include <Structs/ActionEvent.h>

#include <array>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace
{
// NPCs gained while their owner's reports had them moving.
// This game's AI shows what it wants a moment later: a speed if it walks them on, none if it has them standing.
// Standing, it never had them moving, so it never stops the legs, and they would hold a stride until its next move.
struct GainedMoving
{
    uint32_t FormId{};
    float CopySpeed{};
    std::chrono::steady_clock::time_point At{};
};
TiltedPhoques::Vector<GainedMoving> s_gainedMoving;

void RunGainedMoving() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = s_gainedMoving.begin(); it != s_gainedMoving.end();)
    {
        if (cNow < it->At)
        {
            ++it;
            continue;
        }

        Actor* pActor = Cast<Actor>(TESForm::GetById(it->FormId));
        // Given away again by now, or killed, thrown or mounted: its legs are not this stop's to touch.
        const bool cStillOurs = pActor && pActor->GetNiNode() && !pActor->GetExtension()->IsRemote();
        if (cStillOurs && !pActor->IsMount() && InterpolationSystem::OnFoot(pActor) && !pActor->actorState.IsDeadOrDying() && !pActor->actorState.IsBleedingOut() &&
            !pActor->actorState.IsKnockedDown())
        {
            const float cSpeed = InterpolationSystem::FootSpeed(pActor);
            if (cSpeed > 1.f)
                spdlog::info("Takeover: NPC {:X} was moving as a copy here (speed {:.0f}), and this game's AI walks it on (speed {:.0f})", pActor->formID, it->CopySpeed, cSpeed);
            else
            {
                static BSFixedString s_moveStop("moveStop");
                const bool cTaken = pActor->SendAnimationEvent(&s_moveStop);
                spdlog::info("Takeover: NPC {:X} was moving as a copy here (speed {:.0f}), and this game's AI has it standing; stopped ('moveStop' {})", pActor->formID,
                             it->CopySpeed, cTaken ? "taken" : "not taken");
            }
        }
        it = s_gainedMoving.erase(it);
    }
}

// The furniture each copy here last used, by the copy's form id, and the NPCs gained while their copy sat in it by its graph alone.
// Its graph then holds the furniture's idle while the game has no sit state, so every action of its AI is refused and it stays where it is.
// A moment after the gain, once this game runs it, its graph is sent the furniture's exit, and its AI acts again.
// A copy can also be in such an idle without having used any furniture here: the server replays the owner's last idle on a copy sent late.
// An NPC gained seated can lose its seat to this game's AI a moment later with its graph still in the idle, and is then held the same way.
// So can one gained standing that its owner had already walked out of an idle its copy here still holds, as out of a cart.
constexpr size_t kMaxCopyFurniture = 1024;
constexpr auto kFurnitureResetAfter = std::chrono::milliseconds(250);
// How long an NPC gained seated is watched, and how long its graph must hold the idle alone before it is sent the exit: a proper stand-up is over sooner.
constexpr auto kSeatWatch = std::chrono::seconds(6);
constexpr auto kHeldBeforeExit = std::chrono::seconds(1);
// The same for an NPC gained standing in an idle: getting out of a cart is over sooner.
constexpr auto kStandingWatch = std::chrono::seconds(8);
constexpr auto kHeldStandingBeforeExit = std::chrono::seconds(4);
// Slower than this by its owner's reports, an NPC stands.
constexpr float kOwnerMovedSpeed = 5.f;
std::mutex s_furnitureLock;
TiltedPhoques::Map<uint32_t, uint32_t> s_copyFurniture;
TiltedPhoques::Set<uint32_t> s_replayedIntoFurniture;
struct GainedInFurniture
{
    uint32_t FormId{};
    std::chrono::steady_clock::time_point At{};
    // A watched NPC is looked at again until Until, and sent the exit once its graph has held the idle alone for HeldFor; none is watched with HeldFor zero.
    std::chrono::steady_clock::time_point Until{};
    std::chrono::milliseconds HeldFor{};
    // How it came to be held there, for the log line.
    const char* How{};
    // Since when its graph has held the idle alone; empty while it does not.
    std::optional<std::chrono::steady_clock::time_point> HeldSince{};
};
TiltedPhoques::Vector<GainedInFurniture> s_gainedInFurniture;
} // namespace

namespace Takeover
{
/**
 * Read whether an NPC's graph is driven by its animation, as in a furniture's idle.
 *
 * @param apActor The NPC.
 * @return The graph's bAnimationDriven; nothing when its graph has no such variable.
 */
std::optional<bool> GraphAnimationDriven(Actor* apActor) noexcept
{
    static BSFixedString s_animationDriven("bAnimationDriven");
    bool driven = false;
    if (!apActor->animationGraphHolder.GetVariableBool(&s_animationDriven, &driven))
        return std::nullopt;
    return driven;
}

/**
 * Check whether an NPC sits in its furniture by its graph alone: its graph is animation-driven while the game has no sit state.
 * A copy sent to a game late sits so, put straight into the idle its owner last reported.
 *
 * @param apActor The NPC.
 * @return True when its graph holds a furniture's idle the game does not know of.
 */
bool SitsByGraphAlone(Actor* apActor) noexcept
{
    return apActor->actorState.SitSleepState() == 0 && GraphAnimationDriven(apActor).value_or(false);
}
} // namespace Takeover

namespace
{

// The events that take a graph out of a furniture's idle, from Skyrim.esm's exit idles: furniture in general, a frostbite spider's three ceiling holes, a draugr's coffin, an ice wraith's or a wisp's ambush, a spriggan's tree.
// A graph takes only the events of its own behaviour, so they are tried in turn until one is taken; the reset to standing, which only human graphs have, comes last.
constexpr std::array<const char*, 8> kFurnitureExitEvents{"IdleFurnitureExit", "idleSleepHoleExitStart", "idleSleepHoleExitMediumStart", "idleSleepHoleExitSmallStart",
                                                         "IdleSleepSarcExitStart", "AmbushIdleStop", "idleLeanExitStart", "IdleForceDefaultState"};

} // namespace

namespace Takeover
{
/**
 * Send an NPC's graph the events that leave a furniture's idle, until one is taken.
 *
 * @param apActor The NPC.
 * @return The event its graph took; null when it took none.
 */
const char* LeaveFurnitureIdle(Actor* apActor) noexcept
{
    for (const char* cpEvent : kFurnitureExitEvents)
    {
        BSFixedString event(cpEvent);
        if (apActor->SendAnimationEvent(&event))
            return cpEvent;
    }
    return nullptr;
}
} // namespace Takeover

namespace
{
/**
 * Send the other games an event this game gave an NPC's graph itself, as they get the actions of its AI.
 * The server then also forgets the idle it would replay on the next copy, if it counts the event as an exit.
 * It does not count AmbushIdleStop, nor the exits of a spider's medium and small hole.
 *
 * @param apActor The NPC, run by this game.
 * @param acpEvent The event its graph took.
 */
void SendGraphEvent(Actor* apActor, const char* acpEvent) noexcept
{
    // The input type of an idle's action, as the game's own have it.
    constexpr uint32_t cIdleInput = 2;

    ActionEvent action;
    action.State1 = apActor->actorState.flags1;
    action.State2 = apActor->actorState.flags2;
    action.Type = cIdleInput;
    action.Tick = World::Get().GetTick();
    action.ActorId = apActor->formID;
    action.EventName = acpEvent;
    action.TargetEventName = acpEvent;
    apActor->SaveAnimationVariables(action.Variables);
    World::Get().GetRunner().Trigger(action);
}

/**
 * Take an NPC this game runs out of the furniture's idle its graph holds alone, here and in the other games, and log it.
 *
 * @param apActor The NPC.
 * @param acpHow How it came to be held there, for the log line.
 */
void TakeOutOfIdle(Actor* apActor, const char* acpHow) noexcept
{
    const char* cpTaken = Takeover::LeaveFurnitureIdle(apActor);
    if (cpTaken)
        SendGraphEvent(apActor, cpTaken);
    spdlog::info("Takeover: NPC {:X} {}; {}", apActor->formID, acpHow,
                 cpTaken ? fmt::format("its graph took '{}' to leave it", cpTaken) : std::string("its graph took none of the furniture exits"));
}

/**
 * Look again at a watched NPC, and take it out of the idle once its graph has held it alone for as long as its watch allows.
 *
 * @param aGained The NPC's watch; its next look is set here.
 * @param apActor The NPC, still run by this game.
 * @param aNow The time of this look.
 * @return True when the watch is over.
 */
bool LookAtWatched(GainedInFurniture& aGained, Actor* apActor, const std::chrono::steady_clock::time_point aNow) noexcept
{
    aGained.At = aNow + kFurnitureResetAfter;
    if (!Takeover::SitsByGraphAlone(apActor))
    {
        aGained.HeldSince.reset();
        return aNow >= aGained.Until;
    }
    if (!aGained.HeldSince)
        aGained.HeldSince = aNow;
    if (aNow - *aGained.HeldSince < aGained.HeldFor)
        return false;
    TakeOutOfIdle(apActor, aGained.How);
    return true;
}

/**
 * Check whether an NPC's owner last reported it moving.
 *
 * @param apActor The NPC.
 * @param apInterpolation Its copy's movement; null when it has none.
 * @return True when its owner's reports had it moving.
 */
bool OwnerMoved(const Actor* apActor, const InterpolationComponent* apInterpolation) noexcept
{
    return apInterpolation && InterpolationSystem::ReportedSpeed(apActor->formID, *apInterpolation) > kOwnerMovedSpeed;
}

/**
 * Take each NPC gained in its furniture out of the furniture's idle once it is due, if this game still runs it and it still sits by its graph alone.
 * A watched one is looked at until its watch is over.
 */
void RunGainedInFurniture() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = s_gainedInFurniture.begin(); it != s_gainedInFurniture.end();)
    {
        if (cNow < it->At)
        {
            ++it;
            continue;
        }

        Actor* pActor = Cast<Actor>(TESForm::GetById(it->FormId));
        // Given away again by now, or killed: its graph is not this reset's to touch.
        const bool cStillOurs = pActor && pActor->GetNiNode() && !pActor->GetExtension()->IsRemote() && !pActor->actorState.IsDeadOrDying();
        if (cStillOurs && it->HeldFor.count() > 0)
        {
            it = LookAtWatched(*it, pActor, cNow) ? s_gainedInFurniture.erase(it) : it + 1;
            continue;
        }
        if (cStillOurs && Takeover::SitsByGraphAlone(pActor))
            TakeOutOfIdle(pActor, "sat in its furniture as a copy here by its graph alone");
        it = s_gainedInFurniture.erase(it);
    }
}

} // namespace

namespace Takeover
{
// By its owner's reports, not its graph: this game's AI writes its own speed there, even on a copy.
// A slow walker reports about 60 units a second, and a standing body none.
void NoteGainedMoving(Actor* apActor, const InterpolationComponent* apInterpolation) noexcept
{
    constexpr float cMovingSpeed = 20.f;
    const bool cOwnGraphCopy = apActor->GetExtension()->IsRemote() && apInterpolation && !apInterpolation->ForeignGraph;
    if (const float cCopySpeed = cOwnGraphCopy ? InterpolationSystem::ReportedSpeed(apActor->formID, *apInterpolation) : 0.f; cCopySpeed > cMovingSpeed)
        s_gainedMoving.push_back({apActor->formID, cCopySpeed, std::chrono::steady_clock::now() + std::chrono::milliseconds(500)});
}

/**
 * Note that a copy here used a piece of furniture, which this game's AI or an idle replayed on it made it do.
 * Read when this game gains the NPC (NoteGainedInFurniture).
 *
 * @param aFormId The copy's form id.
 * @param aFurnitureId The furniture reference's form id.
 */
void NoteCopyFurniture(uint32_t aFormId, uint32_t aFurnitureId) noexcept
{
    std::scoped_lock _{s_furnitureLock};
    if (s_copyFurniture.size() > kMaxCopyFurniture)
        s_copyFurniture.clear();
    s_copyFurniture[aFormId] = aFurnitureId;
}

/**
 * Note an action replayed on an NPC copy, for whether it leaves the copy in a furniture's idle.
 * A copy sent to a game late is put straight into the idle its owner last reported, without using any furniture here.
 * Read when this game gains the NPC (NoteGainedInFurniture).
 *
 * @param aFormId The copy's form id.
 * @param acpEvent The action's graph event.
 */
void NoteReplayedIdle(uint32_t aFormId, const char* acpEvent) noexcept
{
    const ReplayedIdleRule::Change cChange = ReplayedIdleRule::Read(acpEvent ? acpEvent : "");
    if (cChange == ReplayedIdleRule::Change::kNone)
        return;

    std::scoped_lock _{s_furnitureLock};
    if (cChange == ReplayedIdleRule::Change::kOutOfFurniture)
    {
        s_replayedIntoFurniture.erase(aFormId);
        return;
    }
    if (s_replayedIntoFurniture.size() > kMaxCopyFurniture)
        s_replayedIntoFurniture.clear();
    s_replayedIntoFurniture.insert(aFormId);
}

/**
 * Note an NPC gained whose copy here used a piece of furniture, or was put into a furniture's idle by a replay, and sits in it by its graph alone.
 * Its graph is sent the furniture's exit a moment later, here and in the other games.
 * An NPC gained while the game has it seated is watched for a few seconds, and sent the exit if this game's AI takes its seat and leaves its graph in the idle.
 * So is one gained standing in an idle while its owner's reports had it moving, if its graph goes on holding the idle.
 *
 * @param apActor The NPC gained, still a copy here.
 * @param apInterpolation Its copy's movement, for its owner's last speed; null when it has none.
 */
void NoteGainedInFurniture(Actor* apActor, const InterpolationComponent* apInterpolation) noexcept
{
    bool inFurniture = false;
    {
        std::scoped_lock _{s_furnitureLock};
        const bool cUsedFurniture = s_copyFurniture.erase(apActor->formID) > 0;
        const bool cReplayedIntoIt = s_replayedIntoFurniture.erase(apActor->formID) > 0;
        inFurniture = cUsedFurniture || cReplayedIntoIt;
    }
    if (apActor->IsDead())
        return;
    const auto cNow = std::chrono::steady_clock::now();
    if (inFurniture && SitsByGraphAlone(apActor))
        s_gainedInFurniture.push_back({apActor->formID, cNow + kFurnitureResetAfter});
    else if (apActor->actorState.SitSleepState() != 0)
        s_gainedInFurniture.push_back({apActor->formID, cNow + kFurnitureResetAfter, cNow + kSeatWatch, kHeldBeforeExit,
                                       "lost its seat to this game's AI after the gain, its graph still in the furniture's idle"});
    else if (SitsByGraphAlone(apActor) && OwnerMoved(apActor, apInterpolation))
        s_gainedInFurniture.push_back({apActor->formID, cNow + kFurnitureResetAfter, cNow + kStandingWatch, kHeldStandingBeforeExit,
                                       "was gained walking by its owner's reports with its graph still in an idle here, and it stayed there"});
}

} // namespace Takeover

namespace
{
// TEMPORARY: what a living NPC carries over from being a copy, read as it is gained and 3 s later.
// In flags1, bits 0-3 are its moving directions and bits 6-8 walking, running and sprinting.
// Its weapon is logged as the number of ActorState::WeaponState.
struct TakeoverWatch
{
    uint32_t FormId{};
    std::chrono::steady_clock::time_point At{};
    glm::vec3 GainedAt{};  // TEMPORARY (T-73)
    float Farthest = 0.f;  // TEMPORARY (T-73)
};
TiltedPhoques::Vector<TakeoverWatch> s_takeoverWatches;

void LogTakeoverState(Actor* apActor, const char* acpWhen) noexcept
{
    static BSFixedString s_speed("Speed");
    static BSFixedString s_state("iState");
    float graphSpeed = 0.f;
    uint32_t graphState = 0;
    apActor->animationGraphHolder.GetVariableFloat(&s_speed, &graphSpeed);
    apActor->animationGraphHolder.GetVariableInt(&s_state, &graphState);
    spdlog::info("TakeoverDiag: NPC {:X} {}: flags1 {:#x}, flags2 {:#x}, weapon {}, speed {:.0f}, graph speed {:.0f}, graph state {}", apActor->formID, acpWhen,
                 apActor->actorState.flags1, apActor->actorState.flags2, static_cast<uint32_t>(apActor->actorState.GetWeaponState()), apActor->GetSpeed(), graphSpeed, graphState);
}

// TEMPORARY: how far from its last owner's newest report a character is gained.
// The other games play it again from where this game has it, so this is about the jump they see.
void LogGainedPlace(const Actor* apActor, const InterpolationComponent* apInterpolation) noexcept
{
    if (!apInterpolation || apInterpolation->TimePoints.empty())
    {
        spdlog::info("GainDiag: NPC {:X} gained with no report from its last owner held here", apActor->formID);
        return;
    }
    const glm::vec3 cNewest = apInterpolation->TimePoints.back().Position;
    spdlog::info("GainDiag: NPC {:X} gained {:.0f} units from its last owner's newest report{}", apActor->formID, glm::distance(glm::vec3(apActor->position), cNewest),
                 apInterpolation->IsExtrapolating ? ", while extrapolating" : "");
}

// TEMPORARY: the last actions replayed on each NPC copy and whether its graph took them ("+") or refused them ("-").
// They show what state a copy's graph was left in: logged 5 s after a copy's first replay and again when it is gained.
// After a gain, what this game's AI performs on that NPC for 6 s, and whether its graph takes it.
struct ReplayTrail
{
    std::deque<std::string> Last;
    std::chrono::steady_clock::time_point FirstAt{};
    std::chrono::steady_clock::time_point LastAt{};
    bool Said = false;
};
struct OwnActions
{
    std::chrono::steady_clock::time_point Until{};
    std::map<std::string, uint32_t> Counts;
};
std::mutex s_trailLock;
TiltedPhoques::Map<uint32_t, ReplayTrail> s_trails;
TiltedPhoques::Map<uint32_t, OwnActions> s_ownActions;

std::string TrailText(const ReplayTrail& acTrail) noexcept
{
    std::string text;
    for (const auto& cEntry : acTrail.Last)
        text += " " + cEntry;
    return text.empty() ? " none" : text;
}

void RunTrails() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    TiltedPhoques::Vector<std::pair<uint32_t, std::string>> copies;
    TiltedPhoques::Vector<std::pair<uint32_t, std::string>> gained;
    {
        std::scoped_lock _{s_trailLock};
        for (auto it = s_trails.begin(); it != s_trails.end(); ++it)
        {
            if (!it->second.Said && cNow - it->second.FirstAt >= std::chrono::seconds(5))
            {
                it.value().Said = true;
                copies.push_back({it->first, TrailText(it->second)});
            }
        }
        for (auto it = s_ownActions.begin(); it != s_ownActions.end();)
        {
            if (cNow < it->second.Until)
            {
                ++it;
                continue;
            }
            std::string text;
            for (const auto& [cEvent, cCount] : it->second.Counts)
                text += fmt::format(" {} x{}", cEvent, cCount);
            gained.push_back({it->first, text.empty() ? " none" : text});
            it = s_ownActions.erase(it);
        }
    }
    for (const auto& [cFormId, cText] : copies)
        spdlog::info("TakeoverDiag: copy {:X}, its last replays 5 s after its first:{}", cFormId, cText);
    for (const auto& [cFormId, cText] : gained)
        spdlog::info("TakeoverDiag: NPC {:X}, what this game's AI performed on it in the 6 s after the gain:{}", cFormId, cText);
}

/**
 * TEMPORARY: name an NPC's bAnimationDriven for a diagnostic line.
 *
 * @param apActor The NPC.
 * @return "true", "false", or "absent" when its graph has no such variable.
 */
const char* AnimationDrivenText(Actor* apActor) noexcept
{
    const std::optional<bool> cAnimationDriven = Takeover::GraphAnimationDriven(apActor);
    return cAnimationDriven ? (*cAnimationDriven ? "true" : "false") : "absent";
}

/**
 * TEMPORARY: what might show an NPC waiting in a scripted idle (a ceiling hole, a coffin), read as this game gains it.
 * Its owner's game has it in its furniture, while the copy here only replays the idle, so the game sets no sit state here.
 *
 * @param apActor The NPC gained.
 * @param apInterpolation Its playback of its last owner's reports, if it has one.
 */
void LogScriptedIdleCandidates(Actor* apActor, const InterpolationComponent* apInterpolation) noexcept
{
    uint32_t furnitureId = 0;
    {
        std::scoped_lock _{s_furnitureLock};
        if (const auto it = s_copyFurniture.find(apActor->formID); it != s_copyFurniture.end())
            furnitureId = it->second;
    }

    const float cOwnerSpeed = apInterpolation ? InterpolationSystem::ReportedSpeed(apActor->formID, *apInterpolation) : 0.f;
    spdlog::info("ClaimDiag: NPC {:X} gained: sit/sleep state {}, furniture used here as a copy {}, its last owner's speed {:.0f}, bAnimationDriven {}", apActor->formID,
                 apActor->actorState.SitSleepState(), furnitureId ? fmt::format("{:X}", furnitureId) : std::string("none"), cOwnerSpeed, AnimationDrivenText(apActor));
}

// TEMPORARY: cart drivers were gained back with the game's sit state and a standing graph, and a quest waiting for a driver's ExitCartEnd stalled.
// So a seated NPC that becomes a copy here is read then and a moment later, and a cart idle this game runs is read on the next update and after an exit.
/** One reading of an NPC due on the main update. */
struct SeatWatch
{
    uint32_t FormId{};
    std::string When;
    std::chrono::steady_clock::time_point At{};
};
constexpr auto kBecomingCopyRecheck = std::chrono::seconds(1);
constexpr auto kCartExitRecheck = std::chrono::seconds(5);
// A driver's idle repeats while it sits: each NPC's idle, taken or refused, is logged once in this time.
constexpr auto kCartIdleQuietTime = std::chrono::seconds(10);
constexpr size_t kMaxCartIdlesHeld = 256;
// The graph events of the cart rides in Skyrim.esm (IdleCartDriverIdle, IdleCartDriverExit, IdleCartPrisonerAIdle...), and what marks the way out.
constexpr std::string_view kCartIdlePrefix = "IdleCart";
constexpr std::string_view kExitMark = "Exit";
std::mutex s_seatLock;
TiltedPhoques::Vector<SeatWatch> s_seatWatches;
TiltedPhoques::Map<std::string, std::chrono::steady_clock::time_point> s_cartIdlesSaid;

/**
 * Describe what decides whether an NPC sits: the game's sit state, its graph, and a fight.
 * Main thread only: the fight is asked of a Papyrus native.
 *
 * @param apActor The NPC.
 * @return The text for a SeatDiag line.
 */
std::string SeatText(Actor* apActor) noexcept
{
    return fmt::format("sit/sleep state {}, bAnimationDriven {}, in combat {}", apActor->actorState.SitSleepState(), AnimationDrivenText(apActor), apActor->IsInCombat());
}

/**
 * Queue a reading of an NPC for the main update.
 *
 * @param aFormId The NPC's form id.
 * @param aWhen When the reading is, for its line.
 * @param aDelay How long from now; zero for the next update.
 */
void WatchSeat(uint32_t aFormId, std::string aWhen, std::chrono::steady_clock::duration aDelay) noexcept
{
    std::scoped_lock _{s_seatLock};
    s_seatWatches.push_back({aFormId, std::move(aWhen), std::chrono::steady_clock::now() + aDelay});
}

/**
 * Log the readings of seated NPCs that are due.
 */
void RunSeatWatches() noexcept
{
    TiltedPhoques::Vector<SeatWatch> due;
    {
        std::scoped_lock _{s_seatLock};
        const auto cNow = std::chrono::steady_clock::now();
        for (auto it = s_seatWatches.begin(); it != s_seatWatches.end();)
        {
            if (cNow < it->At)
            {
                ++it;
                continue;
            }
            due.push_back(*it);
            it = s_seatWatches.erase(it);
        }
    }
    for (const auto& cWatch : due)
    {
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(cWatch.FormId)))
            spdlog::info("SeatDiag: NPC {:X} {}: {}", cWatch.FormId, cWatch.When, SeatText(pActor));
    }
}

// TEMPORARY: the second reading of each gained NPC, the action trails and seat readings that are due, and a line each time an NPC this game runs starts or stops swimming.
void RunTakeoverDiag(World& aWorld) noexcept
{
    RunTrails();
    RunSeatWatches();
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = s_takeoverWatches.begin(); it != s_takeoverWatches.end();)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->FormId));
        if (pActor)                                                                                     // TEMPORARY (T-73)
            it->Farthest = std::max(it->Farthest, glm::distance(glm::vec3(pActor->position), it->GainedAt)); // TEMPORARY (T-73)
        if (cNow < it->At)
        {
            ++it;
            continue;
        }
        if (pActor)
        {
            LogTakeoverState(pActor, "3 s after the gain");
            spdlog::info("TakeoverDiag: NPC {:X} went at most {:.0f} units from where it was gained in the 3 s after", pActor->formID, it->Farthest); // TEMPORARY (T-73)
        }
        it = s_takeoverWatches.erase(it);
    }

    static std::chrono::steady_clock::time_point s_nextSwimCheck;
    if (cNow < s_nextSwimCheck)
        return;
    s_nextSwimCheck = cNow + std::chrono::seconds(1);

    static TiltedPhoques::Map<uint32_t, bool> s_swimming;
    auto view = aWorld.view<FormIdComponent, LocalComponent>();
    for (const auto cEntity : view)
    {
        const Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(cEntity).Id));
        if (!pActor || pActor == PlayerCharacter::Get())
            continue;
        const bool cSwimming = pActor->actorState.IsSwimming();
        const auto it = s_swimming.find(pActor->formID);
        if (cSwimming != (it != s_swimming.end() && it->second))
            spdlog::info("SwimDiag: own NPC {:X} {} swimming here at height {:.0f}", pActor->formID, cSwimming ? "starts" : "stops", pActor->position.z);
        s_swimming[pActor->formID] = cSwimming;
    }
}

} // namespace

namespace Takeover
{
void LogGain(Actor* apActor, const InterpolationComponent* apInterpolation) noexcept
{
    if (apActor->IsDead())
        return;
    LogTakeoverState(apActor, "as it is gained");
    LogScriptedIdleCandidates(apActor, apInterpolation);
    LogGainedPlace(apActor, apInterpolation);
    s_takeoverWatches.push_back({apActor->formID, std::chrono::steady_clock::now() + std::chrono::seconds(3), glm::vec3(apActor->position)}); // TEMPORARY (T-73): its place
    LogTrailAtGain(apActor, "");
}

void LogTrailAtGain(const Actor* apActor, const char* acpHow) noexcept
{
    std::string trail = " none";
    {
        std::scoped_lock _{s_trailLock};
        if (const auto it = s_trails.find(apActor->formID); it != s_trails.end())
        {
            trail = TrailText(it->second);
            s_trails.erase(it);
        }
        s_ownActions[apActor->formID] = OwnActions{std::chrono::steady_clock::now() + std::chrono::seconds(6), {}};
    }
    spdlog::info("TakeoverDiag: NPC {:X} gained{}, its last replays as a copy:{}", apActor->formID, acpHow, trail);
}

void NoteReplay(uint32_t aFormId, const char* acpEvent, bool aTaken) noexcept
{
    std::scoped_lock _{s_trailLock};
    if (s_trails.size() > 1024)
        s_trails.clear();
    auto& trail = s_trails[aFormId];
    const auto cNow = std::chrono::steady_clock::now();
    // A copy with no replay for a minute is most likely a new one of the same NPC: its trail starts again.
    if (cNow - trail.LastAt > std::chrono::seconds(60))
        trail = ReplayTrail{{}, cNow, cNow, false};
    trail.LastAt = cNow;
    trail.Last.push_back(std::string(acpEvent && *acpEvent ? acpEvent : "?") + (aTaken ? "+" : "-"));
    if (trail.Last.size() > 12)
        trail.Last.pop_front();
}

/**
 * TEMPORARY: log a seated NPC of this game's that becomes another game's copy here: its sit state, graph and fight now and 1 s later.
 * Cart drivers were gained back with the game's sit state and a standing graph; this shows whether becoming a copy did that.
 *
 * @param apActor The NPC, this game's own reference; null or dead is ignored.
 * @param acpHow How it became a copy, for the line.
 */
void LogBecomingCopy(Actor* apActor, const char* acpHow) noexcept
{
    // Only one the game has seated (or asleep): NPCs become copies many times a session.
    if (!apActor || apActor->IsDead() || apActor->actorState.SitSleepState() == 0)
        return;
    spdlog::info("SeatDiag: NPC {:X} becomes a copy here ({}): {}", apActor->formID, acpHow, SeatText(apActor));
    WatchSeat(apActor->formID, fmt::format("{} s after becoming a copy ({})", kBecomingCopyRecheck.count(), acpHow), kBecomingCopyRecheck);
}

/**
 * TEMPORARY: log a cart idle performed on an NPC this game runs, and after an exit the NPC's state 5 s later.
 * A quest waiting for a driver's ExitCartEnd stalled; this shows whether the graph took the exit and whether a fight was on.
 *
 * @param apActor The NPC; null is ignored.
 * @param acpEvent The action's graph event, such as IdleCartDriverExit; other events are ignored.
 * @param aTaken Whether the graph took it.
 */
void NoteCartIdle(Actor* apActor, const char* acpEvent, bool aTaken) noexcept
{
    const std::string_view cEvent = acpEvent ? acpEvent : "";
    // Not the player, a prisoner of the same ride.
    if (!apActor || apActor == PlayerCharacter::Get() || !cEvent.starts_with(kCartIdlePrefix))
        return;

    const char* cpOutcome = aTaken ? "taken" : "refused";
    {
        std::scoped_lock _{s_seatLock};
        if (s_cartIdlesSaid.size() > kMaxCartIdlesHeld)
            s_cartIdlesSaid.clear();
        const auto cNow = std::chrono::steady_clock::now();
        auto& said = s_cartIdlesSaid[fmt::format("{:X} {} {}", apActor->formID, cEvent, cpOutcome)];
        if (cNow < said)
            return;
        said = cNow + kCartIdleQuietTime;
    }

    // This can run off the main thread, so the NPC is read on the next main update.
    WatchSeat(apActor->formID, fmt::format("after this game ran '{}' on it ({})", cEvent, cpOutcome), std::chrono::steady_clock::duration::zero());
    if (aTaken && cEvent.find(kExitMark) != std::string_view::npos)
        WatchSeat(apActor->formID, fmt::format("{} s after '{}'", kCartExitRecheck.count(), cEvent), kCartExitRecheck);
}

void NoteOwnAction(uint32_t aFormId, const char* acpEvent, bool aTaken) noexcept
{
    std::scoped_lock _{s_trailLock};
    const auto it = s_ownActions.find(aFormId);
    if (it == s_ownActions.end() || std::chrono::steady_clock::now() >= it->second.Until)
        return;
    it.value().Counts[std::string(acpEvent && *acpEvent ? acpEvent : "?") + (aTaken ? "+" : "-")]++;
}

void Run(World& aWorld) noexcept
{
    RunGainedMoving();
    RunGainedInFurniture();
    RunTakeoverDiag(aWorld);
}
} // namespace Takeover
