#pragma once

#include "Message.h"
#include <Structs/TradeOffer.h>

/**
 * A trade or an invitation ended.
 */
struct NotifyTradeEnd final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyTradeEnd;

    /**
     * Make an empty message.
     */
    NotifyTradeEnd()
        : ServerMessage(Opcode)
    {
    }

    /**
     * Write the trade, the other player and the reason.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the trade, the other player and the reason.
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
    bool operator==(const NotifyTradeEnd& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode()
               && TradeId == acRhs.TradeId
               && PartnerId == acRhs.PartnerId
               && Reason == acRhs.Reason;
    }

    uint32_t TradeId{}; // the trade; 0 for an invitation that never opened
    uint32_t PartnerId{}; // the server id of the other player
    TradeEnd Reason{}; // why it ended
};
