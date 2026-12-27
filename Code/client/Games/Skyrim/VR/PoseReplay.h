#pragma once

#include <NetImmerse/NiTransform.h>

#include <cstdint>
#include <vector>

/**
 * Keeps a VR player's pose on their copy until it is drawn.
 * The pose is written at the renderer's frame end, and the copy is placed there too; placing it marks its 3D for an update.
 * The game carries that update out in a job that runs while the next frame is drawn, rebuilding the bones from the animation.
 * At some frames the draw then shows the game's own stance instead of the pose: the copy flickers.
 * So the posed copy's transforms are kept at the frame end, and written again right after the game's update of that copy.
 */
namespace PoseReplay
{
/**
 * One transform to write again, with what must still hold for its memory to be the same object's.
 */
struct Write
{
    //! Where the transform lives.
    NiTransform* pTarget = nullptr;
    //! The transform as the frame end left it.
    NiTransform Value{};
    //! A pointer-sized word that names the owner (a node's vtable, a flattened bone's node), read before writing.
    void* const* pCheck = nullptr;
    //! What that word held at the frame end; a different value means the memory is no longer that bone's.
    void* Expected = nullptr;
};

using Writes = std::vector<Write>;

/**
 * At the start of the frame end: every copy kept so far is forgotten at FinishFrameEnd unless Keep keeps it again,
 * and nothing is written again until FinishFrameEnd, so the update jobs never write a bone the frame end is writing.
 */
void StartFrameEnd() noexcept;

/**
 * Keep a posed copy's transforms for the game's next update of it.
 *
 * @param aFormId The copy's form id.
 * @param apRoot The copy's 3D root, which must still be its own when the transforms are written again.
 * @param aWrites The transforms, each with its check.
 * @param aFollowRoot True to write them back where they are on the body, wherever the game has since placed its root;
 *                    false to write them back where they were in the world, for a body whose place the frame end sets itself.
 */
void Keep(uint32_t aFormId, void* apRoot, Writes aWrites, bool aFollowRoot) noexcept;

/**
 * At the end of the frame end, whichever way it returns: forget the copies not posed in it (gone, out of view, down),
 * and let the update jobs write the kept transforms again.
 */
void FinishFrameEnd() noexcept;

/**
 * Forget every kept copy, for a frame end that poses none: under a loading screen, whose load may free the 3D they were taken from.
 */
void ForgetAll() noexcept;

//! TEMPORARY (PoseKeepDiag): what the game's updates of one kept copy did since this was last taken.
struct Updates
{
    //! Updates after which the pose was written again.
    uint32_t Rewritten = 0;
    //! Updates that ended while a frame end was writing, so nothing was written after them.
    uint32_t DuringFrameEnd = 0;
    //! Updates after which the root could not be followed, so nothing was written.
    uint32_t RootUnusable = 0;
    //! Updates of a 3D other than the one the pose was kept from.
    uint32_t Other3D = 0;
    //! Single transforms left as the game had them: their check failed or their value was no clean transform.
    uint32_t WritesSkipped = 0;
};

/**
 * TEMPORARY (PoseKeepDiag): what the game's updates of a copy did since the last call, counted from zero again afterwards.
 *
 * @param aFormId The copy's form id.
 * @return The counts; all zero for a copy whose pose is not kept.
 */
[[nodiscard]] Updates TakeUpdates(uint32_t aFormId) noexcept;
} // namespace PoseReplay
