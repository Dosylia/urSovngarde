#include <Messages/NotifyTradeState.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write the trade, both offers and both acceptances.
 *
 * @param aWriter Where the message goes.
 */
void NotifyTradeState::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, TradeId);
    Serialization::WriteVarInt(aWriter, PartnerId);
    Serialization::WriteVarInt(aWriter, Revision);
    OwnOffer.Serialize(aWriter);
    PartnerOffer.Serialize(aWriter);
    Serialization::WriteBool(aWriter, OwnConfirmed);
    Serialization::WriteBool(aWriter, PartnerConfirmed);
}

/**
 * Read the trade, both offers and both acceptances.
 *
 * @param aReader Where the message comes from.
 */
void NotifyTradeState::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    TradeId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    PartnerId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    Revision = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    OwnOffer.Deserialize(aReader);
    PartnerOffer.Deserialize(aReader);
    OwnConfirmed = Serialization::ReadBool(aReader);
    PartnerConfirmed = Serialization::ReadBool(aReader);
}
