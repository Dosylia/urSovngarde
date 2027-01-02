#pragma once

#include <glm/vec3.hpp>

#include <Audit/BodyMark.h>

#include <cstdint>

struct Actor;

/**
 * What an NPC's body shows in this game, read from its skeleton's nodes: where its feet are against its pelvis, how high its pelvis is, what its hands hold.
 * A copy's nodes are what its graph really drew, so these readings are the game's own, never a value received from the owner.
 * The nodes are found once per 3D, found again after this client moved or rebuilt the 3D, and checked by their type and name before each read.
 * Other bodies than the player's own are read between frames on the main thread only: in a frame the game's jobs change their 3D.
 */
namespace ShownBody
{
/** One reading of a body. */
struct Reading
{
    glm::vec3 Pelvis{};
    //! Each foot against the pelvis, in the pelvis's own frame, so turning on the spot does not move them: left, then right.
    float FootX[2]{};
    float FootY[2]{};
    //! How high the pelvis is over the lower foot: about 70 standing, less sitting, little lying.
    float PelvisAboveFoot{};
    //! How long its left leg is, from the hip over the knee to the foot, however it is bent; 0 for a skeleton without one.
    float LegLength{};
    //! Something hangs in the right hand's weapon node, or in the left's shield node.
    bool RightHandHolds{};
    bool LeftHandHolds{};
    //! A weapon hangs first in one of the sheaths a right-hand weapon is put in.
    bool WeaponInSheath{};
};

/**
 * Read what an actor's body shows now.
 *
 * @param apActor The actor, with its 3D.
 * @param aOut The reading.
 * @return False when it has no 3D or no humanoid skeleton.
 */
bool Read(Actor* apActor, Reading& aOut) noexcept;

/**
 * Read where an actor's neck, hands, hips and feet are now.
 *
 * @param apActor The actor, with its 3D.
 * @param aOut The joints.
 * @return False when it has no 3D or no humanoid skeleton.
 */
bool ReadJoints(Actor* apActor, BodyMark::Joints& aOut) noexcept;

/**
 * Drop the nodes kept for bodies not read since the last call: they unloaded or left.
 */
void ForgetUnread() noexcept;

/**
 * Drop every body's nodes: a loading screen frees them.
 */
void ForgetAll() noexcept;
} // namespace ShownBody
