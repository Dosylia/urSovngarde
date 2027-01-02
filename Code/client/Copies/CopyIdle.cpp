#include <TiltedOnlinePCH.h>

#include <Copies/CopyIdle.h>
#include <Copies/CopyIdleRule.h>

#include <Actor.h>
#include <Audit/ShownBody.h>
#include <Components.h>
#include <Copies/CloseCopies.h>
#include <Copies/ReportedValue.h>
#include <Copies/Takeover.h>
#include <Helpers/PerfScope.h>
#include <Helpers/Throttle.h>

#include <unordered_map>

namespace
{
//! How often a copy's body is compared with its owner's report.
constexpr auto cReadEvery = std::chrono::milliseconds(250);

/** One copy's readings, and the turn it was last read in, so a copy no longer read is forgotten. */
struct Reading
{
    CopyIdleRule::Watch Watch;
    uint32_t Turn{};
};

//! Each copy's readings, by form id.
std::unordered_map<uint32_t, Reading> s_readings;

/**
 * Tell whether an owner's newest report has its NPC on its feet.
 *
 * @param apCopy The copy.
 * @param acInterpolation What its owner's game reports of it.
 * @return True when no value says why its body may be low; false too for a graph whose reports lack one, as those of creatures do.
 */
bool IsUpAtOwner(Actor* apCopy, const InterpolationComponent& acInterpolation) noexcept
{
    return std::all_of(CopyIdleRule::kLowOnPurpose.begin(), CopyIdleRule::kLowOnPurpose.end(),
                       [apCopy, &acInterpolation](const char* acpName) { return ReportedValue::Boolean(apCopy, acInterpolation, acpName) == false; });
}

/**
 * Send a copy's graph a way up: the end of a kneeling, then those of a furniture's idle, and when told again straight to standing.
 *
 * @param apCopy The copy.
 * @param aOrder Which order in a row this is, from 1.
 * @return The event its graph took; null when it took none.
 */
const char* GetUp(Actor* apCopy, const uint32_t aOrder) noexcept
{
    const char* const cpFirst = aOrder == 1 ? "bleedOutStop" : "IdleForceDefaultState";
    BSFixedString event(cpFirst);
    return apCopy->SendAnimationEvent(&event) ? cpFirst : Takeover::LeaveFurnitureIdle(apCopy);
}

/**
 * Compare a copy's body with its owner's newest report, and have it get up when they have disagreed for long enough.
 *
 * @param apCopy The copy.
 * @param acInterpolation What its owner's game reports of it.
 * @param aTurn The turn now.
 */
void Look(Actor* apCopy, const InterpolationComponent& acInterpolation, const uint32_t aTurn) noexcept
{
    ShownBody::Reading body;
    // A swimmer's body lies flat in the water.
    if (acInterpolation.TimePoints.empty() || apCopy->actorState.IsSwimming() || !ShownBody::Read(apCopy, body))
        return;

    Reading& reading = s_readings[apCopy->formID];
    reading.Turn = aTurn;
    const bool cIsLow = CopyIdleRule::IsBodyLow(body.PelvisAboveFoot, body.LegLength);
    const uint32_t cOrder = reading.Watch.Take(cIsLow, cIsLow && IsUpAtOwner(apCopy, acInterpolation), acInterpolation.TimePoints.back().Tick);
    if (cOrder == 0)
        return;
    const char* cpTaken = GetUp(apCopy, cOrder);
    spdlog::info("CopyIdle: copy {:X} was down while its owner's game has it up (hips {:.0f} over its foot, leg {:.0f} long, sit/sleep state {}), order {}; {}", apCopy->formID,
                 body.PelvisAboveFoot, body.LegLength, apCopy->actorState.SitSleepState(), cOrder,
                 cpTaken ? fmt::format("its graph took '{}' to get up", cpTaken) : std::string("its graph took none of the ways up"));
}
} // namespace

namespace CopyIdle
{
/**
 * Look at the copies' bodies, four times a second; between frames on the main thread, from the main loop.
 */
void Update() noexcept
{
    static Throttle s_read(cReadEvery);
    static uint32_t s_turn = 0;
    if (!s_read.TakeTurn())
        return;

    PerfCounterScope perfScope(PerfCounter::kCopyRepairs);
    ++s_turn;
    const bool cIsWorldShown = CloseCopies::Visit([](Actor* apCopy, const InterpolationComponent& acInterpolation) { Look(apCopy, acInterpolation, s_turn); });
    if (!cIsWorldShown)
        s_readings.clear();
    // One not read this turn was away or down: its readings start anew.
    std::erase_if(s_readings, [](const auto& acEntry) { return acEntry.second.Turn != s_turn; });
}
} // namespace CopyIdle
