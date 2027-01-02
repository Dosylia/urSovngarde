#pragma once

/**
 * Has the copies of NPCs stand when their owner's game reports them standing.
 * The end of a walk reaches a copy as an action, once; one that refuses it or never gets it walks on the spot.
 * Here a copy's own feet are read against its pelvis, and its graph is sent the stop it missed (CopyStrideRule).
 * One that glides with still legs is not started: the game crashed in its movement code after a start sent to a copy this way.
 * Only copies close to the player and on their feet; player copies and bodies posed by hand are left alone.
 */
namespace CopyStride
{
/**
 * Look at the copies' legs, ten times a second; between frames on the main thread, from the main loop.
 */
void Update() noexcept;
} // namespace CopyStride
