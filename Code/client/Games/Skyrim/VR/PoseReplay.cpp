#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/VR/PoseReplay.h>
#include <Games/Skyrim/VR/Rebase.h>
#include <Games/Skyrim/NetImmerse/NiGlm.h>
#include <Games/Skyrim/NetImmerse/NiLayout.h>

#include <Actor.h>
#include <Helpers/PatchCheck.h>

#include <atomic>
#include <shared_mutex>
#include <unordered_map>

namespace PoseReplay
{
namespace
{
/**
 * One copy's transforms, as the last frame end left them.
 */
struct Kept
{
    //! The copy's 3D root at that frame end.
    void* pRoot = nullptr;
    //! Where that root was in the world at that frame end, so the transforms follow it wherever the game places it next.
    NiTransform RootAtKeep{};
    //! False for a body whose place the frame end sets itself: its transforms go back where they were in the world.
    bool FollowRoot = true;
    //! Its transforms, each with its check.
    Writes Transforms;
    //! Kept again at the current frame end.
    bool Fresh = false;
    // TEMPORARY (PoseKeepDiag): the counts of PoseReplay::Updates, added to by the update jobs.
    std::atomic<uint32_t> Rewritten{0};
    std::atomic<uint32_t> DuringFrameEnd{0};
    std::atomic<uint32_t> RootUnusable{0};
    std::atomic<uint32_t> Other3D{0};
    std::atomic<uint32_t> WritesSkipped{0};
};

// Written at the frame end, read by the game's update jobs while the frame is drawn.
std::shared_mutex s_lock;
std::unordered_map<uint32_t, Kept> s_kept;
// How many copies are kept, read without the lock so the game's update of every other actor costs one load.
std::atomic<size_t> s_keptCount{0};
// True from StartFrameEnd to FinishFrameEnd, under s_lock: the frame end is writing the poses, so the game's update jobs write nothing then.
bool s_frameEndRunning = false;

/**
 * Read a node's world transform.
 *
 * @param apNode The node.
 * @return Its world transform.
 */
const NiTransform& RootWorld(void* apNode) noexcept
{
    return *reinterpret_cast<const NiTransform*>(static_cast<uint8_t*>(apNode) + NiLayout::kWorldOffset);
}

/**
 * Convert the game's transform into the rebase math's terms.
 *
 * @param acTransform The game's transform.
 * @return The same transform for Rebase.
 */
Rebase::Transform ToRebase(const NiTransform& acTransform) noexcept
{
    return Rebase::Transform{ToGlm(acTransform.rotate), ToGlm(acTransform.translate), acTransform.scale};
}

/**
 * Convert a transform from the rebase math back into the game's form.
 *
 * @param acTransform The transform.
 * @return The same transform in the game's form.
 */
NiTransform FromRebase(const Rebase::Transform& acTransform) noexcept
{
    NiTransform result{};
    result.rotate = FromGlm(acTransform.Rotate);
    result.translate = NiPoint3(acTransform.Translate);
    result.scale = acTransform.Scale;
    return result;
}

/**
 * Write a copy's kept transforms again, if it still has the 3D they were taken from; a transform whose owner changed is left alone.
 * Each goes back to its place relative to the copy's root, wherever the game's update has just put the root: the pose stays, the body walks on.
 *
 * @param apActor The actor the game just updated.
 */
void WriteAgain(Actor* apActor) noexcept
{
    std::shared_lock lock(s_lock);
    const auto cIt = s_kept.find(apActor->formID);
    if (cIt == s_kept.end())
        return;
    Kept& kept = cIt->second;
    if (s_frameEndRunning)
    {
        ++kept.DuringFrameEnd;
        return;
    }
    // A copy whose 3D was replaced since the frame end has none of those bones any more.
    if (apActor->GetNiNode() != kept.pRoot)
    {
        ++kept.Other3D;
        return;
    }
    const Kept& cKept = kept;
    const Rebase::Transform cFrom = ToRebase(cKept.RootAtKeep);
    const Rebase::Transform cTo = ToRebase(RootWorld(cKept.pRoot));
    // A root caught halfway through a write would carry its mixed rotation into every bone: the game's own update is left as it is this time.
    if (cKept.FollowRoot && (!Rebase::IsUsable(cFrom) || !Rebase::IsUsable(cTo)))
    {
        ++kept.RootUnusable;
        return;
    }
    ++kept.Rewritten;
    for (const Write& write : cKept.Transforms)
    {
        // A value that is no clean transform is never written: it would be drawn, and posed on again at the next frame end.
        const Rebase::Transform cValue = ToRebase(write.Value);
        if (*write.pCheck == write.Expected && Rebase::IsUsable(cValue))
            *write.pTarget = cKept.FollowRoot ? FromRebase(Rebase::Onto(cValue, cFrom, cTo)) : write.Value;
        else
            ++kept.WritesSkipped;
    }
}

using TUpdate3D = bool(Actor*);
TUpdate3D* RealUpdate3D = nullptr;

/**
 * The game's update of an actor's 3D after it was moved, from its update jobs: a copy's pose is written again right after it.
 *
 * @param apActor The actor.
 * @return Whether the game updated the 3D.
 */
bool HookUpdate3D(Actor* apActor)
{
    const bool cUpdated = RealUpdate3D(apActor);
    if (cUpdated && apActor && s_keptCount.load(std::memory_order_acquire) > 0)
        WriteAgain(apActor);
    return cUpdated;
}
} // namespace

/**
 * At the start of the frame end: every copy kept so far is forgotten at FinishFrameEnd unless Keep keeps it again,
 * and nothing is written again until FinishFrameEnd, so the update jobs never write a bone the frame end is writing.
 */
void StartFrameEnd() noexcept
{
    // The lock waits for any write already under way; from here until FinishFrameEnd the update jobs write nothing.
    std::unique_lock lock(s_lock);
    s_frameEndRunning = true;
    for (auto& [formId, kept] : s_kept)
        kept.Fresh = false;
}

/**
 * Keep a posed copy's transforms for the game's next update of it.
 *
 * @param aFormId The copy's form id.
 * @param apRoot The copy's 3D root, which must still be its own when the transforms are written again.
 * @param aWrites The transforms, each with its check.
 * @param aFollowRoot True to write them back where they are on the body, wherever the game has since placed its root;
 *                    false to write them back where they were in the world, for a body whose place the frame end sets itself.
 */
void Keep(const uint32_t aFormId, void* apRoot, Writes aWrites, const bool aFollowRoot) noexcept
{
    std::unique_lock lock(s_lock);
    Kept& kept = s_kept[aFormId];
    kept.pRoot = apRoot;
    kept.RootAtKeep = RootWorld(apRoot);
    kept.FollowRoot = aFollowRoot;
    kept.Transforms = std::move(aWrites);
    kept.Fresh = true;
    s_keptCount.store(s_kept.size(), std::memory_order_release);
}

/**
 * At the end of the frame end, whichever way it returns: forget the copies not posed in it (gone, out of view, down),
 * and let the update jobs write the kept transforms again.
 */
void FinishFrameEnd() noexcept
{
    std::unique_lock lock(s_lock);
    std::erase_if(s_kept, [](const auto& acEntry) { return !acEntry.second.Fresh; });
    s_keptCount.store(s_kept.size(), std::memory_order_release);
    s_frameEndRunning = false;
}

/**
 * Forget every kept copy, for a frame end that poses none: under a loading screen, whose load may free the 3D they were taken from.
 * A new 3D can take an old one's address, and its nodes the old bones' addresses, so the checks of a kept write could pass on another node.
 */
void ForgetAll() noexcept
{
    std::unique_lock lock(s_lock);
    s_kept.clear();
    s_keptCount.store(0, std::memory_order_release);
}

/**
 * TEMPORARY (PoseKeepDiag): take a kept copy's update counts and start them again.
 *
 * @param aFormId The copy's form id.
 * @return The counts; all zero for a copy whose pose is not kept.
 */
Updates TakeUpdates(const uint32_t aFormId) noexcept
{
    std::shared_lock lock(s_lock);
    const auto cIt = s_kept.find(aFormId);
    if (cIt == s_kept.end())
        return {};
    Kept& kept = cIt->second;
    return Updates{kept.Rewritten.exchange(0), kept.DuringFrameEnd.exchange(0), kept.RootUnusable.exchange(0), kept.Other3D.exchange(0), kept.WritesSkipped.exchange(0)};
}
} // namespace PoseReplay

