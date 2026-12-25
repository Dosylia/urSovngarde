#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

/**
 * What becomes of a freed node BoneHold keeps aside: plain values in and out, so the unit tests check it without the game.
 */
namespace BoneHoldRules
{
//! The node QuickLoot VR shows its loot list on: it keeps the pointer after the game deleted the node, and writes to it again when it next shows the list, however long after.
constexpr std::string_view cLootListNode = "LootMenu";

//! At most this many nodes are kept for good for having been written, some 8 MB: past it, something writes to every freed node and keeping them all would fill the memory.
constexpr size_t cMostKept = 20000;

/**
 * Tell whether a freed node's memory may go back to the game when its hold is over.
 * One found written has something that still knows it, and nothing says that writer is done.
 * Given back, that memory soon serves another object, and the next write breaks that one: a position written over a pointer crashes the game.
 *
 * @param acName The node's name.
 * @param aLooksFoundWritten In how many looks the node was found written since it was freed.
 * @param aKeptSoFar How many nodes are kept for good already.
 * @return False for a node that is kept for good, a few hundred bytes.
 */
constexpr bool MayGoBack(const std::string_view acName, const uint32_t aLooksFoundWritten, const size_t aKeptSoFar) noexcept
{
    if (acName == cLootListNode)
        return false;
    return aLooksFoundWritten == 0 || aKeptSoFar >= cMostKept;
}

/**
 * Change a coordinate of a freed node by the smallest step there is, so that a writer putting the same value back is seen.
 *
 * @param aBits The coordinate, as the bits of its float.
 * @return The bits of the float next to it.
 */
constexpr uint32_t Marked(const uint32_t aBits) noexcept
{
    return aBits ^ 1u;
}
} // namespace BoneHoldRules
