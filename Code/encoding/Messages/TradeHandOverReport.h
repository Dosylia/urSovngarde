#pragma once

#include "Message.h"
#include <Structs/TradeOffer.h>

/**
 * A game reports how it did one step of a trade's exchange.
 */
struct TradeHandOverReport final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kTradeHandOverReport;

    /**
     * Make an empty message.
     */
    TradeHandOverReport()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write the token and the report.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the token and the report.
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
    bool operator==(const TradeHandOverReport& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Token == acRhs.Token && Report == acRhs.Report;
    }

    uint64_t Token{}; // the exchange token the server gave this game
    HandOverReport Report{}; // what the game did
};
