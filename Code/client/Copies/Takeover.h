#pragma once

#include <optional>

struct World;
struct Actor;
struct InterpolationComponent;

//! What happens to an NPC as this game takes it over from another game.
namespace Takeover
{
//! An NPC gained while its owner's reports had it moving: half a second later its legs are stopped if this game's AI has it standing.
//! Standing, that AI never had it moving, so it never stops the legs, and they would hold a stride until its next move.
void NoteGainedMoving(Actor* apActor, const InterpolationComponent* apInterpolation) noexcept;
//! TEMPORARY: what a living NPC carries over from being a copy, read as it is gained and 3 s later, how far from its last owner's newest report it is gained, and its action trail.
void LogGain(Actor* apActor, const InterpolationComponent* apInterpolation) noexcept;
//! TEMPORARY: the actions last replayed on an NPC gained just now, and what this game's AI performs on it in the next 6 s.
void LogTrailAtGain(const Actor* apActor, const char* acpHow) noexcept;
//! TEMPORARY: one action replayed on an NPC copy, and whether its graph took it.
void NoteReplay(uint32_t aFormId, const char* acpEvent, bool aTaken) noexcept;
//! TEMPORARY: one action this game's AI performed, kept for an NPC gained in the last 6 s.
void NoteOwnAction(uint32_t aFormId, const char* acpEvent, bool aTaken) noexcept;

/**
 * TEMPORARY: log a seated NPC of this game's that becomes another game's copy here: its sit state, graph and fight now and 1 s later.
 * Cart drivers were gained back with the game's sit state and a standing graph; this shows whether becoming a copy did that.
 * Main thread only.
 *
 * @param apActor The NPC, this game's own reference; null or dead is ignored.
 * @param acpHow How it became a copy, for the line.
 */
void LogBecomingCopy(Actor* apActor, const char* acpHow) noexcept;

/**
 * TEMPORARY: log a cart idle performed on an NPC this game runs, and after an exit the NPC's state 5 s later.
 * A quest waiting for a driver's ExitCartEnd stalled; this shows whether the graph took the exit and whether a fight was on.
 * Any thread: the NPC is read on the next main update.
 *
 * @param apActor The NPC; null is ignored.
 * @param acpEvent The action's graph event, such as IdleCartDriverExit; other events are ignored.
 * @param aTaken Whether the graph took it.
 */
void NoteCartIdle(Actor* apActor, const char* acpEvent, bool aTaken) noexcept;

/**
 * Note that a copy here used a piece of furniture, which this game's AI or an idle replayed on it made it do.
 * Read when this game gains the NPC (NoteGainedInFurniture).
 *
 * @param aFormId The copy's form id.
 * @param aFurnitureId The furniture reference's form id.
 */
void NoteCopyFurniture(uint32_t aFormId, uint32_t aFurnitureId) noexcept;

/**
 * Note an action replayed on an NPC copy, for whether it leaves the copy in a furniture's idle.
 * A copy sent to a game late is put straight into the idle its owner last reported, without using any furniture here.
 * Read when this game gains the NPC (NoteGainedInFurniture).
 *
 * @param aFormId The copy's form id.
 * @param acpEvent The action's graph event.
 */
void NoteReplayedIdle(uint32_t aFormId, const char* acpEvent) noexcept;

/**
 * Note an NPC gained whose copy here used a piece of furniture, or was put into a furniture's idle by a replay, and sits in it by its graph alone.
 * Its graph is sent the furniture's exit a moment later, here and in the other games.
 * An NPC gained while the game has it seated is watched for a few seconds, and sent the exit if this game's AI takes its seat and leaves its graph in the idle.
 * So is one gained standing in an idle while its owner's reports had it moving, if its graph goes on holding the idle.
 *
 * @param apActor The NPC gained, still a copy here.
 * @param apInterpolation Its copy's movement, for its owner's last speed; null when it has none.
 */
void NoteGainedInFurniture(Actor* apActor, const InterpolationComponent* apInterpolation) noexcept;

/**
 * Check whether an NPC sits in its furniture by its graph alone: its graph is animation-driven while the game has no sit state.
 * A copy sent to a game late sits so, put straight into the idle its owner last reported.
 *
 * @param apActor The NPC.
 * @return True when its graph holds a furniture's idle the game does not know of.
 */
bool SitsByGraphAlone(Actor* apActor) noexcept;

/**
 * Read whether an NPC's graph is driven by its animation, as in a furniture's idle.
 *
 * @param apActor The NPC.
 * @return The graph's bAnimationDriven; nothing when its graph has no such variable.
 */
std::optional<bool> GraphAnimationDriven(Actor* apActor) noexcept;

/**
 * Send an NPC's graph the events that leave a furniture's idle, until one is taken.
 *
 * @param apActor The NPC.
 * @return The event its graph took; null when it took none.
 */
const char* LeaveFurnitureIdle(Actor* apActor) noexcept;

//! Each frame: the stops, resets and readings that are due.
void Run(World& aWorld) noexcept;
} // namespace Takeover
