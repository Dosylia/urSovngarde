#pragma once

#include <Structs/VRPose.h>

#include <chrono>

struct Actor;
struct PlayerCharacter;

//! Syncs the pose of VR players: spine, head, arms and hands always.
//! Hips, thighs, calves and feet too when the sender runs a body-tracking plugin (SkyrimVR FBT); the receiver needs nothing installed.
//!
//! Local side: reads the root-relative bone rotations of the player's skeleton (driven by VRIK from the headset and controllers).
//! Remote side: once per frame, at the renderer's frame end, the remote skeleton is posed from the latest interpolated pose.
//! Writing from the animation job threads would let the renderer read half-written bones.
namespace VRBodySync
{
//! Renderer frame end (BSGraphics StopTimer), once per frame; it works only on the game's main thread, so a loading screen's frames, which end on another, do nothing.
void OnFrameEnd() noexcept;
//! The start of a frame, on the main thread: weapon bodies found at the last frame end go in the world here.
void AddPendingWeaponBodies() noexcept;
//! How far a body's pelvis stands over its lower foot, and where the pelvis is. False for a body with no such bones.
bool BodyPelvisHeight(Actor* apActor, float& aHeight, glm::vec3& aPelvis) noexcept;

//! The other player's weapon (on their copy FormId, Side 0 left / 1 right) met one of this player's HIGGS bodies.
struct Clash
{
    uint32_t FormId = 0;
    uint8_t Side = 0;
    //! This player's hand that met it: 0 left, 1 right, 2 not known.
    uint8_t OwnSide = 2;
    glm::vec3 Point{};
    //! Game units a second.
    float Speed = 0.f;
    //! Whether its sound was played.
    bool Heard = false;
    //! True when the two started touching (felt, heard and sent).
    //! False when they are still touching (only weighed by the defender's rule).
    bool Start = true;
    //! How far the HIGGS body that met it was from that hand's node.
    float HandDistance = 0.f;
    //! What met it can parry: a weapon or shield in that hand, or something held up with HIGGS.
    //! A bare or spell hand cannot, so such a touch is not felt, heard, sent nor weighed by the defender's rule.
    bool Parries = false;
};
//! The next clash seen at a frame end, felt and heard as it is taken when it is a meeting; false when there is none.
bool TakeClash(Clash& aOut) noexcept;
//! A clash the other player saw on one of this player's weapons: felt on the hand holding it (0 left, 1 right).
void PulseClashHaptics(uint8_t aSide) noexcept;
/**
 * Move a dead body whose owner has it elsewhere to where the owner has it, by moving its ragdoll, which it is drawn from.
 * A living NPC knocked down here is moved only right after its owner carried it.
 * Every rigid body moves by the same offset, when it lies more than 64 units away across the ground, or more than 256 below (at most twice a second).
 * One that lay that deep is put back up once only, until its owner has it somewhere else.
 * A copy made here whose ragdoll lies deep under the ground and still drops is not moved but switched off (FallStop).
 *
 * @param apActor The body's copy.
 * @param acWanted Where its owner has it.
 * @return False when nothing was moved.
 */
bool PlaceCorpse(Actor* apActor, const glm::vec3& acWanted) noexcept;
/**
 * Forget what PlaceCorpse, its land asks, the fall stop and the owner's posing knew of a copy, so a new copy under the same id starts afresh.
 *
 * @param aFormId The copy.
 */
void ForgetCorpse(uint32_t aFormId) noexcept;
/**
 * List the names of the nodes in an actor's 3D whose name contains a part, in any case, for checks that cannot look at the screen (the rig).
 *
 * @param apActor The actor.
 * @param acpPart The part of the name to look for.
 * @param aMax The most names listed.
 * @param aCount Receives how many nodes have such a name in all.
 * @return The names, comma separated; empty when there is none.
 */
std::string NodesNamedLike(Actor* apActor, const char* acpPart, size_t aMax, size_t& aCount) noexcept;
/**
 * Log the local player's nodes named like an arrow (VR, first and third person) when their names, parents or hidden flags change.
 * Measurement only: where the game keeps the arrow taken from the quiver and the one on the string.
 * It walks the nodes at most every 200 ms.
 *
 * @param apPlayer The local player.
 * @param aAttackState The player's attack state, written in the line.
 */
void LogLocalArrowNodes(PlayerCharacter* apPlayer, uint32_t aAttackState) noexcept;
//! Measurement: the heading sent for this player against the headset's yaw and the VRIK body's facing (from the thighs).
//! Sampled ten times a second, one `HeadingDiag:` line every 30 s.
void NoteHeading(PlayerCharacter* apPlayer) noexcept;
//! An arrow held in a hand, not on the string: which hand, and where the arrow model sits in the space of its third-person bone.
struct ArrowHold
{
    bool InHand = false;
    //! 0 left, 1 right.
    uint8_t Side = 1;
    glm::vec3 Offset{};
    glm::quat Rotation{1.f, 0.f, 0.f, 0.f};
};
//! The arrow the local player holds in a hand, as the last pose capture found it (at most ten times a second).
ArrowHold LocalArrowHold() noexcept;
//! This copy has an arrow on its bow string, or in a hand (acHold.InHand), or neither (NotifyArrowNocked).
//! The arrow is laid from the string hand to the bow hand, or where the owner holds it, each frame.
//! The game's flat attachment puts it anywhere on a hand posed from VR.
void SetArrowNocked(uint32_t aFormId, bool aNocked, const ArrowHold& acHold = {}) noexcept;
//! Whether this copy has an arrow attached by SetArrowNocked, on the string or in a hand.
bool HasCopyArrow(uint32_t aFormId) noexcept;
//! Where the local player's hand is in the world, left (0) or right (1): the first-person hand, which follows the controller.
bool LocalHandPosition(uint8_t aSide, glm::vec3& aOut) noexcept;
//! Whether this player's HIGGS bodies, or what they hold, touched another player's weapon body at that point in the last half second.
//! A hit there landed on the weapon, not on its owner.
bool IsWeaponTouchAt(const glm::vec3& acPoint) noexcept;
//! Whether one of this player's blades rests on a blade of that copy (the blade stop), now or in the last 300 ms.
//! The hit point must also lie along where the hand holds that blade; such a blade never reached the other player.
//! With no point (zero or not a number), any blade resting on his counts.
bool IsBladeStoppedAt(uint32_t aCopyFormId, const glm::vec3& acPoint) noexcept;
//! The game's sparks of a blade on metal, at a clash's point, for a second; false when none were made.
bool PlayClashSparks(const glm::vec3& acPoint) noexcept;
//! The game's blade-block sound, at a clash's point; false when it could not be played.
bool PlayClashSound(const glm::vec3& acPoint) noexcept;

//! Reads the player's VR pose in the body's frame; aOutHeading is the heading to send with it, the body's facing when known.
bool CaptureLocalPose(PlayerCharacter* apPlayer, VRPose& aOutPose, float& aOutHeading) noexcept;

//! The last pose CaptureLocalPose read, to send again while the game shows another body; false when it shows the same one.
bool LastLocalPose(PlayerCharacter* apPlayer, VRPose& aOutPose) noexcept;



//! The pose of a dead NPC this machine owns, so the other players see it slump and get dragged as it does here.
//! Upper body, and the legs when the skeleton has them.
//! Returns false, leaving the pose empty, when the body has not moved since the last send.
bool CaptureBodyPose(Actor* apActor, VRPose& aOutPose) noexcept;
/**
 * Read the pose of a living NPC this machine owns while one of this player's HIGGS hands holds it, so the other players see what the hand does to it.
 * Upper body, and the legs when the skeleton has them; not where it stands, which its movement sends.
 *
 * @param apActor The NPC.
 * @param aOutPose Set to its bones, relative to its 3D root.
 * @return False, leaving the pose empty, when it has no humanoid skeleton.
 */
bool CaptureHeldPose(Actor* apActor, VRPose& aOutPose) noexcept;
//! How long after a hand lets go of a living NPC its owner still sends its bones, while the body goes back to its animation.
constexpr std::chrono::milliseconds cHeldPoseAfter{1000};
/**
 * Tell how long one of this player's HIGGS hands has held a living actor without letting go.
 * Holds are read right before Havok's step, where HIGGS's grab can be read safely, and noted at the frame end, about every 30 ms.
 *
 * @param aFormId The actor.
 * @return The time since the hand closed on it; zero when no hand of this player's holds it now.
 */
std::chrono::milliseconds HeldByThisPlayerFor(uint32_t aFormId) noexcept;
/**
 * Check whether one of this player's HIGGS hands holds a living actor now, or let go of it a short time ago.
 *
 * @param aFormId The actor.
 * @param aAfter How long after the hand let go it still counts.
 * @return True while held, and for aAfter after the hand let go.
 */
bool WasHeldByThisPlayerWithin(uint32_t aFormId, std::chrono::milliseconds aAfter) noexcept;
//! Watch a dead body this client does not own for signs of being handled here.
//! True once per grab, after a third of a second of motion; the caller then asks for the body so that this side sends it.
//! acOwnerPosition is where the owner's updates put it: motion that follows those is the owner's, not a hand here.
bool IsRemoteBodyGrabbedHere(Actor* apActor, const glm::vec3& acOwnerPosition) noexcept;

//! Weapon touch: a controller pulse when your blade or your hand meets somebody else's weapon.
//!
//! Driven from the game thread once per frame, around the loop that already walks every tracked actor.
//! Call BeginWeaponTouch, then ConsiderForWeaponTouch for each actor, then EndWeaponTouch.
//! Works against NPCs and other players' copies alike, since the copy's weapon is a node like any other.
void BeginWeaponTouch() noexcept;
void ConsiderForWeaponTouch(Actor* apActor) noexcept;
void EndWeaponTouch() noexcept;

//! TEMPORARY: a pose as it arrives for a remote player's copy, for the PoseFlipDiag line (a copy flipping between two poses).
void NoteReceivedPose(uint32_t aFormId, uint64_t aTick, const VRPose& acPose) noexcept;
/**
 * Give a copy the pose its owner had, drawn at each frame end until the next one; a pose without data clears it.
 *
 * @param apActor The copy.
 * @param acPose The pose.
 * @param aShownTick The moment of its owner's game the pose is of, on the server's clock.
 */
void SetRemotePose(Actor* apActor, const VRPose& acPose, double aShownTick) noexcept;
void ClearRemotePose(uint32_t aFormId) noexcept;

//! Where this player's held spell goes now, in the game's angles.
//! From any thread, each frame; it goes out with the pose while it keeps coming.
void NoteSpellAim(float aZAngle, float aXAngle) noexcept;
//! Where the held spell of another player's copy goes, if its owner sends that. From any thread.
bool CopySpellAim(uint32_t aFormId, float& aZAngle, float& aXAngle) noexcept;

//! A cheap fingerprint of the local transforms of the first nodes below an actor's 3D root; 0 when the actor has no 3D.
//! Equal fingerprints across frames on a moving body mean its animation graph is not advancing.
uint64_t SkeletonMotionFingerprint(Actor* apActor) noexcept;
/**
 * Work out how far a position is from where the player is looking, to tell whether they are looking at it.
 *
 * @param acPosition A position in the game's world.
 * @return The angle in degrees, 0 dead centre; -1 without the headset's node; 180, straight behind, when its numbers are broken.
 */
float HeadsetAngleTo(const NiPoint3& acPosition) noexcept;

/**
 * Find where the player's head is and which way it faces, to place other players' voices around it.
 *
 * @param aPosition Set to where the head is in the game's world.
 * @param aForward Set to which way it faces.
 * @param aRight Set to which way is its right.
 * @return False when the headset cannot be read; the three values are then left as they were.
 */
bool HeadsetPose(glm::vec3& aPosition, glm::vec3& aForward, glm::vec3& aRight) noexcept;

//! Whether the game has moved the VR rig away from the player, as the world map does (to its camera, ~107000 units).
//! Bounded by distance, not by the menu: the rig is not back yet when the map reports itself closed.
bool IsRigParked(const PlayerCharacter* apPlayer) noexcept;

/**
 * Whether a weapon hangs first in one of the sheaths a right-hand weapon is put in (sword, dagger, axe, mace, back), as the game's draw moves it from there.
 * The draw moves the sheath's first child slot only, so a scabbard ("Scb") or an empty first slot does not count.
 * A skeleton's weapon styles (XPMSE: sword on the back, left hip, ...) move these same nodes under another parent, so the names find the sheath in every style.
 *
 * @param apActor The actor.
 * @return True when such a sheath's first slot holds a weapon; false without one, or without 3D.
 */
bool HasWeaponInSheath(Actor* apActor) noexcept;

/**
 * Whether a bow hangs first in the node a bow is put away on, as HasWeaponInSheath tells it for the weapons that are swung.
 *
 * @param apActor The actor.
 * @return True when it does; false without one, or without 3D.
 */
bool HasBowInSheath(Actor* apActor) noexcept;

/**
 * Whether a weapon hangs below an attach node, found by the form id its 3D is named with ("Weapon  (00012EB7)").
 *
 * @param apAttach The attach node, or null.
 * @param aFormId The weapon's form id.
 * @return True when one of the node's children carries that form id in its name.
 */
bool AttachHolds(void* apAttach, uint32_t aFormId) noexcept;

//! TEMPORARY: one line about an actor's 3D for the invisible-copy diagnosis.
//! It lists the root, its children, and the skeleton root's world scale and position.
std::string DescribeBody(Actor* apActor) noexcept;
} // namespace VRBodySync
