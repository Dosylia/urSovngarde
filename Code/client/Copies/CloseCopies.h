#pragma once

#include <functional>

struct Actor;
struct InterpolationComponent;

/**
 * The NPC copies whose own animation the player sees: close by, up and about, and drawn by the copy's own graph.
 * The repairs that read a copy's graph or legs go through them (CopyStride, CopyIdle).
 * Main thread only, between frames.
 */
namespace CloseCopies
{
//! Given one copy and what its owner's game reports of it.
using Visitor = std::function<void(Actor*, const InterpolationComponent&)>;

/**
 * Visit each NPC copy close to the player that is alive, not thrown down and run fully here.
 * Left out are player copies, bodies a hand or a headset poses, and copies whose owner's graph is another one.
 *
 * @param acVisitor Called for each copy.
 * @return False when nothing of the world is shown, in a loading screen or a pause: what was read before it no longer counts.
 */
bool Visit(const Visitor& acVisitor) noexcept;
} // namespace CloseCopies
