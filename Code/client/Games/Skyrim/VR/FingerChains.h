#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * Finds the finger bones of a hand in a skeleton's flat bone array, in plain numbers, so the tests check it directly.
 * Flattened bones have no name, so a finger is found by its shape: a chain of three bones below the hand.
 * Some skeletons (XPMSE's CME nodes) put a helper bone with no offset above each bone; the search looks through those.
 */
namespace FingerChains
{
// Fingers per hand and bones per finger, thumb first, as VRPose sends them.
constexpr size_t kFingers = 5;
constexpr size_t kBonesPerFinger = 3;
// The most entries on the way from a hand to the last bone of a finger, helpers included.
constexpr size_t kMaxPath = 12;
// No entry of a finger, so an index past a path's end.
constexpr int16_t kNone = -1;

/** One entry of a skeleton's flat bone array, as the finger search sees it. */
struct Entry
{
    int16_t Parent = kNone; // the index of its parent entry
    bool Helper = false;    // a bone that sits on its parent (SitsOnParent), looked through
};

/** What the search found below one hand. */
struct Hand
{
    // The chains of three bones found below the hand; the fingers are only usable when there are exactly kFingers.
    size_t Chains = 0;
    // The helper entries looked through below the hand.
    size_t HelpersPassed = 0;
    // Five fingers of three bones, thumb first, as entry indices.
    std::array<int16_t, kFingers * kBonesPerFinger> Bones{};
    // For each finger, every entry from just below the hand to its last bone, helpers included, in order; kNone past the end.
    std::array<std::array<int16_t, kMaxPath>, kFingers> Paths{};

    /**
     * Check whether the fingers can be used: exactly five chains were found.
     *
     * @return True when Bones and Paths hold the five fingers.
     */
    bool Found() const noexcept { return Chains == kFingers; }
};

/**
 * Check whether a bone sits on its parent, with no offset: a helper such as XPMSE's CME nodes, which only carry a scale.
 * A finger bone always lies some way from its parent.
 *
 * @param aX The bone's local offset from its parent, across, in game units.
 * @param aY The same, forward.
 * @param aZ The same, up.
 * @return True when the offset is too small to be a bone's.
 */
bool SitsOnParent(float aX, float aY, float aZ) noexcept;

/**
 * Find the fingers below a hand: the chains of three bones, looking through helper entries.
 * The entries below the hand, below a finger's first bone and below its second are taken lowest index first, as the skeleton lists them.
 *
 * @param acEntries The skeleton's flat bone array.
 * @param aHand The hand's index in it.
 * @return The fingers when there are exactly five chains (Chains says how many there were), with the helpers looked through.
 */
Hand FindFingers(const std::vector<Entry>& acEntries, int16_t aHand) noexcept;
} // namespace FingerChains
