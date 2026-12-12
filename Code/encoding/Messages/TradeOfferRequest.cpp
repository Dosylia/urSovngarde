#include <Messages/TradeOfferRequest.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write the trade and the offer.
 *
 * @param aWriter Where the message goes.
 */
void TradeOfferRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, TradeId);
    Offer.Serialize(aWriter);
}

/**
 * Read the trade and the offer.
 *
 * @param aReader Where the message comes from.
 */
void TradeOfferRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    TradeId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    Offer.Deserialize(aReader);
}
