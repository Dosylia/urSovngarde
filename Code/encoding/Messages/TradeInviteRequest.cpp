#include <Messages/TradeInviteRequest.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write the player asked.
 *
 * @param aWriter Where the message goes.
 */
void TradeInviteRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, PlayerId);
}

/**
 * Read the player asked.
 *
 * @param aReader Where the message comes from.
 */
void TradeInviteRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    PlayerId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
}
