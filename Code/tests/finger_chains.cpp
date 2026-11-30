// The finger search on a skeleton's flat bone array (client/Games/Skyrim/VR/FingerChains.h).
// The hands below are FUS's and MGO's skeleton.nif, entry for entry, in the order the files list them.

#include <catch2/catch.hpp>

#include <Games/Skyrim/VR/FingerChains.h>

using FingerChains::Entry;
using FingerChains::kNone;

namespace
{
/**
 * Add one entry to a flat bone array.
 *
 * @param aEntries The array.
 * @param aParent The index of its parent.
 * @param aHelper True for a helper that sits on its parent.
 * @return Its index.
 */
int16_t Add(std::vector<Entry>& aEntries, const int16_t aParent, const bool aHelper = false)
{
    aEntries.push_back(Entry{aParent, aHelper});
    return static_cast<int16_t>(aEntries.size() - 1);
}

/**
 * Add a finger of three bones below an entry, as FUS's skeleton has it: each bone the parent of the next.
 *
 * @param aEntries The array.
 * @param aBelow The entry the finger hangs from.
 * @return The three bones, from the hand out.
 */
std::array<int16_t, 3> AddPlainFinger(std::vector<Entry>& aEntries, const int16_t aBelow)
{
    const int16_t cFirst = Add(aEntries, aBelow);
    const int16_t cSecond = Add(aEntries, cFirst);
    return {cFirst, cSecond, Add(aEntries, cSecond)};
}

/**
 * Add a finger as MGO's skeleton (XPMSE) has it: F0, CME F0, F1, CME F1, F2, each the parent of the next.
 *
 * @param aEntries The array.
 * @param aBelow The entry the finger hangs from.
 * @return The three bones, from the hand out.
 */
std::array<int16_t, 3> AddHelpedFinger(std::vector<Entry>& aEntries, const int16_t aBelow)
{
    const int16_t cFirst = Add(aEntries, aBelow);
    const int16_t cSecond = Add(aEntries, Add(aEntries, cFirst, true));
    return {cFirst, cSecond, Add(aEntries, Add(aEntries, cSecond, true))};
}

/**
 * Check that one finger of a search's result is the three bones expected.
 *
 * @param acHand The search's result.
 * @param aFinger Which finger, thumb first.
 * @param acBones Its three bones, from the hand out.
 */
void CheckFinger(const FingerChains::Hand& acHand, const size_t aFinger, const std::array<int16_t, 3>& acBones)
{
    for (size_t k = 0; k < 3; ++k)
        CHECK(acHand.Bones[aFinger * 3 + k] == acBones[k]);
}
} // namespace

TEST_CASE("FUS's hand gives its five fingers, thumb first", "[fingerchains]")
{
    // NPC L Forearm, NPC L Hand, then the hand's children as the file lists them.
    std::vector<Entry> entries;
    const int16_t cHand = Add(entries, Add(entries, kNone));
    std::array<std::array<int16_t, 3>, 5> fingers{};
    for (auto& finger : fingers)
        finger = AddPlainFinger(entries, cHand);
    Add(entries, cHand); // NPC L MagicNode
    Add(entries, cHand); // SHIELD
    Add(entries, cHand); // AnimObjectL

    const FingerChains::Hand cFound = FingerChains::FindFingers(entries, cHand);

    REQUIRE(cFound.Found());
    CHECK(cFound.Chains == 5);
    CHECK(cFound.HelpersPassed == 0);
    for (size_t f = 0; f < 5; ++f)
        CheckFinger(cFound, f, fingers[f]);
    // With no helper, the way from the hand is the three bones alone.
    CHECK(cFound.Paths[0][0] == fingers[0][0]);
    CHECK(cFound.Paths[0][1] == fingers[0][1]);
    CHECK(cFound.Paths[0][2] == fingers[0][2]);
    CHECK(cFound.Paths[0][3] == kNone);
}

