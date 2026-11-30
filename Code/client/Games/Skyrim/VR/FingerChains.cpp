#include <Games/Skyrim/VR/FingerChains.h>

#include <algorithm>
#include <cmath>

namespace
{
using FingerChains::Entry;
using FingerChains::kNone;

// Closer to its parent than this, in game units, a bone is a helper: finger bones lie 1.5 units or more apart.
constexpr float kHelperOffset = 0.01f;
// How many helpers in a row the search looks through between two bones; XPMSE has one.
constexpr int kMaxHelpersInARow = 3;

/** A skeleton's flat bone array, with each entry's children, as one search walks it. */
struct Tree
{
    const std::vector<Entry>& Entries;
    std::vector<std::vector<int16_t>> Children; // each entry's children, lowest index first
    std::vector<bool> HelperMet;                // the helpers the search has looked through
};

/**
 * Check whether an index names an entry of the array.
 *
 * @param acTree The array.
 * @param aIndex The index.
 * @return True when it is within the array.
 */
bool IsEntry(const Tree& acTree, const int16_t aIndex) noexcept
{
    return aIndex >= 0 && static_cast<size_t>(aIndex) < acTree.Entries.size();
}

/**
 * List the children of every entry, lowest index first.
 *
 * @param acEntries The flat bone array.
 * @return For each entry, the indices of the entries whose parent it is.
 */
std::vector<std::vector<int16_t>> ListChildren(const std::vector<Entry>& acEntries) noexcept
{
    std::vector<std::vector<int16_t>> children(acEntries.size());
    for (size_t i = 0; i < acEntries.size(); ++i)
    {
        const int16_t cParent = acEntries[i].Parent;
        if (cParent >= 0 && static_cast<size_t>(cParent) < acEntries.size())
            children[cParent].push_back(static_cast<int16_t>(i));
    }
    return children;
}

/**
 * Collect the entries below one, looking through helpers: a helper's children count as its parent's.
 *
 * @param aTree The array; the helpers looked through are marked in it.
 * @param aIndex The entry.
 * @param aHelpersInARow How many helpers the way to this entry has just passed.
 * @param aOut Receives the entries.
 */
void CollectBelow(Tree& aTree, const int16_t aIndex, const int aHelpersInARow, std::vector<int16_t>& aOut) noexcept
{
    for (const int16_t cChild : aTree.Children[aIndex])
    {
        if (aTree.Entries[cChild].Helper && aHelpersInARow < kMaxHelpersInARow)
        {
            aTree.HelperMet[cChild] = true;
            CollectBelow(aTree, cChild, aHelpersInARow + 1, aOut);
        }
        else
            aOut.push_back(cChild);
    }
}

/**
 * List the entries below one, looking through helpers, lowest index first.
 *
 * @param aTree The array; the helpers looked through are marked in it.
 * @param aIndex The entry.
 * @return The entries below it.
 */
std::vector<int16_t> Below(Tree& aTree, const int16_t aIndex) noexcept
{
    std::vector<int16_t> below;
    CollectBelow(aTree, aIndex, 0, below);
    std::sort(below.begin(), below.end());
    return below;
}

/**
 * Find a finger's second bone: the first entry below its first bone that has an entry below it in turn.
 *
 * @param aTree The array.
 * @param aFirst The finger's first bone.
 * @return The second bone; kNone when no entry below the first one goes on.
 */
int16_t SecondBone(Tree& aTree, const int16_t aFirst) noexcept
{
    for (const int16_t cBelow : Below(aTree, aFirst))
        if (!Below(aTree, cBelow).empty())
            return cBelow;
    return kNone;
}

/**
 * List every entry from just below a hand to a finger's last bone, helpers included, by following the parents up.
 *
 * @param acTree The array.
 * @param aHand The hand.
 * @param aLast The finger's last bone.
 * @param aOut Receives the entries from the top down, kNone past the end.
 * @return False when the hand is not found within kMaxPath steps up.
 */
bool PathFromHand(const Tree& acTree, const int16_t aHand, const int16_t aLast, std::array<int16_t, FingerChains::kMaxPath>& aOut) noexcept
{
    std::array<int16_t, FingerChains::kMaxPath> upward{};
    size_t count = 0;
    for (int16_t at = aLast; at != aHand; at = acTree.Entries[at].Parent)
    {
        if (!IsEntry(acTree, at) || count == upward.size())
            return false;
        upward[count++] = at;
    }
    aOut.fill(kNone);
    std::reverse_copy(upward.begin(), upward.begin() + count, aOut.begin());
    return true;
}
} // namespace

namespace FingerChains
{
/**
 * Check whether a bone sits on its parent, with no offset: a helper such as XPMSE's CME nodes, which only carry a scale.
 * A finger bone always lies some way from its parent.
 *
 * @param aX The bone's local offset from its parent, across, in game units.
 * @param aY The same, forward.
 * @param aZ The same, up.
 * @return True when the offset is too small to be a bone's.
 */
bool SitsOnParent(const float aX, const float aY, const float aZ) noexcept
{
    return std::sqrt(aX * aX + aY * aY + aZ * aZ) < kHelperOffset;
}

/**
 * Find the fingers below a hand: the chains of three bones, looking through helper entries.
 * The entries below the hand, below a finger's first bone and below its second are taken lowest index first, as the skeleton lists them.
 *
 * @param acEntries The skeleton's flat bone array.
 * @param aHand The hand's index in it.
 * @return The fingers when there are exactly five chains (Chains says how many there were), with the helpers looked through.
 */
Hand FindFingers(const std::vector<Entry>& acEntries, const int16_t aHand) noexcept
{
    Hand hand;
    hand.Bones.fill(kNone);
    for (auto& path : hand.Paths)
        path.fill(kNone);

    Tree tree{acEntries, ListChildren(acEntries), std::vector<bool>(acEntries.size())};
    if (!IsEntry(tree, aHand))
        return hand;

    for (const int16_t cFirst : Below(tree, aHand))
    {
        const int16_t cSecond = SecondBone(tree, cFirst);
        if (cSecond == kNone)
            continue;
        const int16_t cThird = Below(tree, cSecond).front();
        std::array<int16_t, kMaxPath> path{};
        if (!PathFromHand(tree, aHand, cThird, path))
            continue;
        // A sixth chain is not the shape expected: counted, so the hand is given up rather than guessed.
        if (hand.Chains < kFingers)
        {
            hand.Bones[hand.Chains * kBonesPerFinger + 0] = cFirst;
            hand.Bones[hand.Chains * kBonesPerFinger + 1] = cSecond;
            hand.Bones[hand.Chains * kBonesPerFinger + 2] = cThird;
            hand.Paths[hand.Chains] = path;
        }
        ++hand.Chains;
    }
    hand.HelpersPassed = static_cast<size_t>(std::count(tree.HelperMet.begin(), tree.HelperMet.end(), true));

    if (hand.Chains != kFingers)
    {
        hand.Bones.fill(kNone);
        for (auto& path : hand.Paths)
            path.fill(kNone);
    }
    return hand;
}
} // namespace FingerChains
