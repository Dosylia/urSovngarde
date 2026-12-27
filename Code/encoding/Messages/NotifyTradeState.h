#pragma once

#include "Message.h"
#include <Structs/TradeOffer.h>

/**
 * Where an open trade stands, sent to both players on every change; the first one opens the trade window.
 */
struct NotifyTradeState final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyTradeState;

    /**
     * Make an empty message.
     */
    NotifyTradeState()
        : ServerMessage(Opcode)
    {
    }

    /**
     * Write the trade, both offers and both acceptances.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the trade, both offers and both acceptances.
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
    bool operator==(const NotifyTradeState& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode()
               && TradeId == acRhs.TradeId
               && PartnerId == acRhs.PartnerId
               && Revision == acRhs.Revision
               && OwnOffer == acRhs.OwnOffer
               && PartnerOffer == acRhs.PartnerOffer
               && OwnConfirmed == acRhs.OwnConfirmed
               && PartnerConfirmed == acRhs.PartnerConfirmed;
    }

    uint32_t TradeId{}; // the open trade
    uint32_t PartnerId{}; // the server id of the other player
    uint32_t Revision{}; // goes up on every offer change; a confirmation names it
    TradeOffer OwnOffer{}; // what this player offers, as the server keeps it
    TradeOffer PartnerOffer{}; // what the other player offers
    bool OwnConfirmed{}; // whether this player accepted this revision
    bool PartnerConfirmed{}; // whether the other player accepted it
};
