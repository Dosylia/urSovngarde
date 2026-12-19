#pragma once

#include <Structs/VRPose.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

/**
 * What another player's copy, as this game draws it, must keep at all times, whatever that player does.
 * A copy that breaks one of these for longer than its hold time is something a player sees as wrong.
 * Pure, so the unit tests check them (Code/tests/copy_rules.cpp).
 */
namespace CopyRules
{
//! The bones whose length must stay what it was, each as the bone it starts at and the bone it ends at.
constexpr std::array<std::pair<VRPose::Bone, VRPose::Bone>, 18> kSegments{{{VRPose::kPelvis, VRPose::kSpine1},
                                                                           {VRPose::kSpine1, VRPose::kSpine2},
                                                                           {VRPose::kSpine2, VRPose::kLeftClavicle},
                                                                           {VRPose::kSpine2, VRPose::kRightClavicle},
                                                                           {VRPose::kSpine2, VRPose::kNeck},
                                                                           {VRPose::kNeck, VRPose::kHead},
                                                                           {VRPose::kLeftClavicle, VRPose::kLeftUpperArm},
                                                                           {VRPose::kLeftUpperArm, VRPose::kLeftForearm},
                                                                           {VRPose::kLeftForearm, VRPose::kLeftHand},
                                                                           {VRPose::kRightClavicle, VRPose::kRightUpperArm},
                                                                           {VRPose::kRightUpperArm, VRPose::kRightForearm},
                                                                           {VRPose::kRightForearm, VRPose::kRightHand},
                                                                           {VRPose::kPelvis, VRPose::kLeftThigh},
                                                                           {VRPose::kLeftThigh, VRPose::kLeftCalf},
                                                                           {VRPose::kLeftCalf, VRPose::kLeftFoot},
                                                                           {VRPose::kPelvis, VRPose::kRightThigh},
                                                                           {VRPose::kRightThigh, VRPose::kRightCalf},
                                                                           {VRPose::kRightCalf, VRPose::kRightFoot}}};

//! The most of the gap between a copy's hand and its owner's that the arm is bent to close, sideways and in height.
//! A wider gap is closed by this much only, so the hand never jumps and never moves against its owner's.
constexpr float kMostHandCorrectionAcross = 15.f;
constexpr float kMostHandCorrectionUp = 30.f;

/**
 * How far the arm is bent to close the gap between a copy's hand and its owner's.
 * A copy stands or crouches as its own animation does, so its shoulders can be well above or below its owner's; the arm can take that up.
 * A gap sideways means the two disagree about where the body is or faces, and pulling far across folds the arm over the chest.
 *
 * @param acGap From the copy's wrist to where its owner's hand is, in world axes.
 * @return The part of the gap to close: sideways and height each kept within their most; nothing for a gap that is not a number.
 */
inline glm::vec3 HandCorrection(const glm::vec3& acGap) noexcept
{
    if (!std::isfinite(acGap.x) || !std::isfinite(acGap.y) || !std::isfinite(acGap.z))
        return glm::vec3(0.f);
    const float cAcross = std::hypot(acGap.x, acGap.y);
    const float cKeptAcross = cAcross > kMostHandCorrectionAcross ? kMostHandCorrectionAcross / cAcross : 1.f;
    return glm::vec3(acGap.x * cKeptAcross, acGap.y * cKeptAcross, std::clamp(acGap.z, -kMostHandCorrectionUp, kMostHandCorrectionUp));
}

//! The length of each of kSegments, at the copy's own scale; 0 for one that was not measured.
using Segments = std::array<float, kSegments.size()>;

/**
 * One thing a drawn copy must keep.
 */
enum class Rule : uint8_t
{
    Intact,        // every bone is near where the game has it, at a position that is a number, and can be drawn
    Proportions,   // its bones keep their length
    Size,          // it is as big as its owner
    Hands,         // its hands are where its owner has them
    SpellInHand,   // a readied spell is at its hand
    WeaponInHand,  // its weapon is at the hand that holds it
    WeaponMissing, // what its owner holds is in its hand too
    WeaponState,   // its game has a weapon drawn while its owner holds one
    WeaponLoose,   // a drawn weapon is where the node that holds it has it
    kCount
};

constexpr size_t kRuleCount = static_cast<size_t>(Rule::kCount);

/**
 * What was measured on one drawn copy at one frame; a value left empty could not be measured then.
 */
struct Measures
{
    float Farthest = 0.f;                // how far its farthest posed bone is from where the game has it, in units; infinity for a bone that cannot be drawn
    Segments Lengths{};                  // its bone lengths now
    std::optional<float> SizeRatio;      // its skeleton's scale over its owner's
    std::optional<float> HandError;      // how far its worse hand is from where its owner has it, in units
    std::optional<float> SpellFromHand;  // how far a readied spell's art is from the hand it is in, in units
    std::optional<float> WeaponFromHand; // how far a held weapon is from the hand that holds it, in units
    std::optional<bool> Missing;         // whether its owner holds something in a hand that shows nothing
    std::optional<bool> NotDrawn;        // whether its owner holds a weapon while the copy's game does not have it drawn
    std::optional<float> WeaponLoose;    // how far a weapon's model is drawn from where the node that holds it has it, in units
};

//! A bone this much longer or shorter than it was counts as stretched.
constexpr float kStretchLimit = 1.3f;
//! A length that changed by less than this many units is never a stretch: short bones would else fail on rounding.
constexpr float kStretchSlack = 4.f;

/**
 * The name a rule is logged and checked under.
 *
 * @param aRule Which rule.
 * @return Its name, as rig scripts and the log reader know it.
 */
[[nodiscard]] constexpr const char* NameOf(const Rule aRule) noexcept
{
    constexpr std::array<const char*, kRuleCount> cNames{"intact", "proportions", "size", "hands", "spell-hand", "weapon-hand", "weapon-missing", "weapon-state", "weapon-loose"};
    return cNames[static_cast<size_t>(aRule)];
}

/**
 * The most a rule's value may be before the copy breaks it.
 * Intact, hands, spell, weapon and weapon-loose are in units; proportions is a length ratio; size is how far the scale ratio is from 1; weapon-missing and weapon-state are 0 or 1.
 *
 * @param aRule Which rule.
 * @return The limit.
 */
[[nodiscard]] constexpr float LimitOf(const Rule aRule) noexcept
{
    // A human body is about 130 units tall; a posed copy's hands read 0 from their owner's in play, 16 at most.
    // A spell's art sits about 8 from its hand; a weapon is placed at its owner's grip, up to 30 units from its hand.
    constexpr std::array<float, kRuleCount> cLimits{500.f, kStretchLimit, 0.1f, 18.f, 25.f, 45.f, 0.5f, 0.5f, 1.f};
    return cLimits[static_cast<size_t>(aRule)];
}

/**
 * How long a rule must stay broken before it counts: long enough that one odd frame, or a body still settling, is not reported.
 *
 * @param aRule Which rule.
 * @return The hold time.
 */
[[nodiscard]] constexpr std::chrono::milliseconds HoldOf(const Rule aRule) noexcept
{
    using std::chrono::milliseconds;
    // A weapon arrives in a copy's hand a few seconds after its owner draws: the equip, then a second in its sheath at most before it is moved.
    // A copy's draw is forced in two passes, the second 2 s after it was asked, so its state may lag that long and the send before it.
    constexpr std::array<milliseconds, kRuleCount> cHolds{milliseconds{500},  milliseconds{1000}, milliseconds{3000}, milliseconds{2000},
                                                          milliseconds{2000}, milliseconds{2000}, milliseconds{4000}, milliseconds{6000},
                                                          milliseconds{1000}};
    return cHolds[static_cast<size_t>(aRule)];
}

/**
 * How far out of shape the worst bone is.
 *
 * @param acRest The lengths when the copy was first seen; a 0 entry is not judged.
 * @param acNow The lengths now; a 0 entry is not judged.
 * @return The larger of longer-over-shorter for the worst bone, 1 when none changed by more than kStretchSlack.
 */
[[nodiscard]] inline float StretchOf(const Segments& acRest, const Segments& acNow) noexcept
{
    float worst = 1.f;
    for (size_t i = 0; i < acRest.size(); ++i)
    {
        const float cShorter = std::min(acRest[i], acNow[i]);
        const float cLonger = std::max(acRest[i], acNow[i]);
        if (cShorter > 0.f && cLonger - cShorter > kStretchSlack)
            worst = std::max(worst, cLonger / cShorter);
    }
    return worst;
}

/**
 * Whether any bone's length was measured.
 *
 * @param acLengths The lengths; 0 for a bone not measured.
 * @return True when at least one was.
 */
[[nodiscard]] inline bool HasAnyLength(const Segments& acLengths) noexcept
{
    return std::any_of(acLengths.begin(), acLengths.end(), [](const float aLength) { return aLength > 0.f; });
}

/**
 * The value a rule judges, from what was measured.
 *
 * @param aRule Which rule.
 * @param acMeasures What was measured now.
 * @param acRest The bone lengths when the copy was first seen.
 * @return The value to hold against LimitOf, or nothing when it could not be measured.
 */
[[nodiscard]] inline std::optional<float> ValueOf(const Rule aRule, const Measures& acMeasures, const Segments& acRest) noexcept
{
    switch (aRule)
    {
    case Rule::Intact: return acMeasures.Farthest;
    // A copy that cannot be drawn has no lengths to judge: that is not a copy in proportion.
    case Rule::Proportions: return HasAnyLength(acMeasures.Lengths) ? std::optional<float>(StretchOf(acRest, acMeasures.Lengths)) : std::nullopt;
    case Rule::Size: return acMeasures.SizeRatio ? std::optional<float>(std::fabs(*acMeasures.SizeRatio - 1.f)) : std::nullopt;
    case Rule::Hands: return acMeasures.HandError;
    case Rule::SpellInHand: return acMeasures.SpellFromHand;
    case Rule::WeaponInHand: return acMeasures.WeaponFromHand;
    case Rule::WeaponMissing: return acMeasures.Missing ? std::optional<float>(*acMeasures.Missing ? 1.f : 0.f) : std::nullopt;
    case Rule::WeaponState: return acMeasures.NotDrawn ? std::optional<float>(*acMeasures.NotDrawn ? 1.f : 0.f) : std::nullopt;
    case Rule::WeaponLoose: return acMeasures.WeaponLoose;
    default: return std::nullopt;
    }
}

/**
 * How far a hand is from where its owner has it.
 * A copy without leg trackers stands as its own animation does, not crouching or sitting with its owner.
 * Its hand is right anywhere between the owner's own place and the same place relative to its higher hips.
 *
 * @param acHand The copy's hand, relative to its root, in units.
 * @param acOwnerHand Where its owner's hand is, relative to the owner's root.
 * @param aHipsBelow How much lower the owner's hips are than the copy's; 0 when not known, and a copy standing lower than its owner is forgiven nothing.
 * @return The distance, in units, from the nearest of those places; infinity for a position that is not a number.
 */
[[nodiscard]] inline float HandErrorOf(const glm::vec3& acHand, const glm::vec3& acOwnerHand, const float aHipsBelow) noexcept
{
    const float cRaised = std::clamp(acHand.z - acOwnerHand.z, 0.f, std::max(aHipsBelow, 0.f));
    const float cError = glm::distance(acHand, acOwnerHand + glm::vec3(0.f, 0.f, cRaised));
    return std::isfinite(cError) ? cError : std::numeric_limits<float>::infinity();
}

//! How long a rule's value may go unmeasured before what was counted toward breaking or mending it is dropped.
constexpr std::chrono::milliseconds kMeasureGap{2000};
//! How long a broken rule must be kept again before it counts as mended.
constexpr std::chrono::milliseconds kMendHold{1000};
//! A rule kept for less than this between two broken readings stayed broken: a copy that flickers breaks it too.
constexpr std::chrono::milliseconds kFlickerGap{500};

/**
 * What is remembered of one rule on one copy.
 */
struct Watch
{
    std::chrono::steady_clock::time_point Since{};      // when it first broke; the clock's zero while it is kept
    std::chrono::steady_clock::time_point KeptSince{};  // when it was first kept again after a break; the clock's zero while it is broken
    std::chrono::steady_clock::time_point MeasuredAt{}; // the last frame it was measured
    bool Reported = false;                              // whether it has been reported broken and not yet mended
};

/**
 * What a measurement changed about a rule.
 */
enum class Change : uint8_t
{
    None,
    Broke,  // it has now been broken for its whole hold time
    Mended, // a reported break has been kept again for kMendHold
};

/**
 * Take one measurement of a rule into what is remembered of it.
 *
 * @param aWatch What is remembered of this rule on this copy.
 * @param aBroken Whether the value is over the limit now.
 * @param aNow The time of this measurement.
 * @param aHold How long it must stay broken to count (HoldOf), gaps shorter than kFlickerGap included.
 * @return Broke or Mended at the measurement where that happens, else None.
 */
[[nodiscard]] inline Change Note(Watch& aWatch, const bool aBroken, const std::chrono::steady_clock::time_point aNow, const std::chrono::milliseconds aHold) noexcept
{
    constexpr std::chrono::steady_clock::time_point cNever{};
    const bool cGapped = aWatch.MeasuredAt != cNever && aNow - aWatch.MeasuredAt > kMeasureGap;
    aWatch.MeasuredAt = aNow;
    if (cGapped)
    {
        aWatch.KeptSince = cNever;
        if (!aWatch.Reported)
            aWatch.Since = cNever;
    }

    if (aBroken)
    {
        const bool cKeptInBetween = aWatch.KeptSince != cNever && aNow - aWatch.KeptSince >= kFlickerGap;
        if (cKeptInBetween && !aWatch.Reported)
            aWatch.Since = cNever;
        aWatch.KeptSince = cNever;
        if (aWatch.Since == cNever)
            aWatch.Since = aNow;
        if (aWatch.Reported || aNow - aWatch.Since < aHold)
            return Change::None;
        aWatch.Reported = true;
        return Change::Broke;
    }

    if (aWatch.KeptSince == cNever)
        aWatch.KeptSince = aNow;
    if (!aWatch.Reported || aNow - aWatch.KeptSince < kMendHold)
        return Change::None;
    aWatch.Reported = false;
    aWatch.Since = cNever;
    return Change::Mended;
}
} // namespace CopyRules
