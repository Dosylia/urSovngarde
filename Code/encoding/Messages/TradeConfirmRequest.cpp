#include <Messages/TradeConfirmRequest.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write the trade, the revision and the acceptance.
 *
 * @param aWriter Where the message goes.
 */
void TradeConfirmRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, TradeId);
    Serialization::WriteVarInt(aWriter, Revision);
    Serialization::WriteBool(aWriter, Confirmed);
}

/**
 * Read the trade, the revision and the acceptance.
 *
 * @param aReader Where the message comes from.
 */
void TradeConfirmRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    TradeId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    Revision = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    Confirmed = Serialization::ReadBool(aReader);
}
