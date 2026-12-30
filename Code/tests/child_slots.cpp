#include <catch2/catch.hpp>

#include <Games/Skyrim/NetImmerse/NiRead.h>

#include <algorithm>
#include <vector>

// The game's order when it attaches a child to a node with a full array:
// the array's new size, the longer array with empty slots, the old children copied into it, the count, the new child.
// A frame end that walks the node on another thread must never be given more slots than the array it is given has.
// These tests run on one thread, so they do not notice the count and the array being read in the wrong order.

namespace
{
constexpr uint32_t kArraySizeOffset = NiLayout::kChildrenOffset + 0x10;
constexpr uint16_t kChildrenBefore = 7;

/** A node's memory with a full array of seven children, and what lies behind that array. */
struct FullNode
{
    std::vector<uint64_t> Bytes = std::vector<uint64_t>(NiLayout::kNiAVObjectSize / sizeof(uint64_t) + 3);
    int Children[kChildrenBefore + 1]{};
    int NextObject = 0;
    std::vector<void*> OldSlots;
    std::vector<void*> NewSlots = std::vector<void*>(kChildrenBefore + 1);

    FullNode()
    {
        for (uint16_t i = 0; i < kChildrenBefore; ++i)
            OldSlots.push_back(&Children[i]);
        OldSlots.push_back(&NextObject);
        NiRead::At<void**>(Memory(), NiLayout::kChildSlotsOffset) = OldSlots.data();
        NiRead::At<uint16_t>(Memory(), kArraySizeOffset) = kChildrenBefore;
        NiRead::At<uint16_t>(Memory(), NiLayout::kChildCountOffset) = kChildrenBefore;
    }

    [[nodiscard]] void* Memory() noexcept { return Bytes.data(); }

    [[nodiscard]] bool GivesOnlyItsChildren() noexcept
    {
        const NiRead::ChildSlots cSlots = NiRead::ChildSlotsOf(Memory());
        for (uint16_t i = 0; i < cSlots.Count; ++i)
            if (cSlots.pSlots[i] == &NextObject)
                return false;
        return cSlots.Count >= kChildrenBefore;
    }
};
} // namespace

TEST_CASE("a node read at any step of a child's attachment gives only its own children", "[child_slots]")
{
    FullNode node;
    REQUIRE(node.GivesOnlyItsChildren());

    NiRead::At<uint16_t>(node.Memory(), kArraySizeOffset) = kChildrenBefore + 1;
    REQUIRE(node.GivesOnlyItsChildren());

    NiRead::At<void**>(node.Memory(), NiLayout::kChildSlotsOffset) = node.NewSlots.data();
    REQUIRE(node.GivesOnlyItsChildren());

    std::copy_n(node.OldSlots.begin(), kChildrenBefore, node.NewSlots.begin());
    REQUIRE(node.GivesOnlyItsChildren());

    NiRead::At<uint16_t>(node.Memory(), NiLayout::kChildCountOffset) = kChildrenBefore + 1;
    REQUIRE(node.GivesOnlyItsChildren());

    node.NewSlots.back() = &node.Children[kChildrenBefore];
    REQUIRE(NiRead::ChildSlotsOf(node.Memory()).Count == kChildrenBefore + 1);
    REQUIRE(NiRead::ChildSlotsOf(node.Memory()).pSlots[kChildrenBefore] == &node.Children[kChildrenBefore]);
}

TEST_CASE("a node without children gives no slots", "[child_slots]")
{
    std::vector<uint64_t> bytes(NiLayout::kNiAVObjectSize / sizeof(uint64_t) + 3);
    REQUIRE(NiRead::ChildSlotsOf(bytes.data()).pSlots == nullptr);
    REQUIRE(NiRead::ChildSlotsOf(bytes.data()).Count == 0);
}
