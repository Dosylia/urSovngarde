#include <TiltedOnlinePCH.h>

#include <Copies/CopyStride.h>
#include <Copies/CopyStrideRule.h>

#include <Actor.h>
#include <Audit/LegSwing.h>
#include <Audit/ShownBody.h>
#include <Components.h>
#include <Copies/CloseCopies.h>
#include <Copies/ReportedValue.h>
#include <Copies/Takeover.h>
#include <Helpers/GameScreens.h>
#include <Helpers/PerfScope.h>
#include <Helpers/Throttle.h>
#include <Systems/InterpolationSystem.h>

#include <unordered_map>

namespace
{
//! How often a copy's feet are read, and over how many readings its legs are judged.
constexpr auto cReadEvery = std::chrono::milliseconds(100);
constexpr uint32_t cReadingsPerWindow = 10;
//! How often the nodes of bodies no longer read are dropped, in turns.
constexpr uint32_t cTurnsBetweenCleanups = 100;

/** One copy's window now, and the windows before it. */
struct Stride
{
    LegSwing Legs;
    CopyStrideRule::Window Reported;
    CopyStrideRule::Watch Watch;
    //! Which way the body faced as the window began, in radians.
    float FirstHeading{};
    //! The turn it was last read in, so a copy no longer read is forgotten.
    uint32_t Turn{};
};

//! Each copy's stride, by form id.
std::unordered_map<uint32_t, Stride> s_strides;

/**
 * Send a copy's graph the stop of a walk.
 *
 * @param apCopy The copy.
 * @param acWindow What its legs did and its owner's game reported, for the log.
 */
void Stop(Actor* apCopy, const CopyStrideRule::Window& acWindow) noexcept
{
    static BSFixedString s_moveStop("moveStop");
    // A graph that was not walking refuses it: the feet only shifted the body's weight, and there is nothing to tell.
    if (apCopy->SendAnimationEvent(&s_moveStop))
        spdlog::info("CopyStride: copy {:X} walked on the spot (feet swing {:.0f}, its owner has it at no more than {:.0f} a second); stopped", apCopy->formID, acWindow.FeetSpan,
                     acWindow.Fastest);
}

/**
 * Tell whether a copy's legs are its walk's: not those of an idle, as a dance, a seat or a paired move, nor of swimming, riding or flying.
 *
 * @param apCopy The copy.
 * @return True when they are.
 */
bool IsOnItsLegs(Actor* apCopy) noexcept
{
    return InterpolationSystem::OnFoot(apCopy) && !apCopy->actorState.IsSwimming() && !Takeover::GraphAnimationDriven(apCopy).value_or(false);
}

/**
 * Read a copy's feet once more, and put its walk right when a window of readings is full.
 * A copy whose owner's game has it walking, in an idle, or that sits, sleeps, rides, swims or flies, is left alone, and so is one without a humanoid skeleton.
 *
 * @param apCopy The copy.
 * @param acInterpolation What its owner's game reports of it.
 * @param aTurn The turn now.
 */
void Look(Actor* apCopy, const InterpolationComponent& acInterpolation, const uint32_t aTurn) noexcept
{
    ShownBody::Reading reading;
    // An NPC that walks against a wall walks in its owner's game too.
    const bool cWalksAtOwner = ReportedValue::Boolean(apCopy, acInterpolation, "bInMoveState").value_or(false);
    if (cWalksAtOwner || !IsOnItsLegs(apCopy) || !ShownBody::Read(apCopy, reading))
        return;
    Stride& stride = s_strides[apCopy->formID];
    const float cSpeed = InterpolationSystem::ReportedGroundSpeed(apCopy->formID, acInterpolation);
    stride.Reported.Fastest = std::max(stride.Reported.Fastest, cSpeed);
    if (stride.Legs.Samples() == 0)
        stride.FirstHeading = apCopy->rotation.z;
    stride.Reported.Turned = std::max(stride.Reported.Turned, std::fabs(std::remainder(apCopy->rotation.z - stride.FirstHeading, glm::two_pi<float>())));
    stride.Legs.Add(reading.FootX, reading.FootY);
    stride.Turn = aTurn;
    if (stride.Legs.Samples() < cReadingsPerWindow)
        return;

    stride.Reported.FeetSpan = stride.Legs.Span();
    if (stride.Watch.Take(stride.Reported))
        Stop(apCopy, stride.Reported);
    stride.Legs = {};
    stride.Reported = {};
}

/**
 * Forget every copy, as a loading screen or a pause breaks what was read before it.
 * The bodies' nodes are kept over a pause, as finding them anew takes long; a loading screen frees them.
 */
void ForgetAll() noexcept
{
    if (GameScreens::IsLoading())
        ShownBody::ForgetAll();
    s_strides.clear();
}
} // namespace

namespace CopyStride
{
/**
 * Look at the copies' legs, ten times a second; between frames on the main thread, from the main loop.
 */
void Update() noexcept
{
    static Throttle s_read(cReadEvery);
    static uint32_t s_turn = 0;
    if (!s_read.TakeTurn())
        return;

    PerfCounterScope perfScope(PerfCounter::kCopyRepairs);
    ++s_turn;
    if (!CloseCopies::Visit([](Actor* apCopy, const InterpolationComponent& acInterpolation) { Look(apCopy, acInterpolation, s_turn); }))
        return ForgetAll();

    // One not read this turn was away, down or posed by hand: its windows start anew.
    std::erase_if(s_strides, [](const auto& acEntry) { return acEntry.second.Turn != s_turn; });
    if (s_turn % cTurnsBetweenCleanups == 0)
        ShownBody::ForgetUnread();
}
} // namespace CopyStride
