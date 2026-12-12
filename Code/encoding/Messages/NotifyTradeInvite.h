#pragma once

#include "Message.h"

/**
 * A player is asked to trade.
 */
struct NotifyTradeInvite final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyTradeInvite;

    /**
     * Make an empty message.
     */
    NotifyTradeInvite()
        : ServerMessage(Opcode)
    {
    }

    /**
     * Write who asks and how long the invitation stays open.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read who asks and how long the invitation stays open.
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
    bool operator==(const NotifyTradeInvite& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode()
               && InviterId == acRhs.InviterId
               && ExpiresInMs == acRhs.ExpiresInMs;
    }

    uint32_t InviterId{}; // the server id of the player who asks
    uint64_t ExpiresInMs{}; // how long until the invitation runs out, in milliseconds
};
