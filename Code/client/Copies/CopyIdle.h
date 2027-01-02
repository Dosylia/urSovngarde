#pragma once

/**
 * Has the copies of NPCs get up once their owner's game has them on their feet.
 * An NPC that sat or slept in this game when another game's NPC took its place keeps that idle in its graph: its owner never sends a way out of a chair it is not in.
 * One that went down gets its owner's end of the kneeling while it still lies in its ragdoll, and its graph refuses it.
 * Either then slides about seated or kneeling for as long as it stays a copy.
 * Here the copy's body is compared with what its owner reports, and its graph is sent the way up (CopyIdleRule).
 */
namespace CopyIdle
{
/**
 * Look at the copies' bodies, four times a second; between frames on the main thread, from the main loop.
 */
void Update() noexcept;
} // namespace CopyIdle