#ifdef SKYRIMVR
namespace
{
// The game's update of an actor's 3D after a move, read on the VR game at 0x1405E26A0, and its first bytes as read.
constexpr uintptr_t kUpdate3DOffset = 0x5E26A0;
constexpr std::initializer_list<uint8_t> kUpdate3DBytes{0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0xF6, 0x81, 0xE0, 0x00, 0x00, 0x00, 0x01};
} // namespace

static TiltedPhoques::Initializer s_poseReplayHooks(
    []()
    {
        // The game's update of an actor's 3D after a move (SE address unknown), read on the VR game at 0x1405E26A0:
        // it rebuilds the 3D when the actor's "3D update pending" bit (0x1 at +0xE0) is set, then clears it.
        // Its call from the actor update job (0x14070399F) runs while Main::Render draws the frame.
        auto* pUpdate3D = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr)) + kUpdate3DOffset;
        if (!PatchCheck::Is(pUpdate3D, kUpdate3DBytes))
        {
            spdlog::error("PoseReplay: the game's 3D update after a move is not where it was read ({}); a copy's pose can still flicker",
                          PatchCheck::Bytes(pUpdate3D, kUpdate3DBytes.size()));
            return;
        }
        PoseReplay::RealUpdate3D = reinterpret_cast<PoseReplay::TUpdate3D*>(pUpdate3D);
        TP_HOOK(&PoseReplay::RealUpdate3D, PoseReplay::HookUpdate3D);
    });
#endif
