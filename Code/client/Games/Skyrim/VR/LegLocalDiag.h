#pragma once

#include <cstdint>

struct NiTransform;
struct Actor;

/**
 * TEMPORARY: whether the walk animation still moves a posed copy's legs underneath the pose replay, while the copy travels.
 * The replay writes the bones' world transforms back after the game's update; this asks whether the left calf's local transforms,
 * the animation's own output, still change from one frame end to the next, on the node and on its flattened bone.
 * One line per copy every 5 s.
 */
namespace LegLocalDiag
{
/**
 * Count one frame end at which a live copy of another player is posed, before the pose is written.
 *
 * @param apActor The copy; its place, and whether the game runs it in high process, go into the window's line.
 * @param apNodeLocal The calf node's local transform, null without a node.
 * @param apEntryLocal The calf's flattened bone local transform, null without one.
 * @param aX Where the copy stands, across the world.
 * @param aY The same, along the other ground axis.
 */
void Note(const Actor* apActor, const NiTransform* apNodeLocal, const NiTransform* apEntryLocal, float aX, float aY) noexcept;

/**
 * Note where the left foot is against the pelvis once the frame end has written the pose.
 *
 * @param aFormId The copy's form id.
 * @param aX The foot's position minus the pelvis's, across the world.
 * @param aY The same, along the other ground axis.
 * @param aZ The same, in height.
 */
void NoteFoot(uint32_t aFormId, float aX, float aY, float aZ) noexcept;
} // namespace LegLocalDiag
