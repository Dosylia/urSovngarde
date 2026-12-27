#pragma once

#include "Message.h"
#include <Structs/TradeOffer.h>

/**
 * One step of a trade's exchange that a game must do with its inventory.
 */
struct NotifyTradeHandOver final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyTradeHandOver;

    /**
     * Make an empty message.
     */
    NotifyTradeHandOver()
        : ServerMessage(Opcode)
    {
    }

    /**
     * Write the trade, the token, the step and its items.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the trade, the token, the step and its items.
     *
     * @param aReader Where the message comes from.
     */
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    /**
     * Compare two messages field by field.
     *
     * @param acRhs The other message.
     * @return True when both say the same thing.
     */
    bool operator==(const NotifyTradeHandOver& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode()
               && TradeId == acRhs.TradeId
               && Token == acRhs.Token
               && Step == acRhs.Step
               && Items == acRhs.Items;
    }

    uint32_t TradeId{}; // the trade
    uint64_t Token{}; // this game's exchange token, named again in its report
    HandOverStep Step{}; // what to do
    TradeOffer Items{}; // the items of the step: the own offer to take out or give back, or the other player's offer to receive
};
