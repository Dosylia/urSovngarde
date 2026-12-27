#pragma once

#include <Copies/RiderClaimRule.h>

#include <chrono>
#include <optional>
#include <utility>

//! When this game asks for a living NPC another game runs, because one of this player's hands holds it.
//! Some stay with their owner, as one that sits would lose its seat; the caller says at every update whether there is such a reason.
//! Pure, so the unit tests check it (Code/tests/held_claim.cpp).
namespace HeldClaimRule
{
//! How long a hand must hold an NPC before it is asked for, so that a hand passing through does not ask.
constexpr std::chrono::milliseconds kHeldBeforeAsking{300};
//! How long the last reason to leave it with its owner must be gone before it is asked for.
//! Its copy here can read as on its feet for a moment while the NPC still sits in its owner's game.
constexpr std::chrono::seconds kReasonGoneBeforeAsking = RiderClaimRule::kOffSeatBeforeClaim;

/** What this game knows of one NPC in this player's hand. */
struct Hold
{
    //! When there last was a reason to leave it with its owner; empty when there was none.
    std::optional<std::chrono::steady_clock::time_point> ReasonAt{};
    bool Asked = false;
    bool SaidItStays = false;
};

/** What to do about a held NPC now. */
enum class Step
{
    Nothing,
    SayItStays,
    Ask
};

/**
 * Check whether a held NPC is left with its owner: there is a reason to, or there was one a moment ago.
 *
 * @param acHold What is known of the NPC.
 * @param aNow The time now.
 * @return True while it is left with its owner.
 */
[[nodiscard]] inline bool StaysWithOwner(const Hold& acHold, const std::chrono::steady_clock::time_point aNow) noexcept
{
    return acHold.ReasonAt && aNow - *acHold.ReasonAt < kReasonGoneBeforeAsking;
}

/**
 * Decide what to do about an NPC in this player's hand, to be called at every update while it is held.
 * It is asked for once per hold, and that it stays with its owner is said once per hold.
 *
 * @param aHold What is known of the NPC, brought up to date.
 * @param aNow The time now.
 * @param aHeldFor How long the hand has held it.
 * @param aHasReason Whether there is a reason now to leave it with its owner.
 * @return What to do now.
 */
[[nodiscard]] inline Step NextStep(Hold& aHold, const std::chrono::steady_clock::time_point aNow, const std::chrono::milliseconds aHeldFor, const bool aHasReason) noexcept
{
    if (aHasReason)
        aHold.ReasonAt = aNow;
    if (aHold.Asked || aHeldFor < kHeldBeforeAsking)
        return Step::Nothing;
    if (aHasReason)
        return std::exchange(aHold.SaidItStays, true) ? Step::Nothing : Step::SayItStays;
    if (StaysWithOwner(aHold, aNow))
        return Step::Nothing;
    aHold.Asked = true;
    return Step::Ask;
}

/**
 * Note that the hand let go, so that the next hold is judged afresh.
 * The last reason is kept: the NPC's bones are sent to its owner for a moment longer.
 *
 * @param aHold What is known of the NPC, brought up to date.
 */
inline void EndHold(Hold& aHold) noexcept
{
    aHold.Asked = false;
    aHold.SaidItStays = false;
}
} // namespace HeldClaimRule
