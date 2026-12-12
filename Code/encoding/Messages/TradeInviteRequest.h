#pragma once

#include "Message.h"

/**
 * A player asks another player to trade.
 */
struct TradeInviteRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kTradeInviteRequest;

    /**
     * Make an empty message.
     */
    TradeInviteRequest()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write the player asked.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the player asked.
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
    bool operator==(const TradeInviteRequest& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && PlayerId == acRhs.PlayerId;
    }

    uint32_t PlayerId{}; // the server id of the player asked
};
