#include <TiltedOnlinePCH.h>

#include <Audit/BodyAudit.h>
#include <Audit/ShownBody.h>

#include <AuditKinds.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Games/Skyrim/VR/VRBodySync.h>
#include <PlayerCharacter.h>
#include <Services/AuditService.h>
#include <World.h>

#include <cmath>
#include <unordered_map>

namespace BodyAudit
{
namespace
{
//! Each copy's last reading near a mark, by form id; only the drawing thread uses it.
std::unordered_map<uint32_t, BodyMark::Frame> s_lastOfCopies;
#ifdef SKYRIMVR
//! The own body's last reading near a mark; only the game's update uses it.
std::optional<BodyMark::Frame> s_lastOwn;
#endif

/**
 * Name the audit kind of a joint.
 *
 * @param aJoint The joint.
 * @return Its kind.
 */
uint16_t KindOf(const size_t aJoint) noexcept
{
    switch (aJoint)
    {
    case BodyMark::kNeck: return AuditKinds::kBodyNeck;
    case BodyMark::kLeftHand:
    case BodyMark::kRightHand: return AuditKinds::kBodyHands;
    case BodyMark::kHips: return AuditKinds::kBodyHips;
    default: return AuditKinds::kBodyFeet;
    }
}

/**
 * Send a body's joints at a mark.
 *
 * @param aFormId The body.
 * @param acAtMark Its joints, at the mark.
 * @param aLegsDriven Whether its owner's trackers drive its legs.
 */
void Send(const uint32_t aFormId, const BodyMark::Frame& acAtMark, const bool aLegsDriven) noexcept
{
    const auto cTick = static_cast<uint64_t>(acAtMark.Tick);
    for (size_t joint = 0; joint < acAtMark.Joints.size(); ++joint)
    {
        const glm::vec3& cAt = acAtMark.Joints[joint];
        const glm::vec3& cMoves = acAtMark.Velocities[joint];
        const auto cOverHips = std::lround(cAt.z - acAtMark.Joints[BodyMark::kHips].z);
        AuditService::NoteFormEvent(KindOf(joint), aFormId, AuditKinds::BodyPointKey(AuditKinds::MarkOf(cTick), joint), false, cTick,
                                    {std::lround(cAt.x), std::lround(cAt.y), std::lround(cAt.z), aLegsDriven ? 1 : 0, cOverHips, std::lround(cMoves.x), std::lround(cMoves.y),
                                     std::lround(cMoves.z)});
    }
}

#ifdef SKYRIMVR
/**
 * Tell whether this player's body is the one the others are shown: no menu open, no map, no load.
 *
 * @param apPlayer The player, or null.
 * @return True when it is.
 */
bool IsOwnBodyShown(const PlayerCharacter* apPlayer) noexcept
{
    const UI* pUI = UI::Get();
    return apPlayer && pUI && pUI->numPausesGame == 0 && !IsPausingMenuOpen() && !IsOptionalMenuOpenUnpaused() && !VRBodySync::IsRigParked(apPlayer);
}
#endif
} // namespace

/**
 * Take a player's copy as the last frame drew it; at a mark, its joints go with the next audit report.
 * Only on the thread that draws.
 *
 * @param aFormId The copy.
 * @param acDrawn Its joints, and the moment of its owner's game they show.
 * @param aLegsDriven Whether the owner's trackers drive its legs; without them it walks by its own animation.
 */
void NoteCopy(const uint32_t aFormId, const BodyMark::Frame& acDrawn, const bool aLegsDriven) noexcept
{
    if (!BodyMark::IsNearMark(acDrawn.Tick))
    {
        s_lastOfCopies.erase(aFormId);
        return;
    }
    if (const auto cLast = s_lastOfCopies.find(aFormId); cLast != s_lastOfCopies.end())
        if (const std::optional<BodyMark::Frame> cAtMark = BodyMark::AtMark(cLast->second, acDrawn))
            Send(aFormId, *cAtMark, aLegsDriven);
    s_lastOfCopies[aFormId] = acDrawn;
}

#ifdef SKYRIMVR
/**
 * Read this game's own player's body; at a mark, its joints go with the next audit report.
 * Only in the game's update, where the body is read to be sent (VRBodySync::CaptureLocalPose), so both have the same moment.
 * Left out while a menu is open or the rig is away: the game then shows another body, and the others see the pose from before.
 */
void NoteOwnBody() noexcept
{
    BodyMark::Frame now{static_cast<double>(World::Get().GetTick()), {}, {}};
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!BodyMark::IsNearMark(now.Tick) || !IsOwnBodyShown(pPlayer) || !ShownBody::ReadJoints(pPlayer, now.Joints))
    {
        s_lastOwn.reset();
        return;
    }
    if (s_lastOwn)
        if (const std::optional<BodyMark::Frame> cAtMark = BodyMark::AtMark(*s_lastOwn, now))
            Send(pPlayer->formID, *cAtMark, false);
    s_lastOwn = now;
}
#endif
} // namespace BodyAudit
