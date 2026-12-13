#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/VR/LegLocalDiag.h>

#include <NetImmerse/NiTransform.h>
#include <Copies/CopyRemovalDiag.h>
#include <Actor.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>

namespace LegLocalDiag
{
namespace
{
constexpr auto kWindow = std::chrono::seconds(5);

/**
 * One copy's calf over the current window: the last values seen, and how often each changed.
 */
struct Window
{
    std::chrono::steady_clock::time_point Since{};
    uint32_t FrameEnds = 0;
    uint32_t NodeLocalChanged = 0;
    uint32_t EntryLocalChanged = 0;
    // How far the calf's local rotation turned from the window's first one, at most, in degrees.
    float NodeSwing = 0.f;
    float EntrySwing = 0.f;
    NiTransform FirstNodeLocal{};
    NiTransform FirstEntryLocal{};
    bool HasFirst = false;
    // How far the copy travelled over the ground in the window, and where it stood at the last frame end.
    float Travelled = 0.f;
    float LastX = 0.f;
    float LastY = 0.f;
    // The foot against the pelvis once the frame end is done: the smallest and largest of each axis.
    float FootLow[3]{1e9f, 1e9f, 1e9f};
    float FootHigh[3]{-1e9f, -1e9f, -1e9f};
    bool HasNode = false;
    bool HasEntry = false;
    bool HasLast = false;
    NiTransform LastNodeLocal{};
    NiTransform LastEntryLocal{};
};

std::unordered_map<uint32_t, Window> s_windows; // frame end only

/**
 * Tell whether two transforms differ by more than rounding.
 *
 * @param acLeft One transform.
 * @param acRight The other.
 * @return True when a rotation entry differs by more than 0.0005, or the translation by more than 0.01 units.
 */
bool Differs(const NiTransform& acLeft, const NiTransform& acRight) noexcept
{
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            if (std::fabs(acLeft.rotate.data[row][column] - acRight.rotate.data[row][column]) > 0.0005f)
                return true;
    return std::fabs(acLeft.translate.x - acRight.translate.x) > 0.01f || std::fabs(acLeft.translate.y - acRight.translate.y) > 0.01f ||
           std::fabs(acLeft.translate.z - acRight.translate.z) > 0.01f;
}

/**
 * Tell how far apart two rotations are.
 *
 * @param acLeft One rotation.
 * @param acRight The other.
 * @return The angle between them, in degrees.
 */
float DegreesBetween(const NiMatrix3& acLeft, const NiMatrix3& acRight) noexcept
{
    float trace = 0.f;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            trace += acLeft.data[row][column] * acRight.data[row][column];
    return std::acos(std::clamp((trace - 1.f) * 0.5f, -1.f, 1.f)) * 57.29578f;
}

/**
 * Write a copy's window to the log and start a new one.
 *
 * @param apActor The copy.
 * @param aWindow Its window.
 * @param aNow This frame end's time.
 */
void Flush(const Actor* apActor, Window& aWindow, const std::chrono::steady_clock::time_point aNow) noexcept
{
    float footSpan = 0.f;
    for (int axis = 0; axis < 3; ++axis)
        footSpan = std::max(footSpan, aWindow.FootHigh[axis] - aWindow.FootLow[axis]);
    spdlog::info("LegLocalDiag: copy {:X}, {} frame ends: its left calf's node local changed at {}{} and turned {:.0f} degrees at most, its flattened bone local at {}{} and {:.0f} degrees; "
                 "its left foot moved {:.0f} units against the pelvis as the frame end left it; the copy travelled {:.0f} units; {}",
                 apActor->formID, aWindow.FrameEnds, aWindow.NodeLocalChanged, aWindow.HasNode ? "" : " (no node)", aWindow.NodeSwing, aWindow.EntryLocalChanged,
                 aWindow.HasEntry ? "" : " (no flattened bone)", aWindow.EntrySwing, footSpan < 1e8f ? footSpan : -1.f, aWindow.Travelled, CopyRemovalDiag::DescribePlace(apActor));
    aWindow.Since = aNow;
    aWindow.FrameEnds = 0;
    aWindow.NodeLocalChanged = 0;
    aWindow.EntryLocalChanged = 0;
    aWindow.NodeSwing = 0.f;
    aWindow.EntrySwing = 0.f;
    aWindow.HasFirst = false;
    aWindow.Travelled = 0.f;
    std::fill(std::begin(aWindow.FootLow), std::end(aWindow.FootLow), 1e9f);
    std::fill(std::begin(aWindow.FootHigh), std::end(aWindow.FootHigh), -1e9f);
}
} // namespace

/**
 * Count one frame end at which a live copy of another player is posed, before the pose is written.
 *
 * @param apActor The copy; its place, and whether the game runs it in high process, go into the window's line.
 * @param apNodeLocal The calf node's local transform, null without a node.
 * @param apEntryLocal The calf's flattened bone local transform, null without one.
 * @param aX Where the copy stands, across the world.
 * @param aY The same, along the other ground axis.
 */
void Note(const Actor* apActor, const NiTransform* apNodeLocal, const NiTransform* apEntryLocal, const float aX, const float aY) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    Window& window = s_windows[apActor->formID];
    if (window.Since == std::chrono::steady_clock::time_point{})
        window.Since = cNow;

    window.HasNode = apNodeLocal != nullptr;
    window.HasEntry = apEntryLocal != nullptr;
    if (window.HasLast)
    {
        ++window.FrameEnds;
        window.Travelled += std::hypot(aX - window.LastX, aY - window.LastY);
        if (apNodeLocal && Differs(*apNodeLocal, window.LastNodeLocal))
            ++window.NodeLocalChanged;
        if (apEntryLocal && Differs(*apEntryLocal, window.LastEntryLocal))
            ++window.EntryLocalChanged;
    }
    if (!window.HasFirst)
    {
        window.HasFirst = true;
        if (apNodeLocal)
            window.FirstNodeLocal = *apNodeLocal;
        if (apEntryLocal)
            window.FirstEntryLocal = *apEntryLocal;
    }
    if (apNodeLocal)
        window.NodeSwing = std::max(window.NodeSwing, DegreesBetween(apNodeLocal->rotate, window.FirstNodeLocal.rotate));
    if (apEntryLocal)
        window.EntrySwing = std::max(window.EntrySwing, DegreesBetween(apEntryLocal->rotate, window.FirstEntryLocal.rotate));
    window.HasLast = true;
    window.LastX = aX;
    window.LastY = aY;
    if (apNodeLocal)
        window.LastNodeLocal = *apNodeLocal;
    if (apEntryLocal)
        window.LastEntryLocal = *apEntryLocal;

    if (cNow - window.Since >= kWindow)
        Flush(apActor, window, cNow);
}

/**
 * Note where the left foot is against the pelvis once the frame end has written the pose.
 *
 * @param aFormId The copy's form id.
 * @param aX The foot's position minus the pelvis's, across the world.
 * @param aY The same, along the other ground axis.
 * @param aZ The same, in height.
 */
void NoteFoot(const uint32_t aFormId, const float aX, const float aY, const float aZ) noexcept
{
    const auto it = s_windows.find(aFormId);
    if (it == s_windows.end())
        return;
    const float cAt[3]{aX, aY, aZ};
    for (int axis = 0; axis < 3; ++axis)
    {
        it->second.FootLow[axis] = std::min(it->second.FootLow[axis], cAt[axis]);
        it->second.FootHigh[axis] = std::max(it->second.FootHigh[axis], cAt[axis]);
    }
}
} // namespace LegLocalDiag
