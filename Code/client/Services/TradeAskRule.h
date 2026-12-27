#pragma once

#include <cstdint>

//! When a trade invitation may ask the player now, in a box in front of them.
//! Pure, so the unit tests check it (Code/tests/trade_ask.cpp).
namespace TradeAskRule
{
//! What the player is doing as an invitation waits to be shown.
struct Moment
{
    //! In the world: no loading screen, no main menu, a body loaded.
    bool InWorld{};
    //! Fighting.
    bool InCombat{};
    //! Dead, dying or down.
    bool Down{};
    //! A game menu is open (inventory, dialogue, barter, a container, the map, another message box).
    bool GameMenuOpen{};
    //! The urSovngarde menu is open: it shows the invitation itself.
    bool OurMenuOpen{};
    //! The invitation's time is up.
    bool Expired{};
};

/**
 * Whether the invitation's box may open now: it waits through a fight, being down, a loading screen and any open menu.
 * The invitation's own timer keeps running while it waits.
 *
 * @param acMoment What the player is doing.
 * @return True when the box may open now.
 */
[[nodiscard]] inline bool MayAskNow(const Moment& acMoment) noexcept
{
    return acMoment.InWorld && !acMoment.InCombat && !acMoment.Down && !acMoment.GameMenuOpen && !acMoment.OurMenuOpen && !acMoment.Expired;
}

/**
 * Whether talking to another player may open its box now: not in a fight, not down, not behind another menu.
 *
 * @param acMoment What the player is doing; Expired and OurMenuOpen do not count here.
 * @return True when the box may open now.
 */
[[nodiscard]] inline bool MayTalkNow(const Moment& acMoment) noexcept
{
    return acMoment.InWorld && !acMoment.InCombat && !acMoment.Down && !acMoment.GameMenuOpen;
}

/**
 * Whether an invitation still waiting is worth keeping: until its time is up.
 *
 * @param aNowMs The time now, in milliseconds.
 * @param aExpiresAtMs When the invitation's time is up, in the same clock.
 * @return True once its time is up.
 */
[[nodiscard]] inline bool IsExpired(const uint64_t aNowMs, const uint64_t aExpiresAtMs) noexcept
{
    return aNowMs >= aExpiresAtMs;
}
} // namespace TradeAskRule
