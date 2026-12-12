#pragma once

#include "Message.h"
#include <Structs/TradeOffer.h>

/**
 * A player sets their whole offer in an open trade; any change clears both acceptances.
 * The game cleans the offer first (TradeOffer::Sanitized): more than TradeOffer::kMaxEntries entries fail the whole message.
 */
struct TradeOfferRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kTradeOfferRequest;

    /**
     * Make an empty message.
     */
    TradeOfferRequest()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write the trade and the offer.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the trade and the offer.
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
    bool operator==(const TradeOfferRequest& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && TradeId == acRhs.TradeId && Offer == acRhs.Offer;
    }

    uint32_t TradeId{}; // the open trade
    TradeOffer Offer{}; // everything the player now offers
};
