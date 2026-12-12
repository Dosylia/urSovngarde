#include <Messages/NotifyTradeInvite.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write who asks and how long the invitation stays open.
 *
 * @param aWriter Where the message goes.
 */
void NotifyTradeInvite::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, InviterId);
    Serialization::WriteVarInt(aWriter, ExpiresInMs);
}

/**
 * Read who asks and how long the invitation stays open.
 *
 * @param aReader Where the message comes from.
 */
void NotifyTradeInvite::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    InviterId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    ExpiresInMs = Serialization::ReadVarInt(aReader);
}
