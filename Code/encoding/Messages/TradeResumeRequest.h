#pragma once

#include "Message.h"

/**
 * After a reconnect, a game asks what became of an exchange it took part in.
 */
struct TradeResumeRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kTradeResumeRequest;

    /**
     * Make an empty message.
     */
    TradeResumeRequest()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write the token.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the token.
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
    bool operator==(const TradeResumeRequest& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Token == acRhs.Token;
    }

    uint64_t Token{}; // the exchange token the server gave this game before it lost the connection
};