TEST_CASE("MGO's hand gives its five fingers through the CME helpers", "[fingerchains]")
{
    // NPC L Hand has one child, CME L Hand; the fingers, the magic node, PreSHIELD (a helper above SHIELD) and AnimObjectL hang from that.
    std::vector<Entry> entries;
    const int16_t cHand = Add(entries, Add(entries, kNone));
    const int16_t cHandHelper = Add(entries, cHand, true);
    std::array<std::array<int16_t, 3>, 5> fingers{};
    for (auto& finger : fingers)
        finger = AddHelpedFinger(entries, cHandHelper);
    Add(entries, cHandHelper);                            // NPC L MagicNode
    Add(entries, Add(entries, cHandHelper, true));        // PreSHIELD, then SHIELD
    Add(entries, cHandHelper);                            // AnimObjectL

    const FingerChains::Hand cFound = FingerChains::FindFingers(entries, cHand);

    REQUIRE(cFound.Found());
    for (size_t f = 0; f < 5; ++f)
        CheckFinger(cFound, f, fingers[f]);
    // CME L Hand, two CME nodes in each finger, and PreSHIELD.
    CHECK(cFound.HelpersPassed == 12);
    // The thumb's way from the hand: CME L Hand, F00, CME F00, F01, CME F01, F02.
    const std::array<int16_t, 6> cThumbPath{cHandHelper, fingers[0][0], static_cast<int16_t>(fingers[0][0] + 1), fingers[0][1],
                                            static_cast<int16_t>(fingers[0][1] + 1), fingers[0][2]};
    for (size_t i = 0; i < cThumbPath.size(); ++i)
        CHECK(cFound.Paths[0][i] == cThumbPath[i]);
    CHECK(cFound.Paths[0][6] == kNone);
}

TEST_CASE("A sixth chain below the hand gives the hand up", "[fingerchains]")
{
    std::vector<Entry> entries;
    const int16_t cHand = Add(entries, kNone);
    for (int f = 0; f < 6; ++f)
        AddPlainFinger(entries, cHand);

    const FingerChains::Hand cFound = FingerChains::FindFingers(entries, cHand);

    CHECK_FALSE(cFound.Found());
    CHECK(cFound.Chains == 6);
    CHECK(cFound.Bones[0] == kNone);
    CHECK(cFound.Paths[0][0] == kNone);
}

TEST_CASE("Four fingers of three bones and one of two are not a hand", "[fingerchains]")
{
    std::vector<Entry> entries;
    const int16_t cHand = Add(entries, kNone);
    for (int f = 0; f < 4; ++f)
        AddPlainFinger(entries, cHand);
    Add(entries, Add(entries, cHand)); // a finger of two bones

    const FingerChains::Hand cFound = FingerChains::FindFingers(entries, cHand);

    CHECK_FALSE(cFound.Found());
    CHECK(cFound.Chains == 4);
}

TEST_CASE("A leaf beside a finger's second bone does not end the finger", "[fingerchains]")
{
    // The first bone's lowest child is a leaf (a node another mod hangs there); the finger goes on through the next one.
    std::vector<Entry> entries;
    const int16_t cHand = Add(entries, kNone);
    const int16_t cFirst = Add(entries, cHand);
    Add(entries, cFirst); // the leaf
    const int16_t cSecond = Add(entries, cFirst);
    const int16_t cThird = Add(entries, cSecond);
    for (int f = 0; f < 4; ++f)
        AddPlainFinger(entries, cHand);

    const FingerChains::Hand cFound = FingerChains::FindFingers(entries, cHand);

    REQUIRE(cFound.Found());
    CheckFinger(cFound, 0, {cFirst, cSecond, cThird});
}

TEST_CASE("A bone with no offset is a helper, a finger bone is not", "[fingerchains]")
{
    // CME nodes in MGO's skeleton.nif: no offset at all.
    CHECK(FingerChains::SitsOnParent(0.f, 0.f, 0.f));
    CHECK(FingerChains::SitsOnParent(0.f, 0.f, 0.005f));
    // NPC L Finger01 [LF01] below CME L Finger00, and the thumb's first bone below the hand.
    CHECK_FALSE(FingerChains::SitsOnParent(0.f, 0.f, 3.2361f));
    CHECK_FALSE(FingerChains::SitsOnParent(-2.8604f, -0.9202f, 3.1670f));
}
