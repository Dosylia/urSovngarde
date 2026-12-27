#pragma once

#include <cctype>
#include <cstdint>
#include <cstring>

/**
 * Which of an actor's actions the sync audit follows: those of a fight, which the other player must see when they happen.
 * Game types stay out of it, so it is tested without the game.
 */
namespace CombatActions
{
/**
 * Tell whether an action's graph event belongs to a fight: an attack, a block, a bash, a recoil or a stagger.
 *
 * @param acpEventName The action's graph event, such as "attackStart" or "blockStart"; may be null.
 * @return True when it does.
 */
inline bool IsCombatAction(const char* acpEventName) noexcept
{
    if (!acpEventName)
        return false;
    char lower[64]{};
    for (size_t i = 0; i + 1 < sizeof(lower) && acpEventName[i]; ++i)
        lower[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(acpEventName[i])));
    for (const char* cpWord : {"attack", "block", "bash", "recoil", "stagger"})
        if (std::strstr(lower, cpWord))
            return true;
    return false;
}
} // namespace CombatActions
