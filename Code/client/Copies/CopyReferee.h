#pragma once

#include <Copies/CopyRules.h>

/**
 * Judges every other player's copy this game draws against CopyRules, all the time, and logs what breaks.
 * A dead NPC's body that another game is moving is judged too, and logged as a "body" instead of a "copy".
 * Its "Referee:" lines are what rig scripts and the log reader check, so their wording is kept.
 * What it remembers of a copy stays through frames the copy is not posed; a new 3D starts it afresh.
 * Called at the renderer's frame end only.
 */
namespace CopyReferee
{
/**
 * Whether the bone lengths a copy must keep are still to be taken on this 3D (KeepRest).
 *
 * @param aFormId The copy.
 * @param apRoot Its 3D root.
 * @return True until KeepRest has been called for this copy on this root.
 */
[[nodiscard]] bool NeedsRest(uint32_t aFormId, const void* apRoot) noexcept;

/**
 * Take the bone lengths a copy must keep, and start watching it.
 * Called before the first pose is written to a 3D, so a copy posed wrong from its first frame is not taken as right.
 *
 * @param aFormId The copy.
 * @param apRoot Its 3D root.
 * @param acLengths Its bone lengths as the game animates it; 0 for one not measured, which Judge then takes at the first frame it is.
 * @param aNow The time of this frame end.
 * @param aBody True for a dead NPC's body, not a player's copy.
 */
void KeepRest(uint32_t aFormId, const void* apRoot, const CopyRules::Segments& acLengths, std::chrono::steady_clock::time_point aNow, bool aBody = false) noexcept;

/**
 * Judge one drawn copy at this frame end, and log each rule that has just broken or mended, and every 10 s the worst it read and what is still broken.
 *
 * @param aFormId The copy.
 * @param apRoot Its 3D root; a new one is measured afresh.
 * @param acMeasures What was measured on it now.
 * @param aNow The time of this frame end.
 * @param aBody True for a dead NPC's body, not a player's copy.
 */
void Judge(uint32_t aFormId, const void* apRoot, const CopyRules::Measures& acMeasures, std::chrono::steady_clock::time_point aNow, bool aBody = false) noexcept;

} // namespace CopyReferee
