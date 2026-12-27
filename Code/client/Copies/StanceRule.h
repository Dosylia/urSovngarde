#pragma once

#include <cstdint>
#include <vector>

/**
 * Which nodes of a skeleton the walk rebuild builds again from their own local transforms.
 * Pure, so the unit tests check it (Code/tests/stance_rule.cpp).
 */
namespace StanceRule
{
/**
 * Add to a skeleton's bones every node above one of them.
 * Skeleton mods put helper bones between the game's bones, under names of their own.
 * A node with a bone below it is part of the skeleton whatever it is called: the bone is placed from it.
 * Any other node, a physics bone or a worn object, is not.
 *
 * @param acParents Each node's parent as a place in this list, -1 for none; a parent comes before its children.
 * @param aBones True for each node that is a bone by name, or has a bone below it that is not in this list.
 * @return True for each node to build again: the bones given and every node above one.
 */
[[nodiscard]] inline std::vector<bool> WithEveryNodeAbove(const std::vector<int32_t>& acParents, std::vector<bool> aBones) noexcept
{
    for (size_t i = aBones.size(); i-- > 0;)
        if (aBones[i] && acParents[i] >= 0)
            aBones[static_cast<size_t>(acParents[i])] = true;
    return aBones;
}
} // namespace StanceRule
