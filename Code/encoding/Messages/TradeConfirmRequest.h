#pragma once

#include "Message.h"

/**
 * A player accepts, or takes back their acceptance of, both offers as they stood at one revision.
 */
struct TradeConfirmRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kTradeConfirmRequest;

    /**
     * Make an empty message.
     */
    TradeConfirmRequest()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write the trade, the revision and the acceptance.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the trade, the revision and the acceptance.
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
    bool operator==(const TradeConfirmRequest& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode()
               && TradeId == acRhs.TradeId
               && Revision == acRhs.Revision
               && Confirmed == acRhs.Confirmed;
    }

    uint32_t TradeId{}; // the open trade
    uint32_t Revision{}; // the revision the player saw; an older one is ignored
    bool Confirmed{}; // true to accept, false to take it back
};
