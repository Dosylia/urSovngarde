#pragma once

#include "Message.h"

/**
 * The invited player accepts or declines a trade invitation.
 */
struct TradeAnswerRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kTradeAnswerRequest;

    /**
     * Make an empty message.
     */
    TradeAnswerRequest()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write who asked and the answer.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read who asked and the answer.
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
    bool operator==(const TradeAnswerRequest& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && InviterId == acRhs.InviterId && Accept == acRhs.Accept;
    }

    uint32_t InviterId{}; // the server id of the player who asked
    bool Accept{}; // true to open the trade, false to decline
};
