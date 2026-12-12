#pragma once

#include "Message.h"

/**
 * A player cancels an open trade, or withdraws their invitation.
 */
struct TradeCancelRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kTradeCancelRequest;

    /**
     * Make an empty message.
     */
    TradeCancelRequest()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write the trade.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the trade.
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
    bool operator==(const TradeCancelRequest& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && TradeId == acRhs.TradeId;
    }

    uint32_t TradeId{}; // the open trade; 0 withdraws the player's own invitation
};
