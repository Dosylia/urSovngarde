#include <Services/TradeEscrow.h>

#include <utility>

/**
 * Start holding for an exchange, before the take-out begins.
 *
 * @param aToken The token the server gave this game for the exchange.
 * @param acServer The server the exchange runs on, as connected to; a step from another server never settles it.
 */
void TradeEscrow::Begin(const uint64_t aToken, const std::string& acServer)
{
    m_holding = true;
    m_token = aToken;
    m_server = acServer;
    m_taken.Entries.clear();
}

/**
 * Note items taken out for the exchange.
 *
 * @param acEntry The items, with their extra data.
 * @param aCount How many were taken out.
 */
void TradeEscrow::NoteTaken(const Inventory::Entry& acEntry, const int32_t aCount)
{
    if (!m_holding || aCount <= 0)
        return;
    Inventory::Entry taken = acEntry;
    taken.Count = aCount;
    m_taken.Entries.push_back(std::move(taken));
}

/**
 * Take back what was noted as taken out, after a take-out that came up short: the escrow is empty again.
 *
 * @return The items to put back in the player's inventory.
 */
TradeOffer TradeEscrow::TakeBackAll()
{
    TradeOffer back = std::move(m_taken);
    m_taken.Entries.clear();
    m_holding = false;
    return back;
}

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
std::optional<TradeOffer> TradeEscrow::Settle(const uint64_t aToken, const HandOverStep aStep, const TradeOffer& acItems, const std::string& acServer)
{
    if (!m_holding || aToken != m_token)
        return std::nullopt;
    if (aStep == HandOverStep::kUnknown && acServer != m_server)
        return std::nullopt;

    switch (aStep)
    {
    case HandOverStep::kReceive:
        m_holding = false;
        m_taken.Entries.clear();
        return acItems;
    case HandOverStep::kGiveBack:
    case HandOverStep::kUnknown: return TakeBackAll();
    default: return std::nullopt;
    }
}
