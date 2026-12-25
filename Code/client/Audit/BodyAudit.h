#pragma once

#include <Audit/BodyMark.h>

#include <cstdint>

/**
 * What this game tells the sync audit of the VR players' bodies: where the neck, hands, hips and feet are, its own player's and each other player's copy's.
 * A copy is drawn a little behind its owner, so both are read for one same moment: each 2 s mark of the server's clock (AuditKinds::MarkOf), between the two readings around it.
 * The own body is read in the update that sends it, a copy's as the last frame really drew it, so what undoes a pose before it is drawn shows.
 * The server compares each copy's joints with its owner's of the same mark (AuditKinds::kBodyNeck and on); a flat player's body is posed by its animations and is not reported.
 */
namespace BodyAudit
{
/**
 * Take a player's copy as the last frame drew it; at a mark, its joints go with the next audit report.
 * Only on the thread that draws.
 *
 * @param aFormId The copy.
 * @param acDrawn Its joints, and the moment of its owner's game they show.
 * @param aLegsDriven Whether the owner's trackers drive its legs; without them it walks by its own animation.
 */
void NoteCopy(uint32_t aFormId, const BodyMark::Frame& acDrawn, bool aLegsDriven) noexcept;

#ifdef SKYRIMVR
/**
 * Read this game's own player's body; at a mark, its joints go with the next audit report.
 * Only in the game's update, where the body is read to be sent (VRBodySync::CaptureLocalPose), so both have the same moment.
 * Left out while a menu is open or the rig is away: the game then shows another body, and the others see the pose from before.
 */
void NoteOwnBody() noexcept;
#endif
} // namespace BodyAudit
