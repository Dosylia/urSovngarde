#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <Structs/TradeOffer.h>

/**
 * What this game took out of its player's inventory for a trade's exchange, kept until the server says what to do with it.
 * It is recorded before anything is taken out, so a crash of the connection mid-exchange never loses the items.
 * Plain values in and out, so the unit tests check it without the game (TradeService applies it).
 */
class TradeEscrow
{
public:
    /**
     * Start holding for an exchange, before the take-out begins.
     *
     * @param aToken The token the server gave this game for the exchange.
     * @param acServer The server the exchange runs on, as connected to; a step from another server never settles it.
     */
    void Begin(uint64_t aToken, const std::string& acServer);

    /**
     * Note items taken out for the exchange.
     *
     * @param acEntry The items, with their extra data.
     * @param aCount How many were taken out.
     */
    void NoteTaken(const Inventory::Entry& acEntry, int32_t aCount);

    /**
     * Take back what was noted as taken out, after a take-out that came up short: the escrow is empty again.
     *
     * @return The items to put back in the player's inventory.
     */
    TradeOffer TakeBackAll();

    /**
     * Settle an exchange step the server sent: what to add to the player's inventory, after which the escrow is empty.
     * A receive adds the other player's offer; a give-back adds what was taken out; an unknown exchange gives back only on the same server.
     *
     * @param aToken The token the step names.
     * @param aStep What the server asks.
     * @param acItems The items the step carries: the other player's offer with a receive.
     * @param acServer The server the step came from.
     * @return The items to add, empty when none; nothing when the step does not settle this escrow, and nothing is changed.
     * A step with this escrow's token settles it from any server address: only the server that made the token could know it; an unknown answer must come from the same address.
     */
    std::optional<TradeOffer> Settle(uint64_t aToken, HandOverStep aStep, const TradeOffer& acItems, const std::string& acServer);

    /**
     * Tell whether an exchange is being held.
     *
     * @return True from Begin until the exchange is settled.
     */
    [[nodiscard]] bool IsHolding() const noexcept { return m_holding; }

    /**
     * Give the token of the exchange being held.
     *
     * @return The token; 0 when none is held.
     */
    [[nodiscard]] uint64_t GetToken() const noexcept { return m_holding ? m_token : 0; }

private:
    bool m_holding = false;
    uint64_t m_token = 0;
    std::string m_server;
    TradeOffer m_taken{};
};
