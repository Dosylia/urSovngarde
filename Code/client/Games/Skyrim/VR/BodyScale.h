#pragma once

/**
 * The size of another player's copy: the local scale its skeleton root needs so that the body's world size matches the sender's.
 */
namespace BodyScale
{
/**
 * Work out the local scale a copy's skeleton root needs, from how big the body should be and what the nodes above it scale by.
 * The scale above is the parent's own world scale, which the mod never writes, so it stays right while the game has not updated the body.
 *
 * @param aWantedWorld The body's size the sender has: its skeleton root's world scale.
 * @param aParentWorld The world scale of the skeleton root's parent.
 * @param aRootLocal The skeleton root's local scale now, kept when the parent's scale cannot be used.
 * @return The local scale to write.
 */
inline float RootLocalScale(const float aWantedWorld, const float aParentWorld, const float aRootLocal) noexcept
{
    return aParentWorld > 0.001f ? aWantedWorld / aParentWorld : aRootLocal;
}
} // namespace BodyScale
